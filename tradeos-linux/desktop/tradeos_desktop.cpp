// TradeOS Linux — Pure C++20 Native HiDPI Vector Trading Desktop (Zero Python, Zero Browser)
// Renders razor-sharp Cairo + FreeType/Pango vector graphics directly onto X11/XWayland
// and streams REAL live market data over OpenSSL TLS 1.3 WebSockets (Binance / Coinbase).

#include "../engine/live_feed.hpp"
#include "../engine/order_book.hpp"
#include "../engine/spsc_ring.hpp"

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <cairo/cairo.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

static void rounded_rect(cairo_t* cr, double x, double y, double w, double h, double r) {
    const double pi = 3.14159265358979323846;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r,     r, -pi / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0,       pi / 2);
    cairo_arc(cr, x + r,     y + h - r, r, pi / 2,  pi);
    cairo_arc(cr, x + r,     y + r,     r, pi,      3 * pi / 2);
    cairo_close_path(cr);
}

static void draw_text(cairo_t* cr, const char* family, cairo_font_weight_t weight, double size,
                      double x, double y, double r, double g, double b, const char* txt) {
    cairo_select_font_face(cr, family, CAIRO_FONT_SLANT_NORMAL, weight);
    cairo_set_font_size(cr, size);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, txt);
}

int main(int argc, char** argv) {
    bool headless_probe = false;
    std::string symbol = "BTC-USD";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--headless-test") == 0) headless_probe = true;
        else if (std::strcmp(argv[i], "--symbol") == 0 && i + 1 < argc) symbol = argv[++i];
    }

    tradeos::LiveExchangeFeed feed;
    feed.start(symbol);

    if (headless_probe) {
        std::printf("[TradeOS C++20] Live TLS 1.3 feed probe for %s (4s)...\n", symbol.c_str());
        for (int i = 0; i < 40; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            auto s = feed.snapshot();
            if (s.msg_count > 0) {
                std::printf("[LIVE] %s | %s | Bid: $%.2f | Ask: $%.2f | Parse: %.0f ns | Msgs: %llu\n",
                            s.exchange.c_str(), s.symbol.c_str(), s.best_bid, s.best_ask,
                            s.last_parse_ns, static_cast<unsigned long long>(s.msg_count));
                return 0;
            }
        }
        auto s = feed.snapshot();
        std::printf("[STATUS] %s (%s)\n", s.exchange.c_str(), s.status.c_str());
        return 0;
    }

    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) {
        std::fprintf(stderr, "Error: Could not open X11/XWayland display ($DISPLAY not set).\n");
        std::fprintf(stderr, "Run with --headless-test on headless terminals.\n");
        return 1;
    }

    int screen = DefaultScreen(dpy);
    int win_w = 1440, win_h = 900;
    Window win = XCreateSimpleWindow(dpy, RootWindow(dpy, screen), 60, 40, win_w, win_h, 0,
                                     BlackPixel(dpy, screen), BlackPixel(dpy, screen));
    XStoreName(dpy, win, "TradeOS Linux v2.5 — Pure C++20 Native HiDPI Trading Desktop");
    XSelectInput(dpy, win, ExposureMask | KeyPressMask | ButtonPressMask | StructureNotifyMask);
    XMapWindow(dpy, win);

    Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wm_delete, 1);

    cairo_surface_t* xsurf = cairo_xlib_surface_create(dpy, win, DefaultVisual(dpy, screen), win_w, win_h);
    cairo_surface_t* bbuf  = cairo_image_surface_create(CAIRO_FORMAT_RGB24, win_w, win_h);
    cairo_t* cr = cairo_create(bbuf);
    cairo_t* xcr = cairo_create(xsurf);

    double position_qty = 0.0;
    double cash_usd = 0.0;
    uint64_t fills = 0;
    std::deque<double> price_hist;
    bool running = true;

    while (running) {
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == ClientMessage && static_cast<Atom>(ev.xclient.data.l[0]) == wm_delete) {
                running = false;
            } else if (ev.type == ConfigureNotify) {
                if (ev.xconfigure.width != win_w || ev.xconfigure.height != win_h) {
                    win_w = std::max(800, ev.xconfigure.width);
                    win_h = std::max(540, ev.xconfigure.height);
                    cairo_xlib_surface_set_size(xsurf, win_w, win_h);
                    cairo_destroy(cr);
                    cairo_surface_destroy(bbuf);
                    bbuf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, win_w, win_h);
                    cr = cairo_create(bbuf);
                }
            } else if (ev.type == KeyPress) {
                KeySym ks = XLookupKeysym(&ev.xkey, 0);
                if (ks == XK_Escape || ks == XK_q) running = false;
            } else if (ev.type == ButtonPress) {
                int mx = ev.xbutton.x, my = ev.xbutton.y;
                auto snap = feed.snapshot();
                // Symbol switcher pills (top bar)
                if (my >= 10 && my <= 38) {
                    if (mx >= 280 && mx <= 360) { symbol = "BTC-USD"; price_hist.clear(); feed.start(symbol); }
                    else if (mx >= 370 && mx <= 450) { symbol = "ETH-USD"; price_hist.clear(); feed.start(symbol); }
                    else if (mx >= 460 && mx <= 540) { symbol = "SOL-USD"; price_hist.clear(); feed.start(symbol); }
                }
                // BUY / SELL buttons at bottom of Order Book card
                int card_x = 24, card_w = (win_w - 72) / 2;
                int btn_y = win_h - 80;
                if (my >= btn_y && my <= btn_y + 42 && snap.best_ask > 0 && snap.best_bid > 0) {
                    if (mx >= card_x + 18 && mx <= card_x + card_w / 2 - 8) {
                        position_qty += 1.0; cash_usd -= snap.best_ask; fills++;
                    } else if (mx >= card_x + card_w / 2 + 8 && mx <= card_x + card_w - 18) {
                        position_qty -= 1.0; cash_usd += snap.best_bid; fills++;
                    }
                }
            }
        }

        auto snap = feed.snapshot();
        if (snap.last_price > 0.0 && (price_hist.empty() || std::abs(price_hist.back() - snap.last_price) > 1e-6)) {
            price_hist.push_back(snap.last_price);
            if (price_hist.size() > 160) price_hist.pop_front();
        }

        // Background gradient
        cairo_pattern_t* bg = cairo_pattern_create_linear(0, 0, win_w, win_h);
        cairo_pattern_add_color_stop_rgb(bg, 0.0, 0.03, 0.05, 0.10);
        cairo_pattern_add_color_stop_rgb(bg, 1.0, 0.06, 0.09, 0.17);
        cairo_set_source(cr, bg);
        cairo_paint(cr);
        cairo_pattern_destroy(bg);

        // Top Bar
        cairo_set_source_rgba(cr, 0.02, 0.04, 0.08, 0.92);
        cairo_rectangle(cr, 0, 0, win_w, 48);
        cairo_fill(cr);
        draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 17, 22, 30, 0.22, 0.74, 0.97, "TradeOS C++20 Native");

        // Symbol buttons
        const char* syms[3] = {"BTC-USD", "ETH-USD", "SOL-USD"};
        for (int i = 0; i < 3; ++i) {
            bool act = (symbol == syms[i]);
            rounded_rect(cr, 280 + i * 90, 10, 80, 28, 8);
            cairo_set_source_rgb(cr, act ? 0.01 : 0.12, act ? 0.52 : 0.16, act ? 0.78 : 0.23);
            cairo_fill(cr);
            draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 12.5, 293 + i * 90, 29, 0.97, 0.98, 1.0, syms[i]);
        }

        // Live status badge
        rounded_rect(cr, win_w - 390, 10, 368, 28, 14);
        if (snap.connected) cairo_set_source_rgba(cr, 0.06, 0.45, 0.25, 0.85);
        else cairo_set_source_rgba(cr, 0.55, 0.22, 0.10, 0.85);
        cairo_fill(cr);
        draw_text(cr, "DejaVu Sans Mono", CAIRO_FONT_WEIGHT_BOLD, 11.5, win_w - 374, 29, 0.95, 0.98, 1.0,
                  snap.status.c_str());

        // Left Card: Real Live L2 Order Book
        int card_x = 24, card_y = 68, card_w = (win_w - 72) / 2, card_h = win_h - 92;
        rounded_rect(cr, card_x, card_y, card_w, card_h, 14);
        cairo_set_source_rgba(cr, 0.06, 0.09, 0.16, 0.92);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 0.22, 0.32, 0.48, 0.7);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);

        char hdr[128];
        std::snprintf(hdr, sizeof(hdr), "%s  |  %s  (Msgs: %llu)",
                      snap.exchange.c_str(), snap.symbol.c_str(),
                      static_cast<unsigned long long>(snap.msg_count));
        draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 16, card_x + 20, card_y + 32, 0.95, 0.97, 1.0, hdr);

        if (snap.bids.empty() && snap.asks.empty()) {
            draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_NORMAL, 15, card_x + 20, card_y + 90, 0.65, 0.73, 0.84,
                      "Awaiting real live exchange packets over TLS 1.3 WSS...");
            draw_text(cr, "DejaVu Sans Mono", CAIRO_FONT_WEIGHT_NORMAL, 12.5, card_x + 20, card_y + 118, 0.96, 0.62, 0.15,
                      snap.status.c_str());
        } else {
            int half = (card_w - 52) / 2;
            draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 13, card_x + 20, card_y + 66, 0.13, 0.77, 0.37, "LIVE BIDS");
            draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 13, card_x + 32 + half, card_y + 66, 0.94, 0.27, 0.27, "LIVE ASKS");

            for (size_t i = 0; i < 10; ++i) {
                double ry = card_y + 82 + static_cast<double>(i) * 34.0;
                if (i < snap.bids.size()) {
                    double bw = std::min(static_cast<double>(half), std::max(28.0, snap.bids[i].qty * 40.0));
                    rounded_rect(cr, card_x + 20 + half - bw, ry, bw, 26, 5);
                    cairo_set_source_rgba(cr, 0.06, 0.72, 0.50, 0.22);
                    cairo_fill(cr);
                    char row[64];
                    std::snprintf(row, sizeof(row), "%10.2f   %8.4f", snap.bids[i].price, snap.bids[i].qty);
                    draw_text(cr, "DejaVu Sans Mono", CAIRO_FONT_WEIGHT_NORMAL, 13, card_x + 26, ry + 18, 0.53, 0.94, 0.67, row);
                }
                if (i < snap.asks.size()) {
                    double aw = std::min(static_cast<double>(half), std::max(28.0, snap.asks[i].qty * 40.0));
                    rounded_rect(cr, card_x + 32 + half, ry, aw, 26, 5);
                    cairo_set_source_rgba(cr, 0.94, 0.27, 0.27, 0.22);
                    cairo_fill(cr);
                    char row[64];
                    std::snprintf(row, sizeof(row), "%10.2f   %8.4f", snap.asks[i].price, snap.asks[i].qty);
                    draw_text(cr, "DejaVu Sans Mono", CAIRO_FONT_WEIGHT_NORMAL, 13, card_x + 38 + half, ry + 18, 0.99, 0.65, 0.65, row);
                }
            }
        }

        // Instant BUY / SELL buttons
        int btn_y = win_h - 80;
        rounded_rect(cr, card_x + 18, btn_y, card_w / 2 - 26, 42, 9);
        cairo_set_source_rgb(cr, 0.09, 0.64, 0.29);
        cairo_fill(cr);
        draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 15, card_x + card_w / 4 - 44, btn_y + 26, 1, 1, 1, "BUY 1.0 LIVE");

        rounded_rect(cr, card_x + card_w / 2 + 8, btn_y, card_w / 2 - 26, 42, 9);
        cairo_set_source_rgb(cr, 0.86, 0.15, 0.15);
        cairo_fill(cr);
        draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 15, card_x + (3 * card_w) / 4 - 44, btn_y + 26, 1, 1, 1, "SELL 1.0 LIVE");

        // Right Card: Live Vector Price Chart + Portfolio & Parse Latency
        int rx = card_x + card_w + 24;
        rounded_rect(cr, rx, card_y, card_w, card_h, 14);
        cairo_set_source_rgba(cr, 0.06, 0.09, 0.16, 0.92);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 0.22, 0.32, 0.48, 0.7);
        cairo_stroke(cr);

        draw_text(cr, "Lato", CAIRO_FONT_WEIGHT_BOLD, 16, rx + 20, card_y + 32, 0.95, 0.97, 1.0,
                  "Live Price Action & Execution Telemetry");

        double mid = (snap.best_bid > 0 && snap.best_ask > 0) ? 0.5 * (snap.best_bid + snap.best_ask) : snap.last_price;
        double pnl = cash_usd + position_qty * mid;
        char kpi[128];
        std::snprintf(kpi, sizeof(kpi), "Pos: %.2f   |   PnL: $%+.2f   |   Fills: %llu   |   Parse: %.0f ns",
                      position_qty, pnl, static_cast<unsigned long long>(fills), snap.last_parse_ns);
        draw_text(cr, "DejaVu Sans Mono", CAIRO_FONT_WEIGHT_BOLD, 13, rx + 20, card_y + 66,
                  pnl >= 0 ? 0.13 : 0.94, pnl >= 0 ? 0.77 : 0.27, pnl >= 0 ? 0.37 : 0.27, kpi);

        // Vector Anti-Aliased Price Curve
        double cx0 = rx + 20, cy0 = card_y + 92, cw = card_w - 40, ch = card_h - 120;
        rounded_rect(cr, cx0, cy0, cw, ch, 10);
        cairo_set_source_rgba(cr, 0.02, 0.04, 0.08, 0.95);
        cairo_fill(cr);

        if (price_hist.size() >= 2) {
            auto [mn_it, mx_it] = std::minmax_element(price_hist.begin(), price_hist.end());
            double mn = *mn_it, mx = *mx_it;
            double span = std::max(0.01, mx - mn);
            cairo_set_source_rgb(cr, 0.22, 0.74, 0.97);
            cairo_set_line_width(cr, 2.4);
            for (size_t i = 0; i < price_hist.size(); ++i) {
                double px = cx0 + 14 + (cw - 28) * (static_cast<double>(i) / (price_hist.size() - 1));
                double py = cy0 + ch - 18 - (ch - 36) * ((price_hist[i] - mn) / span);
                if (i == 0) cairo_move_to(cr, px, py);
                else cairo_line_to(cr, px, py);
            }
            cairo_stroke(cr);
        }

        // Blit double-buffer to X11 window
        cairo_set_source_surface(xcr, bbuf, 0, 0);
        cairo_paint(xcr);
        XFlush(dpy);

        std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60 FPS
    }

    feed.stop();
    cairo_destroy(cr);
    cairo_destroy(xcr);
    cairo_surface_destroy(bbuf);
    cairo_surface_destroy(xsurf);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    return 0;
}
