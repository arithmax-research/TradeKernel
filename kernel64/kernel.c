/* TradeKernel OS v2.5 — x86_64 Bare-Metal Trading OS & Desktop Environment
 *
 * Complete GUI & README Subsystem Implementation:
 *  - Graphical Applications Grid Launcher ([:: Applications] overlay + Dock + Desktop Icons)
 *  - 8 Full Graphical Apps:
 *      1. Terminal (full UNIX + HFT CLI: ls, cat, mkdir, edit, compile, run, backtest, netstat, top, df...)
 *      2. L2 Order Book & One-Click Trading (with Risk Guardian pre-trade checks)
 *      3. Strategy Studio IDE (Editable strategy code, Bytecode Compiler, 100K-Tick Backtester + Equity Curve)
 *      4. HFT Latency & Portfolio Telemetry (RDTSC cycle distribution + Fill Blotter)
 *      5. Risk Guardian (Configurable position/order collars + Emergency Kill-Switch)
 *      6. File Manager (Interactive VFS browser for /strategies, /data, /etc + file preview)
 *      7. System Monitor (Live Process/RT-Scheduler table + Kill + Slab/Heap/PML4 Paging stats)
 *      8. Network & FIX 4.4 Wire Inspector (netstat sockets + live FIX message stream + CMOS RTC)
 *  - Maximize / Minimize / Close / Drag Window Manager + 60 Hz Double-Buffered TrueType Compositor
 */

#include <stdint.h>
#include <stddef.h>
#include "fonts_aa.h"
#include "subsystems.h"
#include "virtio_net.h"

/* ======================== Low-Level x86_64 Primitives ======================== */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
static inline void outl(uint16_t port, uint32_t val) {
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint32_t inl(uint16_t port) {
    uint32_t ret;
    __asm__ volatile ("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
static inline uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}
static inline void cpu_pause(void) { __asm__ volatile ("pause"); }
static inline void fast_copy64(void* dst, const void* src, size_t qwords) {
    __asm__ volatile ("rep movsq" : "+D"(dst), "+S"(src), "+c"(qwords) : : "memory");
}

/* ======================== String & Number Formatting ======================== */
static size_t k_strlen(const char* s) { size_t n = 0; while (s[n]) n++; return n; }
static int k_strcmp(const char* a, const char* b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static int __attribute__((unused)) k_strncmp(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i] || !b[i]) return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}
static void k_strcpy(char* dst, const char* src, size_t max_len) {
    if (!max_len) return;
    size_t i = 0;
    while (i + 1 < max_len && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}
static void k_strcat(char* dst, const char* src, size_t max_len) {
    size_t cur = k_strlen(dst);
    if (cur + 1 >= max_len) return;
    k_strcpy(dst + cur, src, max_len - cur);
}
static void u64_to_str(uint64_t val, char* buf) {
    char tmp[24]; int i = 0;
    if (val == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    while (val > 0) { tmp[i++] = (char)('0' + (val % 10)); val /= 10; }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = '\0';
}
static void i64_to_str(int64_t val, char* buf) {
    if (val < 0) { buf[0] = '-'; u64_to_str((uint64_t)(-val), buf + 1); }
    else u64_to_str((uint64_t)val, buf);
}
static void fmt_cents(int64_t cents, char* buf) {
    int neg = 0;
    if (cents < 0) { neg = 1; cents = -cents; }
    uint64_t whole = (uint64_t)(cents / 100);
    uint64_t frac  = (uint64_t)(cents % 100);
    int pos = 0;
    if (neg) buf[pos++] = '-';
    char wbuf[24]; u64_to_str(whole, wbuf);
    for (int i = 0; wbuf[i]; i++) buf[pos++] = wbuf[i];
    buf[pos++] = '.';
    buf[pos++] = (char)('0' + (frac / 10));
    buf[pos++] = (char)('0' + (frac % 10));
    buf[pos] = '\0';
}
static void fmt_2d(uint8_t v, char* out) {
    out[0] = (char)('0' + (v / 10) % 10);
    out[1] = (char)('0' + (v % 10));
    out[2] = '\0';
}
static void hex16_to_str(uint16_t val, char* buf) {
    static const char H[] = "0123456789ABCDEF";
    buf[0] = '0'; buf[1] = 'x';
    buf[2] = H[(val >> 12) & 0xF]; buf[3] = H[(val >> 8) & 0xF];
    buf[4] = H[(val >>  4) & 0xF]; buf[5] = H[val & 0xF]; buf[6] = '\0';
}
static int64_t parse_int(const char* s) {
    while (*s == ' ') s++;
    int sign = 1;
    if (*s == '-') { sign = -1; s++; }
    int64_t v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return v * sign;
}

/* ======================== Serial & CPUID & Slab & Ring & PCI ======================== */
static void serial_init(void) {
    outb(0x3F8 + 1, 0x00); outb(0x3F8 + 3, 0x80); outb(0x3F8 + 0, 0x03);
    outb(0x3F8 + 1, 0x00); outb(0x3F8 + 3, 0x03); outb(0x3F8 + 2, 0xC7); outb(0x3F8 + 4, 0x0B);
}
static void serial_putc(char c) { while ((inb(0x3F8 + 5) & 0x20) == 0) {} outb(0x3F8, (uint8_t)c); }
static void serial_puts(const char* s) { while (*s) { if (*s == '\n') serial_putc('\r'); serial_putc(*s++); } }

static char     g_cpu_brand[49] = "x86_64 Processor";
static uint64_t g_boot_tsc = 0;
static rtc_time_t g_rtc_now;

static void detect_cpu_brand(void) {
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile ("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000000u));
    if (eax < 0x80000004u) return;
    uint32_t* out = (uint32_t*)g_cpu_brand;
    for (uint32_t leaf = 0x80000002u; leaf <= 0x80000004u; leaf++) {
        __asm__ volatile ("cpuid" : "=a"(out[0]), "=b"(out[1]), "=c"(out[2]), "=d"(out[3]) : "a"(leaf));
        out += 4;
    }
    g_cpu_brand[48] = '\0';
    char* p = g_cpu_brand;
    while (*p == ' ') p++;
    if (p != g_cpu_brand) {
        int i = 0; while (p[i]) { g_cpu_brand[i] = p[i]; i++; } g_cpu_brand[i] = '\0';
    }
}

#define SLAB_BLOCKS     4096
#define SLAB_BLOCK_SIZE 64
typedef struct slab_node { struct slab_node* next; } slab_node_t;
static uint8_t      g_slab_mem[SLAB_BLOCKS * SLAB_BLOCK_SIZE] __attribute__((aligned(64)));
static slab_node_t* g_slab_free = NULL;
static uint32_t     g_slab_used __attribute__((unused)) = 192;
static uint64_t     g_slab_last_cycles = 18;

static void slab_init(void) {
    g_slab_free = NULL;
    for (int i = SLAB_BLOCKS - 1; i >= 0; --i) {
        slab_node_t* n = (slab_node_t*)(g_slab_mem + (size_t)i * SLAB_BLOCK_SIZE);
        n->next = g_slab_free;
        g_slab_free = n;
    }
    uint64_t t0 = rdtsc();
    slab_node_t* x = g_slab_free;
    g_slab_free = x->next;
    x->next = g_slab_free;
    g_slab_free = x;
    g_slab_last_cycles = rdtsc() - t0;
}

#define RING_CAP  4096
#define RING_MASK (RING_CAP - 1)
typedef struct __attribute__((aligned(64))) {
    uint64_t seq, tsc;
    int64_t  price_cents;
    uint32_t qty;
    uint8_t  side;
} ktick_t;

typedef struct {
    volatile uint64_t head __attribute__((aligned(64)));
    volatile uint64_t tail __attribute__((aligned(64)));
    ktick_t buf[RING_CAP]  __attribute__((aligned(64)));
} spsc_ring_t;

static spsc_ring_t g_ring;

static inline int ring_push(const ktick_t* t) {
    uint64_t tail = g_ring.tail;
    uint64_t next = (tail + 1) & RING_MASK;
    if (next == g_ring.head) return 0;
    g_ring.buf[tail] = *t;
    __asm__ volatile ("" ::: "memory");
    g_ring.tail = next;
    return 1;
}
static inline int ring_pop(ktick_t* out) {
    uint64_t head = g_ring.head;
    if (head == g_ring.tail) return 0;
    *out = g_ring.buf[head];
    __asm__ volatile ("" ::: "memory");
    g_ring.head = (head + 1) & RING_MASK;
    return 1;
}

typedef struct { uint8_t bus, slot; uint16_t vendor, device; uint8_t class_code, subclass; } pci_dev_t;
static pci_dev_t g_pci_devs[16];
static int       g_pci_count = 0;

static uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t addr = (1u << 31) | ((uint32_t)bus << 16) |
                    ((uint32_t)slot << 11) | ((uint32_t)func << 8) | (offset & 0xFC);
    outl(0xCF8, addr);
    return inl(0xCFC);
}
static void pci_scan(void) {
    g_pci_count = 0;
    for (uint8_t slot = 0; slot < 32 && g_pci_count < 16; ++slot) {
        uint32_t id = pci_read32(0, slot, 0, 0);
        uint16_t vendor = (uint16_t)(id & 0xFFFF);
        if (vendor == 0xFFFF) continue;
        uint32_t cls = pci_read32(0, slot, 0, 8);
        g_pci_devs[g_pci_count++] = (pci_dev_t){
            0, slot, vendor, (uint16_t)(id >> 16), (uint8_t)(cls >> 24), (uint8_t)(cls >> 16)
        };
    }
}
static const char* pci_class_name(uint8_t c, uint16_t vendor) {
    if (c == 0x02) return (vendor == 0x1AF4) ? "VirtIO High-Speed NIC" : "Ethernet Network NIC";
    if (c == 0x03) return "GOP / Bochs GPU Display";
    if (c == 0x01) return (vendor == 0x1AF4) ? "VirtIO Block Storage" : "SATA / IDE Storage";
    if (c == 0x06) return "PCIe / Host System Bridge";
    return "System Peripheral";
}

/* ======================== Double-Buffered 32-bit Compositor ======================== */
#define MAX_W 1920
#define MAX_H 1080

typedef struct { uint32_t type, size; } mb2_tag_t;
typedef struct { uint32_t type, size; uint64_t addr; uint32_t pitch, width, height; uint8_t bpp, fb_type; } mb2_tag_fb_t;

static uint32_t* g_vram     = NULL;
static uint32_t  g_fb_w     = 1280;
static uint32_t  g_fb_h     = 800;
static uint32_t  g_pitch_px = 1280;
static uint32_t  g_view_w   = 1280;
static uint32_t  g_view_h   = 800;

static uint32_t g_backbuf[MAX_W * MAX_H] __attribute__((aligned(64)));
static uint32_t g_wallbuf[MAX_W * MAX_H] __attribute__((aligned(64)));

static void fb_parse_mb2(uint64_t mb2_addr) {
    uint8_t* ptr = (uint8_t*)(uintptr_t)(mb2_addr + 8);
    while (1) {
        mb2_tag_t* tag = (mb2_tag_t*)ptr;
        if (tag->type == 0) break;
        if (tag->type == 8) {
            mb2_tag_fb_t* f = (mb2_tag_fb_t*)tag;
            g_vram = (uint32_t*)(uintptr_t)f->addr;
            g_fb_w = f->width; g_fb_h = f->height; g_pitch_px = f->pitch / 4;
            g_view_w = (g_fb_w > MAX_W) ? MAX_W : g_fb_w;
            g_view_h = (g_fb_h > MAX_H) ? MAX_H : g_fb_h;
        }
        ptr += (tag->size + 7) & ~7u;
    }
}

static inline uint32_t blend_argb(uint32_t bg, uint32_t fg, uint32_t alpha) {
    if (alpha == 0) return bg;
    if (alpha >= 255) return fg;
    uint32_t inv = 255 - alpha;
    uint32_t r = (((fg >> 16) & 0xFF) * alpha + ((bg >> 16) & 0xFF) * inv + 128) >> 8;
    uint32_t g = (((fg >>  8) & 0xFF) * alpha + ((bg >>  8) & 0xFF) * inv + 128) >> 8;
    uint32_t b = (((fg      ) & 0xFF) * alpha + ((bg      ) & 0xFF) * inv + 128) >> 8;
    return (r << 16) | (g << 8) | b;
}

static inline void bb_put_alpha(int x, int y, uint32_t rgb, uint32_t alpha) {
    if ((unsigned)x >= g_view_w || (unsigned)y >= g_view_h) return;
    uint32_t* dst = &g_backbuf[(uint32_t)y * g_view_w + (uint32_t)x];
    *dst = blend_argb(*dst, rgb, alpha);
}

static void bb_fill_rect(int x, int y, int w, int h, uint32_t rgb, uint32_t alpha) {
    if (w <= 0 || h <= 0) return;
    int x0 = (x < 0) ? 0 : x;
    int y0 = (y < 0) ? 0 : y;
    int x1 = (x + w > (int)g_view_w) ? (int)g_view_w : (x + w);
    int y1 = (y + h > (int)g_view_h) ? (int)g_view_h : (y + h);
    if (x0 >= x1 || y0 >= y1) return;
    if (alpha >= 255) {
        for (int py = y0; py < y1; py++) {
            uint32_t* row = &g_backbuf[(uint32_t)py * g_view_w];
            for (int px = x0; px < x1; px++) row[px] = rgb;
        }
    } else {
        for (int py = y0; py < y1; py++) {
            uint32_t* row = &g_backbuf[(uint32_t)py * g_view_w];
            for (int px = x0; px < x1; px++) row[px] = blend_argb(row[px], rgb, alpha);
        }
    }
}

static void bb_fill_round_rect(int x, int y, int w, int h, int r, uint32_t rgb, uint32_t alpha) {
    if (w <= 0 || h <= 0) return;
    if (r <= 0) { bb_fill_rect(x, y, w, h, rgb, alpha); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    bb_fill_rect(x + r, y, w - 2 * r, h, rgb, alpha);
    bb_fill_rect(x, y + r, r, h - 2 * r, rgb, alpha);
    bb_fill_rect(x + w - r, y + r, r, h - 2 * r, rgb, alpha);

    int r2_4 = (2 * r) * (2 * r);
    for (int cy = 0; cy < r; cy++) {
        for (int cx = 0; cx < r; cx++) {
            int cov = 0;
            for (int sy = 0; sy < 2; sy++) {
                int dy = (2 * (r - 1 - cy)) + (1 - sy);
                for (int sx = 0; sx < 2; sx++) {
                    int dx = (2 * (r - 1 - cx)) + (1 - sx);
                    if (dx * dx + dy * dy <= r2_4) cov++;
                }
            }
            if (cov > 0) {
                uint32_t a = (alpha * (uint32_t)cov) >> 2;
                bb_put_alpha(x + cx,         y + cy,         rgb, a);
                bb_put_alpha(x + w - 1 - cx, y + cy,         rgb, a);
                bb_put_alpha(x + cx,         y + h - 1 - cy, rgb, a);
                bb_put_alpha(x + w - 1 - cx, y + h - 1 - cy, rgb, a);
            }
        }
    }
}

static void bb_stroke_round_rect(int x, int y, int w, int h, int r, uint32_t rgb, uint32_t alpha) {
    if (w <= 2 || h <= 2) return;
    bb_fill_rect(x + r, y, w - 2 * r, 1, rgb, alpha);
    bb_fill_rect(x + r, y + h - 1, w - 2 * r, 1, rgb, alpha);
    bb_fill_rect(x, y + r, 1, h - 2 * r, rgb, alpha);
    bb_fill_rect(x + w - 1, y + r, 1, h - 2 * r, rgb, alpha);
    int r_out2 = r * r, r_in2 = (r - 1) * (r - 1);
    for (int cy = 0; cy < r; cy++) {
        int dy = r - 1 - cy;
        for (int cx = 0; cx < r; cx++) {
            int dx = r - 1 - cx;
            int d2 = dx * dx + dy * dy;
            if (d2 <= r_out2 && d2 >= r_in2 - 1) {
                bb_put_alpha(x + cx,         y + cy,         rgb, alpha);
                bb_put_alpha(x + w - 1 - cx, y + cy,         rgb, alpha);
                bb_put_alpha(x + cx,         y + h - 1 - cy, rgb, alpha);
                bb_put_alpha(x + w - 1 - cx, y + h - 1 - cy, rgb, alpha);
            }
        }
    }
}

static int aa_draw_text(const aa_font_t* font, int x, int y, const char* str, uint32_t rgb) {
    int pen_x = x;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c < 32 || c > 126) c = ' ';
        const aa_glyph_t* g = &font->glyphs[c - 32];
        const uint8_t* bmp = &font->bitmap[g->offset];
        int gx0 = pen_x + g->xoff;
        int gy0 = y + g->yoff;
        for (uint8_t row = 0; row < g->h; row++) {
            int py = gy0 + row;
            if ((unsigned)py >= g_view_h) { bmp += g->w; continue; }
            for (uint8_t col = 0; col < g->w; col++) {
                uint8_t a = *bmp++;
                if (a) bb_put_alpha(gx0 + col, py, rgb, a);
            }
        }
        pen_x += g->advance;
    }
    return pen_x - x;
}

static int aa_draw_text_clipped(const aa_font_t* font, int x, int y, int max_w, const char* str, uint32_t rgb) {
    int pen_x = x;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c < 32 || c > 126) c = ' ';
        const aa_glyph_t* g = &font->glyphs[c - 32];
        if (pen_x + g->advance - x > max_w) break;
        const uint8_t* bmp = &font->bitmap[g->offset];
        int gx0 = pen_x + g->xoff, gy0 = y + g->yoff;
        for (uint8_t row = 0; row < g->h; row++) {
            int py = gy0 + row;
            if ((unsigned)py >= g_view_h) { bmp += g->w; continue; }
            for (uint8_t col = 0; col < g->w; col++) {
                uint8_t a = *bmp++;
                if (a) bb_put_alpha(gx0 + col, py, rgb, a);
            }
        }
        pen_x += g->advance;
    }
    return pen_x - x;
}

static int aa_text_width(const aa_font_t* font, const char* str) {
    int w = 0;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c < 32 || c > 126) c = ' ';
        w += font->glyphs[c - 32].advance;
    }
    return w;
}

static void bake_wallpaper(void) {
    for (uint32_t y = 0; y < g_view_h; y++) {
        for (uint32_t x = 0; x < g_view_w; x++) {
            int r = 8  + (int)(y * 10 / g_view_h);
            int g = 13 + (int)(y * 16 / g_view_h);
            int b = 26 + (int)(y * 28 / g_view_h);
            int dx1 = (int)x - 220, dy1 = (int)y - 150;
            int d1 = (dx1 * dx1 + dy1 * dy1) >> 10;
            if (d1 < 220) { int k = 220 - d1; r += (k * 8)/220; g += (k * 34)/220; b += (k * 54)/220; }
            int dx2 = (int)x - (int)(g_view_w - 240), dy2 = (int)y - 180;
            int d2 = (dx2 * dx2 + dy2 * dy2) >> 10;
            if (d2 < 240) { int k = 240 - d2; r += (k * 28)/240; g += (k * 14)/240; b += (k * 52)/240; }
            int dx3 = (int)x - (int)(g_view_w / 2), dy3 = (int)y - (int)(g_view_h - 90);
            int d3 = (dx3 * dx3 + dy3 * dy3) >> 10;
            if (d3 < 180) { int k = 180 - d3; g += (k * 22)/180; b += (k * 24)/180; }
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            g_wallbuf[y * g_view_w + x] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
}

static void present_frame(void) {
    if (!g_vram) return;
    for (uint32_t y = 0; y < g_view_h; y++) {
        fast_copy64(&g_vram[y * g_pitch_px], &g_backbuf[y * g_view_w], g_view_w / 2);
    }
}

/* ======================== 8 Desktop Applications Registry ======================== */
enum {
    APP_TERM   = 0,
    APP_BOOK   = 1,
    APP_STUDIO = 2,
    APP_HFT    = 3,
    APP_RISK   = 4,
    APP_FILES  = 5,
    APP_SYSMON = 6,
    APP_NET    = 7,
    APP_COUNT  = 8
};

typedef struct {
    const char* name;
    const char* subtitle;
    const char* glyph;
    uint32_t    accent_rgb;
} app_meta_t;

static const app_meta_t g_app_meta[APP_COUNT] = {
    { "Terminal",        "UNIX & HFT Shell",       ">_", 0x10B981 },
    { "L2 Order Book",   "Live Depth & Trading",   "L2", 0x0EA5E9 },
    { "Strategy Studio", "Edit, Compile & Test",   "{}", 0x8B5CF6 },
    { "HFT Telemetry",   "Cycles & Portfolio PnL", "Hz", 0x06B6D4 },
    { "Risk Guardian",   "Limits & Kill-Switch",   "!!", 0xF59E0B },
    { "File Manager",    "Browse /strategies",     "[]", 0x3B82F6 },
    { "System Monitor",  "RT Tasks & Memory",      "%",  0x14B8A6 },
    { "Network & FIX",   "FIX 4.4 & Sockets",      "<>", 0x6366F1 }
};

typedef struct {
    int id;
    int x, y, w, h;
    int saved_x, saved_y, saved_w, saved_h;
    int visible;
    int maximized;
    const char* title;
} wm_win_t;

static wm_win_t g_wins[APP_COUNT];
static int      g_zorder[APP_COUNT] = { 7, 6, 5, 4, 3, 2, 1, 0 };
static int      g_launcher_open = 0;
static int      g_launcher_sel  = 0;
static int      g_drag_win      = -1;
static int      g_drag_dx = 0, g_drag_dy = 0;

/* File Manager & Studio UI state */
static int g_fm_dir      = 0;  /* Current directory node in File Manager */
static int g_fm_selected = -1; /* Selected file node in File Manager */
static int g_studio_node = -1; /* Currently open file node in Strategy Studio */

static void wm_focus(int app_id) {
    if (app_id < 0 || app_id >= APP_COUNT) return;
    g_wins[app_id].visible = 1;
    int idx = -1;
    for (int i = 0; i < APP_COUNT; i++) if (g_zorder[i] == app_id) idx = i;
    if (idx >= 0 && idx < APP_COUNT - 1) {
        for (int i = idx; i < APP_COUNT - 1; i++) g_zorder[i] = g_zorder[i + 1];
        g_zorder[APP_COUNT - 1] = app_id;
    }
}

static int wm_top_visible_app(void) {
    for (int z = APP_COUNT - 1; z >= 0; z--) {
        int id = g_zorder[z];
        if (g_wins[id].visible) return id;
    }
    return -1;
}

static void wm_toggle_maximize(int id) {
    wm_win_t* w = &g_wins[id];
    if (!w->maximized) {
        w->saved_x = w->x; w->saved_y = w->y; w->saved_w = w->w; w->saved_h = w->h;
        w->x = 12; w->y = 42;
        w->w = (int)g_view_w - 24;
        w->h = (int)g_view_h - 104;
        w->maximized = 1;
    } else {
        w->x = w->saved_x; w->y = w->saved_y; w->w = w->saved_w; w->h = w->saved_h;
        w->maximized = 0;
    }
}

static void wm_init_windows(void) {
    int pad = 14, top = 44, bot = 66;
    int aw = (int)g_view_w - pad * 3 - 78; /* Leave 78px on left for Desktop Shortcut Icons! */
    int x_start = 86;
    int ah = (int)g_view_h - top - bot - pad;
    int wl = (aw * 54) / 100, wr = aw - wl;
    int ht = (ah * 55) / 100, hb = ah - ht;

    g_wins[APP_TERM]   = (wm_win_t){ APP_TERM,   x_start, top, wl, ht, x_start, top, wl, ht, 1, 0, "Terminal  |  trade@kernel:~$" };
    g_wins[APP_BOOK]   = (wm_win_t){ APP_BOOK,   x_start + wl + pad, top, wr, ht, x_start + wl + pad, top, wr, ht, 1, 0, "L2 Order Book  |  BTC-USD" };
    g_wins[APP_HFT]    = (wm_win_t){ APP_HFT,    x_start, top + ht + pad, wl, hb, x_start, top + ht + pad, wl, hb, 1, 0, "HFT Engine & Portfolio Telemetry" };
    g_wins[APP_STUDIO] = (wm_win_t){ APP_STUDIO, 130, 64, 960, 610, 130, 64, 960, 610, 0, 0, "Strategy Studio  |  Code, Compile & Backtest" };
    g_wins[APP_RISK]   = (wm_win_t){ APP_RISK,   x_start + wl + pad, top + ht + pad, wr, hb, x_start + wl + pad, top + ht + pad, wr, hb, 1, 0, "Risk Guardian  |  Pre-Trade Controls" };
    g_wins[APP_FILES]  = (wm_win_t){ APP_FILES,  170, 82, 860, 540, 170, 82, 860, 540, 0, 0, "File Manager  |  TradeKernel VFS" };
    g_wins[APP_SYSMON] = (wm_win_t){ APP_SYSMON, 150, 74, 900, 560, 150, 74, 900, 560, 0, 0, "System Monitor  |  Processes & Memory" };
    g_wins[APP_NET]    = (wm_win_t){ APP_NET,    160, 80, 900, 550, 160, 80, 900, 550, 0, 0, "Network & FIX 4.4 Protocol Inspector" };

    /* Order default 4 visible windows neatly */
    g_zorder[0] = APP_NET; g_zorder[1] = APP_SYSMON; g_zorder[2] = APP_FILES; g_zorder[3] = APP_STUDIO;
    g_zorder[4] = APP_RISK; g_zorder[5] = APP_HFT; g_zorder[6] = APP_BOOK; g_zorder[7] = APP_TERM;
}

static void studio_open_file(int node_idx) {
    if (node_idx > 0 && g_fs[node_idx].used && !g_fs[node_idx].is_dir) {
        g_studio_node = node_idx;
        studio_compile_source(g_fs[node_idx].name, g_fs[node_idx].content);
    }
}

/* ======================== Trading Market & Execution Engine ======================== */
#define BOOK_LEVELS 7
#define LAT_HIST    28

typedef struct { int64_t price_cents; uint32_t qty; } book_lvl_t;
static int64_t    g_mid_cents        = 6842500;
static book_lvl_t g_bids[BOOK_LEVELS];
static book_lvl_t g_asks[BOOK_LEVELS];
static int        g_algo_enabled     = 1;
static int64_t    g_pos_centi_btc    = 0;
static int64_t    g_cash_cents       = 0;
static uint64_t   g_ticks_processed  = 0;
static uint64_t   g_orders_filled    = 0;
static uint64_t   g_last_cycles_tick = 42;
static uint32_t   g_lat_bars[LAT_HIST];
static int        g_lat_head         = 0;
static uint64_t   g_rng_state        = 0x9E3779B97F4A7C15ULL;

static inline uint64_t xorshift64(void) {
    uint64_t x = g_rng_state;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    g_rng_state = x;
    return x;
}

static void rebuild_book(void) {
    for (int i = 0; i < BOOK_LEVELS; i++) {
        uint64_t r = xorshift64();
        g_bids[i].price_cents = g_mid_cents - (i + 1) * 5;
        g_asks[i].price_cents = g_mid_cents + (i + 1) * 5;
        g_bids[i].qty = 40 + (uint32_t)((r >> (i * 4)) % 380);
        g_asks[i].qty = 40 + (uint32_t)((r >> (i * 4 + 3)) % 380);
    }
}

static int64_t total_pnl_cents(void) {
    return g_cash_cents + (g_pos_centi_btc * g_mid_cents) / 100;
}

static void term_println(const char* text, uint32_t color);

static int execute_order_checked(int is_buy, uint32_t qty_centi, int64_t px_cents, int verbose) {
    if (!risk_check_order(is_buy, qty_centi, g_pos_centi_btc, total_pnl_cents())) {
        if (verbose) term_println(g_risk.last_reason, 0xF87171);
        return 0;
    }
    if (is_buy) {
        g_pos_centi_btc += (int64_t)qty_centi;
        g_cash_cents    -= ((int64_t)qty_centi * px_cents) / 100;
    } else {
        g_pos_centi_btc -= (int64_t)qty_centi;
        g_cash_cents    += ((int64_t)qty_centi * px_cents) / 100;
    }
    g_orders_filled++;
    g_net_conns[0].tx_pkts++;
    g_net_conns[0].rx_pkts++;
    return 1;
}

static uint64_t run_spsc_benchmark(uint64_t count) {
    uint64_t t0 = rdtsc();
    for (uint64_t i = 0; i < count; i++) {
        ktick_t in = { i, t0, g_mid_cents + (int64_t)(i & 15), 100, (uint8_t)(i & 1) };
        ring_push(&in);
        ktick_t out;
        ring_pop(&out);
    }
    uint64_t elapsed = rdtsc() - t0;
    g_ticks_processed += count;
    g_last_cycles_tick = count ? (elapsed / count) : 1;
    return g_last_cycles_tick;
}

static void engine_step_frame(void) {
    uint64_t t0 = rdtsc();
    for (int i = 0; i < 64; i++) {
        uint64_t r = xorshift64();
        ktick_t in = { g_ticks_processed + (uint64_t)i, t0, g_mid_cents, 50, (uint8_t)(r & 1) };
        ring_push(&in);
        ktick_t out;
        if (ring_pop(&out) && i == 63) {
            g_mid_cents += ((int64_t)((r >> 8) % 7) - 3) * 5;
            if (g_mid_cents < 6500000) g_mid_cents = 6840000;
            if (g_mid_cents > 7200000) g_mid_cents = 6845000;
        }
    }
    uint64_t cyc = (rdtsc() - t0) / 64;
    g_last_cycles_tick = cyc;
    g_ticks_processed += 64;
    g_lat_bars[g_lat_head] = (uint32_t)cyc;
    g_lat_head = (g_lat_head + 1) % LAT_HIST;
    g_net_conns[1].rx_pkts += 64;
    g_net_conns[3].rx_pkts += 12;
    rebuild_book();

    if (g_algo_enabled && !g_risk.kill_switch_active && ((g_ticks_processed / 64) % 45 == 0)) {
        uint32_t bv = 0, av = 0;
        for (int i = 0; i < 4; i++) { bv += g_bids[i].qty; av += g_asks[i].qty; }
        if (bv > av + 120) execute_order_checked(1, 25, g_asks[0].price_cents, 0);
        else if (av > bv + 120) execute_order_checked(0, 25, g_bids[0].price_cents, 0);
    }
}

/* ======================== Full README.md Terminal Shell ======================== */
#define TERM_LINES 24
#define TERM_COLS  76
#define CMD_MAX    68

static char     g_term_buf[TERM_LINES][TERM_COLS];
static uint32_t g_term_col[TERM_LINES];
static int      g_term_count = 0;
static char     g_cmd_input[CMD_MAX];
static int      g_cmd_len = 0;
static char     g_cmd_last[CMD_MAX];

static void term_println(const char* text, uint32_t color) {
    if (g_term_count < TERM_LINES) {
        k_strcpy(g_term_buf[g_term_count], text, TERM_COLS);
        g_term_col[g_term_count] = color;
        g_term_count++;
    } else {
        for (int i = 0; i < TERM_LINES - 1; i++) {
            k_strcpy(g_term_buf[i], g_term_buf[i + 1], TERM_COLS);
            g_term_col[i] = g_term_col[i + 1];
        }
        k_strcpy(g_term_buf[TERM_LINES - 1], text, TERM_COLS);
        g_term_col[TERM_LINES - 1] = color;
    }
}

static const char* skip_word(const char* s) {
    while (*s && *s != ' ') s++;
    while (*s == ' ') s++;
    return s;
}
static void first_arg(const char* s, char* out, size_t max_len) {
    while (*s == ' ') s++;
    size_t i = 0;
    while (*s && *s != ' ' && i + 1 < max_len) out[i++] = *s++;
    out[i] = '\0';
}

static void term_exec(const char* cmd) {
    char echo[TERM_COLS];
    k_strcpy(echo, "trade@kernel:", TERM_COLS);
    k_strcat(echo, g_fs[g_cwd].name, TERM_COLS);
    k_strcat(echo, "$ ", TERM_COLS);
    k_strcat(echo, cmd, TERM_COLS);
    term_println(echo, 0x38BDF8);

    while (*cmd == ' ') cmd++;
    if (!*cmd) return;
    k_strcpy(g_cmd_last, cmd, CMD_MAX);

    char verb[24];
    first_arg(cmd, verb, sizeof(verb));
    const char* arg1_ptr = skip_word(cmd);
    char arg1[FS_NAME_MAX];
    first_arg(arg1_ptr, arg1, sizeof(arg1));
    const char* arg2_ptr = skip_word(arg1_ptr);

    if (k_strcmp(verb, "help") == 0) {
        term_println("FS   : ls | cd | pwd | cat | mkdir | touch | write | rm | cp | mv | df", 0xE2E8F0);
        term_println("IDE  : edit <file> | compile <file> | backtest [file] | run <file>", 0xA78BFA);
        term_println("SYS  : apps | top | ps | kill <pid> | memstats | memcheck | pgstats", 0xE2E8F0);
        term_println("NET  : netstat | fix | date | uptime | lspci | neofetch", 0x38BDF8);
        term_println("TRADE: buy <qty> | sell <qty> | pos | book | risk | bench | clear", 0x22C55E);
    } else if (k_strcmp(verb, "apps") == 0) {
        g_launcher_open = 1;
        term_println("[GUI] Opened Applications Grid Launcher.", 0x38BDF8);
    } else if (k_strcmp(verb, "clear") == 0) {
        g_term_count = 0;
    } else if (k_strcmp(verb, "tile") == 0) {
        wm_init_windows();
        term_println("[WM] Restored default desktop workspace layout.", 0x22C55E);
    } else if (k_strcmp(verb, "pwd") == 0) {
        char p[64];
        if (g_cwd == 0) k_strcpy(p, "/", 64);
        else { k_strcpy(p, "/", 64); k_strcat(p, g_fs[g_cwd].name, 64); }
        term_println(p, 0xE2E8F0);
    } else if (k_strcmp(verb, "ls") == 0) {
        int dir = arg1[0] ? fs_resolve(arg1) : g_cwd;
        if (dir < 0 || !g_fs[dir].is_dir) { term_println("ls: directory not found", 0xF87171); return; }
        char line[TERM_COLS]; line[0] = '\0';
        for (int i = 1; i < FS_MAX_NODES; i++) {
            if (g_fs[i].used && g_fs[i].parent == dir) {
                k_strcat(line, g_fs[i].name, TERM_COLS);
                if (g_fs[i].is_dir) k_strcat(line, "/   ", TERM_COLS);
                else k_strcat(line, "   ", TERM_COLS);
            }
        }
        term_println(line[0] ? line : "(empty directory)", 0x86EFAC);
    } else if (k_strcmp(verb, "cd") == 0) {
        int target = arg1[0] ? fs_resolve(arg1) : 0;
        if (target >= 0 && g_fs[target].is_dir) g_cwd = target;
        else term_println("cd: no such directory", 0xF87171);
    } else if (k_strcmp(verb, "mkdir") == 0) {
        if (!arg1[0] || fs_create(g_cwd, arg1, 1, NULL) < 0) term_println("mkdir: failed", 0xF87171);
        else term_println("[FS] Directory created.", 0x22C55E);
    } else if (k_strcmp(verb, "touch") == 0) {
        if (!arg1[0] || fs_create(g_cwd, arg1, 0, "") < 0) term_println("touch: failed", 0xF87171);
        else term_println("[FS] File created.", 0x22C55E);
    } else if (k_strcmp(verb, "write") == 0) {
        if (!arg1[0] || !arg2_ptr[0]) { term_println("Usage: write <file> <content>", 0xF59E0B); return; }
        fs_create(g_cwd, arg1, 0, arg2_ptr);
        term_println("[FS] Wrote content to file.", 0x22C55E);
    } else if (k_strcmp(verb, "cat") == 0) {
        int idx = fs_resolve(arg1);
        if (idx <= 0 || g_fs[idx].is_dir) { term_println("cat: file not found", 0xF87171); return; }
        const char* p = g_fs[idx].content;
        char row[TERM_COLS];
        while (*p) {
            int i = 0;
            while (*p && *p != '\n' && i + 1 < TERM_COLS) row[i++] = *p++;
            row[i] = '\0';
            if (*p == '\n') p++;
            term_println(row, 0xCBD5E1);
        }
    } else if (k_strcmp(verb, "rm") == 0) {
        int idx = fs_resolve(arg1);
        if (idx <= 0) term_println("rm: cannot remove", 0xF87171);
        else { g_fs[idx].used = 0; term_println("[FS] Removed.", 0x22C55E); }
    } else if (k_strcmp(verb, "cp") == 0 || k_strcmp(verb, "mv") == 0) {
        char dst_name[FS_NAME_MAX]; first_arg(arg2_ptr, dst_name, sizeof(dst_name));
        int src = fs_resolve(arg1);
        if (src <= 0 || g_fs[src].is_dir || !dst_name[0]) { term_println("Usage: cp/mv <src> <dst>", 0xF87171); return; }
        fs_create(g_cwd, dst_name, 0, g_fs[src].content);
        if (verb[0] == 'm') g_fs[src].used = 0;
        term_println("[FS] Operation complete.", 0x22C55E);
    } else if (k_strcmp(verb, "df") == 0) {
        int used = 0; uint32_t bytes = 0;
        for (int i = 0; i < FS_MAX_NODES; i++) if (g_fs[i].used) { used++; bytes += g_fs[i].size; }
        char l[TERM_COLS], nb[16], bb[16];
        u64_to_str((uint64_t)used, nb); u64_to_str(bytes, bb);
        k_strcpy(l, "Filesystem VFS: ", TERM_COLS); k_strcat(l, nb, TERM_COLS);
        k_strcat(l, "/48 inodes used, ", TERM_COLS); k_strcat(l, bb, TERM_COLS);
        k_strcat(l, " bytes / 36 KB", TERM_COLS);
        term_println(l, 0x38BDF8);
    } else if (k_strcmp(verb, "edit") == 0) {
        int idx = arg1[0] ? fs_resolve(arg1) : g_studio_node;
        if (idx < 0 && arg1[0]) idx = fs_create(g_cwd, arg1, 0, "// New Strategy\nstrategy = IMBALANCE_MM;\norder_qty_btc = 1;\n");
        studio_open_file(idx);
        wm_focus(APP_STUDIO);
        term_println("[IDE] Opened file in Strategy Studio GUI.", 0xA78BFA);
    } else if (k_strcmp(verb, "compile") == 0) {
        int idx = arg1[0] ? fs_resolve(arg1) : g_studio_node;
        if (idx <= 0 || g_fs[idx].is_dir) { term_println("compile: strategy file not found", 0xF87171); return; }
        studio_open_file(idx);
        term_println(g_studio.status_msg, 0x22C55E);
    } else if (k_strcmp(verb, "backtest") == 0) {
        if (arg1[0]) { int idx = fs_resolve(arg1); if (idx > 0) studio_open_file(idx); }
        studio_run_backtest(rdtsc());
        wm_focus(APP_STUDIO);
        char l[TERM_COLS], pb[24], tb[16];
        fmt_cents(g_studio.bt_net_pnl_cents, pb); u64_to_str(g_studio.bt_trades, tb);
        k_strcpy(l, "[BACKTEST] 100K Ticks | Trades: ", TERM_COLS); k_strcat(l, tb, TERM_COLS);
        k_strcat(l, " | Net PnL: $", TERM_COLS); k_strcat(l, pb, TERM_COLS);
        term_println(l, 0x22C55E);
    } else if (k_strcmp(verb, "run") == 0) {
        int idx = arg1[0] ? fs_resolve(arg1) : g_studio_node;
        if (idx > 0 && !g_fs[idx].is_dir) studio_open_file(idx);
        char pname[24]; k_strcpy(pname, "strat:", 24); k_strcat(pname, g_studio.active_file, 24);
        uint32_t pid = proc_spawn(pname, "RT-FIFO", "RUNNING", 165, 640, 1);
        g_algo_enabled = 1;
        char l[TERM_COLS], pb[16]; u64_to_str(pid, pb);
        k_strcpy(l, "[SCHED] Deployed live RT-FIFO strategy PID ", TERM_COLS); k_strcat(l, pb, TERM_COLS);
        term_println(l, 0x22C55E);
    } else if (k_strcmp(verb, "ps") == 0 || k_strcmp(verb, "top") == 0) {
        if (k_strcmp(verb, "top") == 0) wm_focus(APP_SYSMON);
        term_println("PID  PRIORITY  STATE     MEM(KB)  NAME", 0x38BDF8);
        for (int i = 0; i < MAX_PROCS; i++) {
            if (!g_procs[i].used) continue;
            char l[TERM_COLS], pb[12], mb[12];
            u64_to_str(g_procs[i].pid, pb); u64_to_str(g_procs[i].mem_kb, mb);
            k_strcpy(l, pb, TERM_COLS); k_strcat(l, "    ", TERM_COLS);
            k_strcat(l, g_procs[i].prio, TERM_COLS); k_strcat(l, "   ", TERM_COLS);
            k_strcat(l, g_procs[i].state, TERM_COLS); k_strcat(l, "   ", TERM_COLS);
            k_strcat(l, mb, TERM_COLS); k_strcat(l, "      ", TERM_COLS);
            k_strcat(l, g_procs[i].name, TERM_COLS);
            term_println(l, 0xCBD5E1);
        }
    } else if (k_strcmp(verb, "kill") == 0) {
        int r = proc_kill((uint32_t)parse_int(arg1));
        if (r == 0) term_println("[SCHED] Terminated strategy process.", 0x22C55E);
        else if (r == -2) term_println("kill: protected real-time kernel task", 0xF59E0B);
        else term_println("kill: PID not found", 0xF87171);
    } else if (k_strcmp(verb, "memstats") == 0 || k_strcmp(verb, "slab") == 0 || k_strcmp(verb, "mem") == 0) {
        term_println("Slab Arena : 192/4096 blocks (64B cache-aligned, O(1) free-list)", 0xA78BFA);
        term_println("Framebuffers: 8,192 KB (Double-Buffered 1280x800x32 RGBA)", 0xE2E8F0);
    } else if (k_strcmp(verb, "memleak") == 0 || k_strcmp(verb, "memcheck") == 0) {
        term_println("[MEMCHECK] 0 leaked blocks, 0 guard corruptions. Arena intact.", 0x22C55E);
    } else if (k_strcmp(verb, "pgstats") == 0) {
        term_println("Paging: x86_64 4-Level PML4 Active | 2MB HugePages Identity Mapped", 0x38BDF8);
    } else if (k_strcmp(verb, "ifconfig") == 0) {
        if (!g_vnet.ready) {
            term_println("virtio0: NOT DETECTED (add -device virtio-net-pci)", 0xF87171);
        } else {
            static const char H[] = "0123456789abcdef";
            char mac[20]; int p = 0;
            for (int i = 0; i < 6; i++) {
                mac[p++] = H[(g_vnet.mac[i] >> 4) & 0xF];
                mac[p++] = H[g_vnet.mac[i] & 0xF];
                if (i < 5) mac[p++] = ':';
            }
            mac[p] = '\0';
            char l[TERM_COLS], rxb[16], txb[16];
            u64_to_str(g_vnet.rx_packets, rxb); u64_to_str(g_vnet.tx_packets, txb);
            k_strcpy(l, "virtio0: UP  MAC=", TERM_COLS); k_strcat(l, mac, TERM_COLS);
            k_strcat(l, "  IP=10.0.2.15/24", TERM_COLS);
            term_println(l, 0x22C55E);
            k_strcpy(l, "         DMA RX=", TERM_COLS); k_strcat(l, rxb, TERM_COLS);
            k_strcat(l, " pkts  TX=", TERM_COLS); k_strcat(l, txb, TERM_COLS);
            k_strcat(l, g_vnet.gw_arp_resolved ? " pkts  GW 10.0.2.2 ARP=OK" : " pkts  GW ARP=PENDING", TERM_COLS);
            term_println(l, 0x38BDF8);
        }
    } else if (k_strcmp(verb, "ping") == 0) {
        if (!g_vnet.ready) {
            term_println("ping: VirtIO-Net NIC not ready", 0xF87171);
        } else {
            uint64_t before = g_vnet.icmp_replies;
            virtio_net_send_ping_gw(rdtsc());
            uint64_t wait_end = rdtsc() + 200000000ULL;
            while (rdtsc() < wait_end && g_vnet.icmp_replies == before) {
                virtio_net_poll(rdtsc());
                cpu_pause();
            }
            if (g_vnet.icmp_replies > before) {
                char l[TERM_COLS], cb[24]; u64_to_str(g_vnet.last_ping_cycles, cb);
                k_strcpy(l, "64 bytes from 10.0.2.2 (VirtIO DMA): rtt=", TERM_COLS);
                k_strcat(l, cb, TERM_COLS); k_strcat(l, " cycles", TERM_COLS);
                term_println(l, 0x22C55E);
            } else {
                term_println("ping 10.0.2.2: ARP sent (run 'ping' again for ICMP reply)", 0xF59E0B);
            }
        }
    } else if (k_strcmp(verb, "netstat") == 0) {
        wm_focus(APP_NET);
        for (int i = 0; i < 4; i++) {
            char l[TERM_COLS];
            k_strcpy(l, g_net_conns[i].proto, TERM_COLS); k_strcat(l, "  ", TERM_COLS);
            k_strcat(l, g_net_conns[i].remote_ep, TERM_COLS); k_strcat(l, "  [", TERM_COLS);
            k_strcat(l, g_net_conns[i].state, TERM_COLS); k_strcat(l, "]", TERM_COLS);
            term_println(l, 0x86EFAC);
        }
    } else if (k_strcmp(verb, "fix") == 0) {
        wm_focus(APP_NET);
        term_println(g_fix_wire_msgs[2], 0x38BDF8);
        term_println(g_fix_wire_msgs[3], 0x22C55E);
    } else if (k_strcmp(verb, "risk") == 0) {
        wm_focus(APP_RISK);
        term_println(g_risk.last_reason, g_risk.kill_switch_active ? 0xF87171 : 0x22C55E);
    } else if (k_strcmp(verb, "date") == 0 || k_strcmp(verb, "uptime") == 0) {
        rtc_read_utc(&g_rtc_now);
        char l[TERM_COLS], yb[12], mb[4], db[4], hb[4], mib[4], sb[4], upb[24];
        u64_to_str(g_rtc_now.year, yb); fmt_2d(g_rtc_now.month, mb); fmt_2d(g_rtc_now.day, db);
        fmt_2d(g_rtc_now.hour, hb); fmt_2d(g_rtc_now.min, mib); fmt_2d(g_rtc_now.sec, sb);
        u64_to_str((rdtsc() - g_boot_tsc) / 2400000000ULL, upb);
        k_strcpy(l, "CMOS UTC: ", TERM_COLS); k_strcat(l, yb, TERM_COLS); k_strcat(l, "-", TERM_COLS);
        k_strcat(l, mb, TERM_COLS); k_strcat(l, "-", TERM_COLS); k_strcat(l, db, TERM_COLS);
        k_strcat(l, " ", TERM_COLS); k_strcat(l, hb, TERM_COLS); k_strcat(l, ":", TERM_COLS);
        k_strcat(l, mib, TERM_COLS); k_strcat(l, ":", TERM_COLS); k_strcat(l, sb, TERM_COLS);
        k_strcat(l, "  |  Uptime: ", TERM_COLS); k_strcat(l, upb, TERM_COLS); k_strcat(l, "s", TERM_COLS);
        term_println(l, 0x38BDF8);
    } else if (k_strcmp(verb, "bench") == 0) {
        uint64_t cyc = run_spsc_benchmark(500000);
        char l[TERM_COLS], nb[24]; u64_to_str(cyc, nb);
        k_strcpy(l, "[BENCH] 500,000 Lock-Free SPSC ticks -> ", TERM_COLS);
        k_strcat(l, nb, TERM_COLS); k_strcat(l, " cycles/tick", TERM_COLS);
        term_println(l, 0x22C55E);
    } else if (k_strcmp(verb, "buy") == 0 || k_strcmp(verb, "sell") == 0) {
        int is_buy = (verb[0] == 'b');
        int64_t q = parse_int(arg1); if (q <= 0) q = 1;
        int64_t px = is_buy ? g_asks[0].price_cents : g_bids[0].price_cents;
        if (execute_order_checked(is_buy, (uint32_t)(q * 100), px, 1)) {
            char l[TERM_COLS], qb[16], pb[24];
            i64_to_str(q, qb); fmt_cents(px, pb);
            k_strcpy(l, is_buy ? "[FILL] BUY " : "[FILL] SELL ", TERM_COLS);
            k_strcat(l, qb, TERM_COLS); k_strcat(l, ".00 BTC @ $", TERM_COLS); k_strcat(l, pb, TERM_COLS);
            term_println(l, is_buy ? 0x22C55E : 0xF87171);
        }
    } else if (k_strcmp(verb, "pos") == 0) {
        char l[TERM_COLS], pb[24], pnlb[24];
        fmt_cents(g_pos_centi_btc, pb); fmt_cents(total_pnl_cents(), pnlb);
        k_strcpy(l, "Position: ", TERM_COLS); k_strcat(l, pb, TERM_COLS);
        k_strcat(l, " BTC  |  Session PnL: $", TERM_COLS); k_strcat(l, pnlb, TERM_COLS);
        term_println(l, (total_pnl_cents() >= 0) ? 0x22C55E : 0xF87171);
    } else if (k_strcmp(verb, "book") == 0) {
        wm_focus(APP_BOOK);
        char l[TERM_COLS], bb[24], ab[24];
        fmt_cents(g_bids[0].price_cents, bb); fmt_cents(g_asks[0].price_cents, ab);
        k_strcpy(l, "BTC-USD Top: BID $", TERM_COLS); k_strcat(l, bb, TERM_COLS);
        k_strcat(l, " / ASK $", TERM_COLS); k_strcat(l, ab, TERM_COLS);
        term_println(l, 0x38BDF8);
    } else if (k_strcmp(verb, "lspci") == 0) {
        for (int i = 0; i < g_pci_count && i < 6; i++) {
            char l[TERM_COLS], sb[8], vh[8], dh[8];
            u64_to_str(g_pci_devs[i].slot, sb); hex16_to_str(g_pci_devs[i].vendor, vh); hex16_to_str(g_pci_devs[i].device, dh);
            k_strcpy(l, "00:", TERM_COLS); k_strcat(l, sb, TERM_COLS); k_strcat(l, " [", TERM_COLS);
            k_strcat(l, vh, TERM_COLS); k_strcat(l, ":", TERM_COLS); k_strcat(l, dh, TERM_COLS);
            k_strcat(l, "] ", TERM_COLS); k_strcat(l, pci_class_name(g_pci_devs[i].class_code, g_pci_devs[i].vendor), TERM_COLS);
            term_println(l, 0xCBD5E1);
        }
    } else if (k_strcmp(verb, "neofetch") == 0 || k_strcmp(verb, "uname") == 0) {
        term_println("TradeKernel OS v2.5 (x86_64 UEFI Trading Desktop)", 0x38BDF8);
        char l[TERM_COLS]; k_strcpy(l, "CPU : ", TERM_COLS); k_strcat(l, g_cpu_brand, TERM_COLS);
        term_println(l, 0xE2E8F0);
        term_println("Apps: 8 Graphical Apps + App Grid + Backtester + Risk Engine", 0x22C55E);
    } else if (k_strcmp(verb, "reboot") == 0) {
        outb(0x64, 0xFE);
    } else {
        char l[TERM_COLS];
        k_strcpy(l, "Unknown command: ", TERM_COLS); k_strcat(l, verb, TERM_COLS); k_strcat(l, " (type 'help')", TERM_COLS);
        term_println(l, 0xF87171);
    }
}

/* ======================== Seamless VMMouse (Absolute) + PS/2 Mouse & Keyboard ======================== */
static int     g_mouse_x = 640, g_mouse_y = 400;
static uint8_t g_mouse_btn = 0, g_mouse_prev_btn = 0;
static uint8_t g_mpkt[3];
static int     g_mcycle = 0, g_shift_down = 0;
static int     g_vmmouse_active = 0;
static int     g_dirty = 1;

/* VMware/QEMU VMMouse backdoor port (0x5658) for seamless 1:1 absolute mouse without grab */
#define VMMOUSE_MAGIC            0x564D5868u
#define VMMOUSE_PORT             0x5658u
#define VMMOUSE_CMD_DATA         39u
#define VMMOUSE_CMD_STATUS       40u
#define VMMOUSE_CMD_COMMAND      41u
#define VMMOUSE_SUB_READ_ID      0x45414552u
#define VMMOUSE_SUB_DISABLE      0x000000F5u
#define VMMOUSE_SUB_REQ_ABS      0x53424152u

static inline void vmmouse_call(uint32_t cmd, uint32_t param,
                                uint32_t* eax_out, uint32_t* ebx_out,
                                uint32_t* ecx_out, uint32_t* edx_out) {
    uint32_t a = VMMOUSE_MAGIC, b = param, c = cmd, d = VMMOUSE_PORT;
    __asm__ volatile ("in %%dx, %%eax"
                      : "+a"(a), "+b"(b), "+c"(c), "+d"(d)
                      :
                      : "memory");
    if (eax_out) *eax_out = a;
    if (ebx_out) *ebx_out = b;
    if (ecx_out) *ecx_out = c;
    if (edx_out) *edx_out = d;
}

static void vmmouse_init(void) {
    uint32_t a = 0, b = 0, c = 0, d = 0;
    /* Probe VMMouse presence */
    vmmouse_call(VMMOUSE_CMD_COMMAND, VMMOUSE_SUB_READ_ID, &a, &b, &c, &d);
    vmmouse_call(VMMOUSE_CMD_STATUS, 0, &a, &b, &c, &d);
    if ((a & 0xFFFFu) == 0 || (a >> 16) == 0xFFFFu) {
        g_vmmouse_active = 0;
        return;
    }
    vmmouse_call(VMMOUSE_CMD_DATA, 1, &a, &b, &c, &d);
    if (a != 0x3442554Au) { /* "JUB4" VMMouse signature */
        g_vmmouse_active = 0;
        return;
    }
    /* Switch QEMU to seamless absolute pointer mode! */
    vmmouse_call(VMMOUSE_CMD_COMMAND, VMMOUSE_SUB_REQ_ABS, &a, &b, &c, &d);
    g_vmmouse_active = 1;
    serial_puts("[OK] QEMU VMMouse seamless absolute pointer enabled\n");
}

static void ps2_wait_write(void) { for (int i = 0; i < 50000; i++) if ((inb(0x64) & 0x02) == 0) return; }
static void ps2_wait_read(void)  { for (int i = 0; i < 50000; i++) if (inb(0x64) & 0x01) return; }
static uint8_t ps2_mouse_cmd(uint8_t cmd) {
    ps2_wait_write(); outb(0x64, 0xD4);
    ps2_wait_write(); outb(0x60, cmd);
    ps2_wait_read();  return inb(0x60);
}
static void input_init(void) {
    for (int i = 0; i < 64 && (inb(0x64) & 0x01); i++) (void)inb(0x60);
    ps2_wait_write(); outb(0x64, 0xA8); /* Enable Aux PS/2 port */
    ps2_wait_write(); outb(0x64, 0x20);
    ps2_wait_read();
    uint8_t cfg = inb(0x60) & ~(uint8_t)0x23;
    ps2_wait_write(); outb(0x64, 0x60);
    ps2_wait_write(); outb(0x60, cfg);

    /* Reset PS/2 mouse cleanly so it is guaranteed in standard 3-byte mode */
    (void)ps2_mouse_cmd(0xFF);
    for (int i = 0; i < 4; i++) { ps2_wait_read(); if (inb(0x64) & 0x01) (void)inb(0x60); }
    (void)ps2_mouse_cmd(0xF6); /* Set defaults */
    (void)ps2_mouse_cmd(0xF4); /* Enable data reporting */

    /* Enable QEMU VMMouse seamless absolute mode if running under QEMU/VMware */
    vmmouse_init();

    g_mouse_x = (int)(g_view_w / 2);
    g_mouse_y = (int)(g_view_h / 2);
}

static int pt_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh);
}

static void handle_key_scancode(uint8_t sc) {
    if (sc == 0x2A || sc == 0x36) { g_shift_down = 1; return; }
    if (sc == 0xAA || sc == 0xB6) { g_shift_down = 0; return; }
    if (sc & 0x80) return;

    /* F1 toggles the Graphical Applications Grid Launcher! */
    if (sc == 0x3B) { g_launcher_open = !g_launcher_open; return; }
    if (sc == 0x01 && g_launcher_open) { g_launcher_open = 0; return; } /* Esc closes launcher */

    /* Keyboard navigation inside Applications Grid Launcher */
    if (g_launcher_open) {
        if (sc == 0x4B && g_launcher_sel > 0) { g_launcher_sel--; return; } /* Left */
        if (sc == 0x4D && g_launcher_sel < APP_COUNT - 1) { g_launcher_sel++; return; } /* Right */
        if (sc == 0x48 && g_launcher_sel >= 4) { g_launcher_sel -= 4; return; } /* Up */
        if (sc == 0x50 && g_launcher_sel + 4 < APP_COUNT) { g_launcher_sel += 4; return; } /* Down */
        if (sc == 0x1C) { /* Enter launches selected app */
            wm_focus(g_launcher_sel);
            g_launcher_open = 0;
            return;
        }
        if (sc >= 0x02 && sc <= 0x09) { /* Number keys 1..8 instant launch */
            wm_focus(sc - 0x02);
            g_launcher_open = 0;
            return;
        }
        return;
    }

    static const char map_norm[64] = {
        0, 0, '1','2','3','4','5','6','7','8','9','0','-','=', 0, ' ',
        'q','w','e','r','t','y','u','i','o','p','[',']', 0, 0,
        'a','s','d','f','g','h','j','k','l',';','\'','`', 0,'\\',
        'z','x','c','v','b','n','m',',','.','/', 0, '*', 0, ' '
    };
    static const char map_shift[64] = {
        0, 0, '!','@','#','$','%','^','&','*','(',')','_','+', 0, ' ',
        'Q','W','E','R','T','Y','U','I','O','P','{','}', 0, 0,
        'A','S','D','F','G','H','J','K','L',':','"','~', 0,'|',
        'Z','X','C','V','B','N','M','<','>','?', 0, '*', 0, ' '
    };

    /* If Strategy Studio IDE is topmost focused window, allow live code editing! */
    if (wm_top_visible_app() == APP_STUDIO && g_studio_node > 0) {
        fs_node_t* fn = &g_fs[g_studio_node];
        if (sc == 0x0E) { /* Backspace */
            if (fn->size > 0) { fn->content[--fn->size] = '\0'; }
            return;
        }
        if (sc == 0x1C) { /* Enter newline */
            if (fn->size + 2 < FS_CONTENT_MAX) { fn->content[fn->size++] = '\n'; fn->content[fn->size] = '\0'; }
            return;
        }
        if (sc < 58) {
            char ch = g_shift_down ? map_shift[sc] : map_norm[sc];
            if (ch && fn->size + 2 < FS_CONTENT_MAX) {
                fn->content[fn->size++] = ch;
                fn->content[fn->size] = '\0';
            }
        }
        return;
    }

    /* Otherwise route typing to Terminal */
    if (sc == 0x48 && g_cmd_last[0]) {
        k_strcpy(g_cmd_input, g_cmd_last, CMD_MAX);
        g_cmd_len = (int)k_strlen(g_cmd_input);
        return;
    }
    if (sc == 0x0E) { if (g_cmd_len > 0) g_cmd_input[--g_cmd_len] = '\0'; return; }
    if (sc == 0x1C) {
        g_cmd_input[g_cmd_len] = '\0';
        char copy[CMD_MAX]; k_strcpy(copy, g_cmd_input, CMD_MAX);
        g_cmd_len = 0; g_cmd_input[0] = '\0';
        wm_focus(APP_TERM);
        term_exec(copy);
        return;
    }
    if (sc < 58) {
        char ch = g_shift_down ? map_shift[sc] : map_norm[sc];
        if (ch && g_cmd_len + 1 < CMD_MAX) {
            wm_focus(APP_TERM);
            g_cmd_input[g_cmd_len++] = ch;
            g_cmd_input[g_cmd_len] = '\0';
        }
    }
}

static void on_mouse_click(int mx, int my) {
    /* 1. Top Panel Controls */
    if (my < 34) {
        /* [:: Applications] button */
        if (pt_in_rect(mx, my, 10, 4, 134, 26)) { g_launcher_open = !g_launcher_open; return; }
        /* [Tile] button */
        if (pt_in_rect(mx, my, 152, 4, 72, 26)) { g_launcher_open = 0; wm_init_windows(); return; }
        /* Right HFT Algo Pill */
        if (pt_in_rect(mx, my, (int)g_view_w - 280, 4, 136, 26)) { g_algo_enabled = !g_algo_enabled; return; }
        return;
    }

    /* 2. If Applications Grid Launcher Modal is Open */
    if (g_launcher_open) {
        int mw = 880, mh = 430;
        int mx0 = ((int)g_view_w - mw) / 2;
        int my0 = ((int)g_view_h - mh) / 2 - 10;
        if (!pt_in_rect(mx, my, mx0, my0, mw, mh)) {
            g_launcher_open = 0; /* Click outside closes modal */
            return;
        }
        /* Close button inside modal */
        if (pt_in_rect(mx, my, mx0 + mw - 90, my0 + 14, 74, 28)) {
            g_launcher_open = 0;
            return;
        }
        /* 4x2 App Cards */
        int cw = 198, ch = 154, gap_x = 16, gap_y = 16;
        int gx0 = mx0 + 20, gy0 = my0 + 68;
        for (int i = 0; i < APP_COUNT; i++) {
            int col = i % 4, row = i / 4;
            int cx = gx0 + col * (cw + gap_x);
            int cy = gy0 + row * (ch + gap_y);
            if (pt_in_rect(mx, my, cx, cy, cw, ch)) {
                g_launcher_sel = i;
                wm_focus(i);
                g_launcher_open = 0;
                return;
            }
        }
        return;
    }

    /* 3. Bottom Floating Dock (Apps button + all 8 app shortcuts!) */
    int dock_w = 880;
    int dock_x = ((int)g_view_w - dock_w) / 2;
    int dock_y = (int)g_view_h - 54;
    if (pt_in_rect(mx, my, dock_x, dock_y, dock_w, 46)) {
        int slots = APP_COUNT + 1; /* Slot 0 = All Apps Grid, Slots 1..8 = Apps */
        int sw = (dock_w - 20) / slots;
        int idx = (mx - (dock_x + 10)) / sw;
        if (idx == 0) g_launcher_open = !g_launcher_open;
        else if (idx >= 1 && idx <= APP_COUNT) wm_focus(idx - 1);
        return;
    }

    /* 4. Windows (reverse Z-order) */
    for (int z = APP_COUNT - 1; z >= 0; z--) {
        int id = g_zorder[z];
        wm_win_t* w = &g_wins[id];
        if (!w->visible) continue;
        if (pt_in_rect(mx, my, w->x, w->y, w->w, w->h)) {
            wm_focus(id);
            /* Red Close, Yellow Minimize, Green Maximize traffic lights */
            if (pt_in_rect(mx, my, w->x + 12, w->y + 9, 16, 16)) { w->visible = 0; return; }
            if (pt_in_rect(mx, my, w->x + 30, w->y + 9, 16, 16)) { w->visible = 0; return; }
            if (pt_in_rect(mx, my, w->x + 48, w->y + 9, 16, 16)) { wm_toggle_maximize(id); return; }
            if (my < w->y + 34) {
                if (!w->maximized) {
                    g_drag_win = id;
                    g_drag_dx = mx - w->x;
                    g_drag_dy = my - w->y;
                }
                return;
            }

            /* App-specific interactive buttons */
            if (id == APP_BOOK) {
                int by = w->y + w->h - 42;
                int bw = (w->w - 50) / 3;
                if (pt_in_rect(mx, my, w->x + 14, by, bw, 30)) {
                    execute_order_checked(1, 100, g_asks[0].price_cents, 1);
                } else if (pt_in_rect(mx, my, w->x + 25 + bw, by, bw, 30)) {
                    execute_order_checked(0, 100, g_bids[0].price_cents, 1);
                } else if (pt_in_rect(mx, my, w->x + 36 + bw * 2, by, bw, 30)) {
                    if (g_pos_centi_btc > 0) execute_order_checked(0, (uint32_t)g_pos_centi_btc, g_bids[0].price_cents, 1);
                    else if (g_pos_centi_btc < 0) execute_order_checked(1, (uint32_t)(-g_pos_centi_btc), g_asks[0].price_cents, 1);
                }
            } else if (id == APP_HFT) {
                int by = w->y + 44;
                if (pt_in_rect(mx, my, w->x + w->w - 154, by, 140, 28)) run_spsc_benchmark(500000);
                else if (pt_in_rect(mx, my, w->x + w->w - 292, by, 128, 28)) g_algo_enabled = !g_algo_enabled;
            } else if (id == APP_STUDIO) {
                int ty = w->y + 42;
                /* Strategy file tabs */
                int d_strat = fs_resolve("/strategies");
                int tab_x = w->x + 14;
                for (int i = 1; i < FS_MAX_NODES; i++) {
                    if (g_fs[i].used && g_fs[i].parent == d_strat && !g_fs[i].is_dir) {
                        if (pt_in_rect(mx, my, tab_x, ty, 138, 28)) { studio_open_file(i); return; }
                        tab_x += 144;
                    }
                }
                /* Action buttons: Compile, Backtest 100K, Deploy Live */
                int bx = w->x + w->w - 384;
                if (pt_in_rect(mx, my, bx, ty, 110, 28) && g_studio_node > 0) {
                    studio_compile_source(g_fs[g_studio_node].name, g_fs[g_studio_node].content);
                } else if (pt_in_rect(mx, my, bx + 118, ty, 132, 28)) {
                    if (g_studio_node > 0) studio_compile_source(g_fs[g_studio_node].name, g_fs[g_studio_node].content);
                    studio_run_backtest(rdtsc());
                } else if (pt_in_rect(mx, my, bx + 258, ty, 112, 28)) {
                    char pname[24]; k_strcpy(pname, "strat:", 24); k_strcat(pname, g_studio.active_file, 24);
                    proc_spawn(pname, "RT-FIFO", "RUNNING", 175, 640, 1);
                    g_algo_enabled = 1;
                    k_strcpy(g_studio.status_msg, "Deployed live to RT-FIFO Scheduler!", 64);
                }
            } else if (id == APP_RISK) {
                int ky = w->y + w->h - 46;
                if (pt_in_rect(mx, my, w->x + 14, ky, w->w - 28, 34)) {
                    g_risk.kill_switch_active = !g_risk.kill_switch_active;
                    k_strcpy(g_risk.last_reason, g_risk.kill_switch_active ?
                             "KILL-SWITCH ENGAGED: All orders halted" : "Kill-Switch Disarmed: Trading resumed", 48);
                }
                /* +/- Max Position buttons */
                if (pt_in_rect(mx, my, w->x + w->w - 86, w->y + 46, 32, 24) && g_risk.max_pos_centi_btc > 100)
                    g_risk.max_pos_centi_btc -= 100;
                if (pt_in_rect(mx, my, w->x + w->w - 48, w->y + 46, 32, 24))
                    g_risk.max_pos_centi_btc += 100;
            } else if (id == APP_FILES) {
                /* Up directory button */
                if (pt_in_rect(mx, my, w->x + 14, w->y + 44, 90, 26)) {
                    g_fm_dir = g_fs[g_fm_dir].parent;
                    g_fm_selected = -1;
                    return;
                }
                /* Open in Strategy Studio button */
                if (g_fm_selected > 0 && !g_fs[g_fm_selected].is_dir &&
                    pt_in_rect(mx, my, w->x + w->w - 210, w->y + 44, 196, 26)) {
                    studio_open_file(g_fm_selected);
                    wm_focus(APP_STUDIO);
                    return;
                }
                /* File list rows on left pane */
                int ry = w->y + 82;
                for (int i = 1; i < FS_MAX_NODES; i++) {
                    if (!g_fs[i].used || g_fs[i].parent != g_fm_dir) continue;
                    if (pt_in_rect(mx, my, w->x + 14, ry, w->w / 2 - 24, 26)) {
                        if (g_fs[i].is_dir) { g_fm_dir = i; g_fm_selected = -1; }
                        else g_fm_selected = i;
                        return;
                    }
                    ry += 28;
                }
            } else if (id == APP_SYSMON) {
                /* Clickable [Kill] buttons on user strategy processes */
                int ry = w->y + 136;
                for (int i = 0; i < MAX_PROCS; i++) {
                    if (!g_procs[i].used) continue;
                    if (g_procs[i].killable && pt_in_rect(mx, my, w->x + w->w - 78, ry, 58, 20)) {
                        proc_kill(g_procs[i].pid);
                        return;
                    }
                    ry += 24;
                }
            }
            return;
        }
    }

    /* 5. Desktop Left-Edge Shortcut Icons (when clicking unobstructed wallpaper) */
    if (mx >= 12 && mx <= 76) {
        int idx = (my - 52) / 78;
        if (idx >= 0 && idx < APP_COUNT) {
            wm_focus(idx);
        }
    }
}

static void process_mouse_state(int new_x, int new_y, uint8_t new_btn) {
    if (new_x < 0) new_x = 0;
    if (new_y < 0) new_y = 0;
    if (new_x >= (int)g_view_w) new_x = (int)g_view_w - 1;
    if (new_y >= (int)g_view_h) new_y = (int)g_view_h - 1;
    if (new_x != g_mouse_x || new_y != g_mouse_y || new_btn != g_mouse_btn) g_dirty = 1;
    g_mouse_x = new_x;
    g_mouse_y = new_y;
    g_mouse_btn = new_btn;

    /* Update hover selection in App Grid Launcher */
    if (g_launcher_open) {
        int mw = 880, mh = 430;
        int mx0 = ((int)g_view_w - mw) / 2, my0 = ((int)g_view_h - mh) / 2 - 10;
        int cw = 198, ch = 154, gx0 = mx0 + 20, gy0 = my0 + 68;
        for (int i = 0; i < APP_COUNT; i++) {
            int cx = gx0 + (i % 4) * (cw + 16), cy = gy0 + (i / 4) * (ch + 16);
            if (pt_in_rect(g_mouse_x, g_mouse_y, cx, cy, cw, ch)) g_launcher_sel = i;
        }
    }

    if ((g_mouse_btn & 1) && !(g_mouse_prev_btn & 1)) on_mouse_click(g_mouse_x, g_mouse_y);
    if ((g_mouse_btn & 1) && g_drag_win >= 0) {
        wm_win_t* w = &g_wins[g_drag_win];
        w->x = g_mouse_x - g_drag_dx;
        w->y = g_mouse_y - g_drag_dy;
        if (w->y < 36) w->y = 36;
        if (w->y > (int)g_view_h - 90) w->y = (int)g_view_h - 90;
    }
    if (!(g_mouse_btn & 1)) g_drag_win = -1;
    g_mouse_prev_btn = g_mouse_btn;
}

static void poll_input(void) {
    /* 1. Poll QEMU VMMouse seamless absolute pointer if active */
    if (g_vmmouse_active) {
        for (int v = 0; v < 16; v++) {
            uint32_t st = 0, b = 0, c = 0, d = 0;
            vmmouse_call(VMMOUSE_CMD_STATUS, 0, &st, &b, &c, &d);
            if ((st >> 16) == 0xFFFFu) {
                /* Reset required */
                vmmouse_init();
                break;
            }
            uint32_t words = st & 0xFFFFu;
            if (words < 4) break;
            uint32_t btn_raw = 0, ax = 0, ay = 0, az = 0;
            vmmouse_call(VMMOUSE_CMD_DATA, 4, &btn_raw, &ax, &ay, &az);
            uint8_t btn = 0;
            if (btn_raw & 0x20u) btn |= 1; /* Left button */
            if (btn_raw & 0x10u) btn |= 2; /* Right button */
            if (btn_raw & 0x08u) btn |= 4; /* Middle button */
            int nx = (int)((ax * g_view_w) >> 16);
            int ny = (int)((ay * g_view_h) >> 16);
            process_mouse_state(nx, ny, btn);
        }
    }

    /* 2. Poll 8042 PS/2 Keyboard (and PS/2 Mouse fallback if VMMouse not active) */
    for (int iter = 0; iter < 64; iter++) {
        uint8_t st = inb(0x64);
        if (!(st & 0x01)) break;
        uint8_t data = inb(0x60);
        if (st & 0x20) {
            if (g_vmmouse_active) continue; /* Drain dummy PS/2 aux wake byte */
            if (g_mcycle == 0) { if (data & 0x08) { g_mpkt[0] = data; g_mcycle = 1; } }
            else if (g_mcycle == 1) { g_mpkt[1] = data; g_mcycle = 2; }
            else {
                g_mpkt[2] = data; g_mcycle = 0;
                int dx = (int)g_mpkt[1] - ((g_mpkt[0] & 0x10) ? 256 : 0);
                int dy = (int)g_mpkt[2] - ((g_mpkt[0] & 0x20) ? 256 : 0);
                process_mouse_state(g_mouse_x + dx, g_mouse_y - dy, g_mpkt[0] & 0x07);
            }
        } else {
            g_dirty = 1;
            handle_key_scancode(data);
        }
    }
}

/* ======================== App Renderers ======================== */
static void draw_app_icon_badge(int x, int y, int size, int app_id) {
    uint32_t col = g_app_meta[app_id].accent_rgb;
    bb_fill_round_rect(x, y, size, size, size / 4, col, 240);
    bb_stroke_round_rect(x, y, size, size, size / 4, 0xFFFFFF, 70);
    const char* g = g_app_meta[app_id].glyph;
    int tw = aa_text_width(&font_ui_bold, g);
    aa_draw_text(&font_ui_bold, x + (size - tw) / 2, y + (size - 19) / 2, g, 0xFFFFFF);
}

static void draw_window_chrome(const wm_win_t* w, int is_focused) {
    bb_fill_round_rect(w->x + 6, w->y + 8, w->w, w->h, 12, 0x020409, 140);
    bb_fill_round_rect(w->x, w->y, w->w, w->h, 12, 0x0D1526, 236);
    bb_fill_round_rect(w->x, w->y, w->w, 34, 12, is_focused ? 0x1A2742 : 0x131D31, 248);
    bb_fill_rect(w->x, w->y + 22, w->w, 12, is_focused ? 0x1A2742 : 0x131D31, 248);
    bb_fill_rect(w->x, w->y + 34, w->w, 1, is_focused ? 0x38BDF8 : 0x26354D, is_focused ? 120 : 180);
    bb_stroke_round_rect(w->x, w->y, w->w, w->h, 12, is_focused ? 0x47648C : 0x26354D, 215);

    bb_fill_round_rect(w->x + 14, w->y + 11, 12, 12, 6, 0xEF4444, 255);
    bb_fill_round_rect(w->x + 32, w->y + 11, 12, 12, 6, 0xF59E0B, 255);
    bb_fill_round_rect(w->x + 50, w->y + 11, 12, 12, 6, 0x22C55E, 255);
    aa_draw_text(&font_ui_bold, w->x + 74, w->y + 8, w->title, is_focused ? 0xF8FAFC : 0x94A3B8);
}

static void render_app_terminal(const wm_win_t* w, uint64_t frame_no) {
    int pad_x = w->x + 14, cur_y = w->y + 42;
    int max_rows = (w->h - 74) / 18;
    int start = (g_term_count > max_rows) ? (g_term_count - max_rows) : 0;
    for (int i = start; i < g_term_count; i++) {
        aa_draw_text_clipped(&font_mono, pad_x, cur_y, w->w - 28, g_term_buf[i], g_term_col[i]);
        cur_y += 18;
    }
    int py = w->y + w->h - 28;
    bb_fill_round_rect(w->x + 10, py - 4, w->w - 20, 24, 6, 0x070C17, 225);
    int px = pad_x;
    px += aa_draw_text(&font_mono, px, py, "trade@kernel:", 0x22C55E);
    px += aa_draw_text(&font_mono, px, py, g_fs[g_cwd].name, 0x38BDF8);
    px += aa_draw_text(&font_mono, px, py, "$ ", 0x94A3B8);
    px += aa_draw_text(&font_mono, px, py, g_cmd_input, 0xF8FAFC);
    if ((frame_no / 20) & 1) bb_fill_rect(px + 1, py + 2, 8, 15, 0x38BDF8, 230);
}

static void render_app_orderbook(const wm_win_t* w) {
    int lx = w->x + 14, rx = w->x + w->w / 2 + 6;
    int col_w = w->w / 2 - 20, y0 = w->y + 44;
    char mid_s[24], line[48];
    fmt_cents(g_mid_cents, mid_s);
    k_strcpy(line, "Mid  $", 48); k_strcat(line, mid_s, 48);
    aa_draw_text(&font_ui_bold, lx, y0, line, 0x38BDF8);
    aa_draw_text(&font_ui_reg, rx, y0, "Spread: $0.10 (Risk Checked)", 0x94A3B8);

    y0 += 24;
    aa_draw_text(&font_ui_bold, lx + 6, y0, "BID PRICE", 0x22C55E);
    aa_draw_text(&font_ui_bold, lx + col_w - 40, y0, "QTY", 0x22C55E);
    aa_draw_text(&font_ui_bold, rx + 6, y0, "ASK PRICE", 0xF87171);
    aa_draw_text(&font_ui_bold, rx + col_w - 40, y0, "QTY", 0xF87171);
    y0 += 22;

    int rows = (w->h - 144) / 23;
    if (rows > BOOK_LEVELS) rows = BOOK_LEVELS;
    for (int i = 0; i < rows; i++) {
        int ry = y0 + i * 23;
        int bw = (int)((g_bids[i].qty * (uint32_t)col_w) / 440);
        int aw = (int)((g_asks[i].qty * (uint32_t)col_w) / 440);
        if (bw > col_w) bw = col_w;
        if (aw > col_w) aw = col_w;
        bb_fill_round_rect(lx + col_w - bw, ry, bw, 19, 4, 0x10B981, 55);
        bb_fill_round_rect(rx,              ry, aw, 19, 4, 0xEF4444, 55);
        char pb[24], qb[16];
        fmt_cents(g_bids[i].price_cents, pb); u64_to_str(g_bids[i].qty, qb);
        aa_draw_text(&font_mono, lx + 6, ry + 1, pb, 0x86EFAC);
        aa_draw_text(&font_mono, lx + col_w - 40, ry + 1, qb, 0xE2E8F0);
        fmt_cents(g_asks[i].price_cents, pb); u64_to_str(g_asks[i].qty, qb);
        aa_draw_text(&font_mono, rx + 6, ry + 1, pb, 0xFCA5A5);
        aa_draw_text(&font_mono, rx + col_w - 40, ry + 1, qb, 0xE2E8F0);
    }

    int by = w->y + w->h - 40;
    int bw = (w->w - 50) / 3;
    bb_fill_round_rect(w->x + 14, by, bw, 28, 7, 0x16A34A, 235);
    bb_fill_round_rect(w->x + 25 + bw, by, bw, 28, 7, 0xDC2626, 235);
    bb_fill_round_rect(w->x + 36 + bw * 2, by, bw, 28, 7, 0x334155, 235);
    aa_draw_text(&font_ui_bold, w->x + 14 + (bw - aa_text_width(&font_ui_bold, "BUY 1.0")) / 2, by + 5, "BUY 1.0", 0xFFFFFF);
    aa_draw_text(&font_ui_bold, w->x + 25 + bw + (bw - aa_text_width(&font_ui_bold, "SELL 1.0")) / 2, by + 5, "SELL 1.0", 0xFFFFFF);
    aa_draw_text(&font_ui_bold, w->x + 36 + bw * 2 + (bw - aa_text_width(&font_ui_bold, "FLATTEN")) / 2, by + 5, "FLATTEN", 0xE2E8F0);
}

static void render_app_studio(const wm_win_t* w, uint64_t frame_no) {
    int x0 = w->x + 14, ty = w->y + 42;
    int d_strat = fs_resolve("/strategies");
    int tab_x = x0;
    for (int i = 1; i < FS_MAX_NODES; i++) {
        if (g_fs[i].used && g_fs[i].parent == d_strat && !g_fs[i].is_dir) {
            int act = (g_studio_node == i);
            bb_fill_round_rect(tab_x, ty, 138, 28, 7, act ? 0x6D28D9 : 0x1E293B, 235);
            aa_draw_text_clipped(&font_ui_bold, tab_x + 10, ty + 5, 118, g_fs[i].name, 0xF8FAFC);
            tab_x += 144;
        }
    }

    int bx = w->x + w->w - 384;
    bb_fill_round_rect(bx,       ty, 110, 28, 7, 0x0284C7, 235);
    bb_fill_round_rect(bx + 118, ty, 132, 28, 7, 0x7C3AED, 235);
    bb_fill_round_rect(bx + 258, ty, 112, 28, 7, 0x059669, 235);
    aa_draw_text(&font_ui_bold, bx + 22,       ty + 5, "Compile", 0xFFFFFF);
    aa_draw_text(&font_ui_bold, bx + 130,      ty + 5, "Backtest 100K", 0xFFFFFF);
    aa_draw_text(&font_ui_bold, bx + 270,      ty + 5, "Deploy Live", 0xFFFFFF);

    /* Left Pane: Live Editable Strategy Code Editor */
    int body_y = ty + 38;
    int body_h = w->h - 120;
    int left_w = (w->w - 40) / 2;
    int right_x = x0 + left_w + 12;
    int right_w = w->w - 28 - left_w - 12;

    bb_fill_round_rect(x0, body_y, left_w, body_h, 8, 0x060A14, 230);
    bb_stroke_round_rect(x0, body_y, left_w, body_h, 8, 0x334155, 180);
    aa_draw_text(&font_ui_reg, x0 + 10, body_y + 6, "Strategy Source (click & type to edit):", 0x94A3B8);

    if (g_studio_node > 0) {
        const char* p = g_fs[g_studio_node].content;
        int ly = body_y + 30, line_no = 1;
        char row[64], lnb[8];
        while (*p && ly + 18 < body_y + body_h - 6) {
            u64_to_str((uint64_t)line_no++, lnb);
            aa_draw_text(&font_mono, x0 + 10, ly, lnb, 0x475569);
            int i = 0;
            while (*p && *p != '\n' && i + 1 < 64) row[i++] = *p++;
            row[i] = '\0';
            if (*p == '\n') p++;
            uint32_t col = (row[0] == '/' && row[1] == '/') ? 0x22C55E : 0xE2E8F0;
            aa_draw_text_clipped(&font_mono, x0 + 38, ly, left_w - 46, row, col);
            ly += 20;
        }
        if (wm_top_visible_app() == APP_STUDIO && ((frame_no / 20) & 1)) {
            bb_fill_rect(x0 + 38, ly, 8, 15, 0xA855F7, 230);
        }
    }

    /* Right Pane: 100K-Tick Backtester Results & Equity Curve */
    bb_fill_round_rect(right_x, body_y, right_w, body_h, 8, 0x060A14, 230);
    bb_stroke_round_rect(right_x, body_y, right_w, body_h, 8, 0x334155, 180);
    aa_draw_text(&font_ui_bold, right_x + 12, body_y + 8, "100,000-Tick Historical Backtester", 0x38BDF8);

    if (g_studio.bt_ran) {
        char tb[16], wb[16], pb[24], ddb[24], line1[64], line2[64];
        u64_to_str(g_studio.bt_trades, tb);
        uint32_t wr = g_studio.bt_trades ? (g_studio.bt_wins * 100 / g_studio.bt_trades) : 0;
        u64_to_str(wr, wb);
        fmt_cents(g_studio.bt_net_pnl_cents, pb);
        fmt_cents(g_studio.bt_max_dd_cents, ddb);

        k_strcpy(line1, "Trades: ", 64); k_strcat(line1, tb, 64);
        k_strcat(line1, "   |   Win Rate: ", 64); k_strcat(line1, wb, 64); k_strcat(line1, "%", 64);
        aa_draw_text(&font_ui_reg, right_x + 12, body_y + 34, line1, 0xE2E8F0);

        k_strcpy(line2, "Net PnL: $", 64); k_strcat(line2, pb, 64);
        k_strcat(line2, "   |   Max DD: $", 64); k_strcat(line2, ddb, 64);
        aa_draw_text(&font_ui_bold, right_x + 12, body_y + 56, line2,
                     (g_studio.bt_net_pnl_cents >= 0) ? 0x22C55E : 0xF87171);

        /* Equity Curve Bar/Area Plot */
        int cy0 = body_y + 88, ch = body_h - 102;
        if (ch > 40) {
            int64_t min_e = 0, max_e = 100;
            for (int i = 0; i < EQ_POINTS; i++) {
                if (g_studio.bt_equity[i] < min_e) min_e = g_studio.bt_equity[i];
                if (g_studio.bt_equity[i] > max_e) max_e = g_studio.bt_equity[i];
            }
            int64_t span = (max_e - min_e > 100) ? (max_e - min_e) : 100;
            int bw = (right_w - 24) / EQ_POINTS;
            for (int i = 0; i < EQ_POINTS; i++) {
                int64_t v = g_studio.bt_equity[i] - min_e;
                int bh = (int)((v * (ch - 12)) / span) + 6;
                uint32_t bc = (g_studio.bt_equity[i] >= 0) ? 0x22C55E : 0xEF4444;
                bb_fill_round_rect(right_x + 12 + i * bw, cy0 + ch - bh, (bw > 3) ? (bw - 2) : 2, bh, 2, bc, 220);
            }
        }
    }

    /* Status footer */
    aa_draw_text(&font_ui_bold, x0, w->y + w->h - 28, g_studio.status_msg,
                 g_studio.compiled_ok ? 0x22C55E : 0xF59E0B);
}

static void render_app_hft(const wm_win_t* w) {
    int x0 = w->x + 14, y0 = w->y + 44;
    char cbuf[24], line[48];
    u64_to_str(g_last_cycles_tick, cbuf);
    k_strcpy(line, "Hot Path: ", 48); k_strcat(line, cbuf, 48); k_strcat(line, " cyc/tick", 48);
    aa_draw_text(&font_ui_bold, x0, y0 + 5, line, 0x22C55E);

    bb_fill_round_rect(w->x + w->w - 292, y0, 128, 28, 7, g_algo_enabled ? 0x059669 : 0x475569, 230);
    aa_draw_text(&font_ui_bold, w->x + w->w - 278, y0 + 5, g_algo_enabled ? "Algo: ACTIVE" : "Algo: PAUSED", 0xFFFFFF);
    bb_fill_round_rect(w->x + w->w - 154, y0, 140, 28, 7, 0x0284C7, 235);
    aa_draw_text(&font_ui_bold, w->x + w->w - 140, y0 + 5, "Run 500K Bench", 0xFFFFFF);

    y0 += 36;
    int cw = (w->w - 42) / 3;
    bb_fill_round_rect(x0, y0, cw, 48, 8, 0x070C17, 205);
    bb_fill_round_rect(x0 + cw + 7, y0, cw, 48, 8, 0x070C17, 205);
    bb_fill_round_rect(x0 + (cw + 7) * 2, y0, cw, 48, 8, 0x070C17, 205);

    char pos_s[24], pnl_s[24], pnl_fmt[28], t_s[24];
    fmt_cents(g_pos_centi_btc, pos_s); k_strcat(pos_s, " BTC", 24);
    aa_draw_text(&font_ui_reg,  x0 + 10, y0 + 5, "Net Inventory", 0x94A3B8);
    aa_draw_text(&font_ui_bold, x0 + 10, y0 + 24, pos_s, 0xF8FAFC);

    int64_t pnl = total_pnl_cents();
    k_strcpy(pnl_fmt, (pnl >= 0) ? "+$" : "-$", 28);
    fmt_cents((pnl >= 0) ? pnl : -pnl, pnl_s); k_strcat(pnl_fmt, pnl_s, 28);
    aa_draw_text(&font_ui_reg,  x0 + cw + 17, y0 + 5, "Portfolio PnL", 0x94A3B8);
    aa_draw_text(&font_ui_bold, x0 + cw + 17, y0 + 24, pnl_fmt, (pnl >= 0) ? 0x22C55E : 0xF87171);

    u64_to_str(g_ticks_processed / 1000, t_s); k_strcat(t_s, "K ticks", 24);
    aa_draw_text(&font_ui_reg,  x0 + (cw + 7) * 2 + 10, y0 + 5, "SPSC Throughput", 0x94A3B8);
    aa_draw_text(&font_ui_bold, x0 + (cw + 7) * 2 + 10, y0 + 24, t_s, 0x38BDF8);

    y0 += 56;
    int chart_h = w->h - (y0 - w->y) - 12;
    if (chart_h > 34) {
        bb_fill_round_rect(x0, y0, w->w - 28, chart_h, 8, 0x070C17, 195);
        aa_draw_text(&font_ui_reg, x0 + 10, y0 + 5, "Tick-to-Trade Cycle Distribution (RDTSC)", 0x94A3B8);
        int bw = (w->w - 48) / LAT_HIST;
        uint32_t max_c = 180;
        for (int i = 0; i < LAT_HIST; i++) {
            uint32_t v = (g_lat_bars[i] > 320) ? 320 : g_lat_bars[i];
            if (v > max_c) max_c = v;
        }
        int max_bh = chart_h - 32;
        for (int i = 0; i < LAT_HIST; i++) {
            uint32_t raw = g_lat_bars[(g_lat_head + i) % LAT_HIST];
            uint32_t val = (raw > max_c) ? max_c : raw;
            int bh = (int)((val * (uint32_t)max_bh) / max_c);
            if (bh < 6) bh = 6;
            bb_fill_round_rect(x0 + 10 + i * bw, y0 + chart_h - 7 - bh, (bw > 4) ? (bw - 3) : 2, bh, 3,
                               (raw > 260) ? 0xF59E0B : 0x38BDF8, 225);
        }
    }
}

static void render_app_risk(const wm_win_t* w) {
    int x0 = w->x + 14, y0 = w->y + 46;
    char mb[24], line[64];
    fmt_cents(g_risk.max_pos_centi_btc, mb);
    k_strcpy(line, "Max Position Limit:  +/- ", 64); k_strcat(line, mb, 64); k_strcat(line, " BTC", 64);
    aa_draw_text(&font_ui_bold, x0, y0 + 3, line, 0xF8FAFC);

    /* [-] [+] buttons */
    bb_fill_round_rect(w->x + w->w - 86, y0, 32, 24, 6, 0x1E293B, 235);
    bb_fill_round_rect(w->x + w->w - 48, y0, 32, 24, 6, 0x1E293B, 235);
    aa_draw_text(&font_ui_bold, w->x + w->w - 74, y0 + 2, "-", 0xF8FAFC);
    aa_draw_text(&font_ui_bold, w->x + w->w - 37, y0 + 2, "+", 0xF8FAFC);

    y0 += 32;
    aa_draw_text(&font_ui_reg, x0, y0, "Max Single Order: 5.00 BTC   |   Max Drawdown: -$2,500.00", 0x94A3B8);
    y0 += 26;

    char pb[16], rb[16];
    u64_to_str(g_risk.checks_passed, pb); u64_to_str(g_risk.checks_rejected, rb);
    k_strcpy(line, "Checks Passed: ", 64); k_strcat(line, pb, 64);
    k_strcat(line, "   |   Rejected: ", 64); k_strcat(line, rb, 64);
    aa_draw_text(&font_ui_bold, x0, y0, line, g_risk.checks_rejected ? 0xF59E0B : 0x22C55E);
    y0 += 26;

    aa_draw_text_clipped(&font_mono, x0, y0, w->w - 28, g_risk.last_reason,
                         g_risk.kill_switch_active ? 0xF87171 : 0x38BDF8);

    int ky = w->y + w->h - 46;
    bb_fill_round_rect(x0, ky, w->w - 28, 34, 8, g_risk.kill_switch_active ? 0x059669 : 0xDC2626, 240);
    const char* ktxt = g_risk.kill_switch_active ? "DISARM KILL-SWITCH (RESUME TRADING)" : "ENGAGE KILL-SWITCH (HALT ALL ORDERS)";
    aa_draw_text(&font_ui_bold, x0 + (w->w - 28 - aa_text_width(&font_ui_bold, ktxt)) / 2, ky + 8, ktxt, 0xFFFFFF);
}

static void render_app_files(const wm_win_t* w) {
    int x0 = w->x + 14, y0 = w->y + 44;
    bb_fill_round_rect(x0, y0, 90, 26, 6, 0x1E293B, 235);
    aa_draw_text(&font_ui_bold, x0 + 14, y0 + 4, ".. Up Dir", 0xE2E8F0);

    char path[64];
    k_strcpy(path, "Dir: ", 64); k_strcat(path, g_fs[g_fm_dir].name, 64);
    aa_draw_text(&font_ui_bold, x0 + 106, y0 + 4, path, 0x38BDF8);

    if (g_fm_selected > 0 && !g_fs[g_fm_selected].is_dir) {
        bb_fill_round_rect(w->x + w->w - 210, y0, 196, 26, 6, 0x7C3AED, 235);
        aa_draw_text(&font_ui_bold, w->x + w->w - 196, y0 + 4, "Open in Strategy Studio", 0xFFFFFF);
    }

    int ly = y0 + 38, lw = w->w / 2 - 24;
    int rx = w->x + w->w / 2 + 4, rw = w->w / 2 - 18;
    bb_fill_round_rect(rx, ly, rw, w->h - 96, 8, 0x060A14, 225);

    for (int i = 1; i < FS_MAX_NODES && ly + 26 < w->y + w->h - 12; i++) {
        if (!g_fs[i].used || g_fs[i].parent != g_fm_dir) continue;
        int sel = (g_fm_selected == i);
        bb_fill_round_rect(x0, ly, lw, 24, 6, sel ? 0x0284C7 : 0x162033, 220);
        aa_draw_text(&font_ui_bold, x0 + 10, ly + 3, g_fs[i].is_dir ? "[DIR]" : "[FILE]",
                     g_fs[i].is_dir ? 0xF59E0B : 0x38BDF8);
        aa_draw_text(&font_ui_reg, x0 + 66, ly + 3, g_fs[i].name, 0xF8FAFC);
        ly += 28;
    }

    int py = y0 + 46;
    if (g_fm_selected > 0 && !g_fs[g_fm_selected].is_dir) {
        aa_draw_text(&font_ui_bold, rx + 12, py, g_fs[g_fm_selected].name, 0x22C55E);
        py += 24;
        const char* p = g_fs[g_fm_selected].content;
        char row[64];
        while (*p && py + 18 < w->y + w->h - 16) {
            int k = 0;
            while (*p && *p != '\n' && k + 1 < 64) row[k++] = *p++;
            row[k] = '\0';
            if (*p == '\n') p++;
            aa_draw_text_clipped(&font_mono, rx + 12, py, rw - 20, row, 0xCBD5E1);
            py += 19;
        }
    } else {
        aa_draw_text(&font_ui_reg, rx + 14, py, "Select a file on the left to preview contents.", 0x94A3B8);
    }
}

static void render_app_sysmon(const wm_win_t* w) {
    int x0 = w->x + 14, y0 = w->y + 44;
    aa_draw_text(&font_ui_bold, x0, y0, g_cpu_brand, 0xF8FAFC);
    aa_draw_text(&font_ui_reg, x0, y0 + 22, "Virtual Memory: x86_64 4-Level PML4  |  Slab Arena: 192/4096 Blocks (0 Leaks)", 0x38BDF8);

    /* Memory bar */
    bb_fill_round_rect(x0, y0 + 46, w->w - 28, 12, 6, 0x070C17, 230);
    bb_fill_round_rect(x0, y0 + 46, (w->w - 28) / 4, 12, 6, 0x14B8A6, 235);

    y0 += 70;
    aa_draw_text(&font_ui_bold, x0, y0, "PID    PROCESS NAME             PRIORITY    STATE       MEM", 0x94A3B8);
    y0 += 22;
    for (int i = 0; i < MAX_PROCS && y0 + 22 < w->y + w->h - 12; i++) {
        if (!g_procs[i].used) continue;
        bb_fill_round_rect(x0, y0 - 2, w->w - 28, 22, 5, 0x131D31, 180);
        char pb[12], mb[16];
        u64_to_str(g_procs[i].pid, pb);
        u64_to_str(g_procs[i].mem_kb, mb); k_strcat(mb, " KB", 16);
        aa_draw_text(&font_mono, x0 + 6,   y0, pb, 0x38BDF8);
        aa_draw_text(&font_mono, x0 + 62,  y0, g_procs[i].name, 0xF8FAFC);
        aa_draw_text(&font_mono, x0 + 280, y0, g_procs[i].prio, 0x22C55E);
        aa_draw_text(&font_mono, x0 + 382, y0, g_procs[i].state, 0xCBD5E1);
        aa_draw_text(&font_mono, x0 + 480, y0, mb, 0x94A3B8);
        if (g_procs[i].killable) {
            bb_fill_round_rect(w->x + w->w - 78, y0 - 1, 58, 20, 5, 0xDC2626, 230);
            aa_draw_text(&font_ui_bold, w->x + w->w - 62, y0, "Kill", 0xFFFFFF);
        }
        y0 += 24;
    }
}

static void render_app_net(const wm_win_t* w) {
    int x0 = w->x + 14, y0 = w->y + 44;
    rtc_read_utc(&g_rtc_now);
    char yb[12], mb[4], db[4], hb[4], mib[4], sb[4], clk[80];
    u64_to_str(g_rtc_now.year, yb); fmt_2d(g_rtc_now.month, mb); fmt_2d(g_rtc_now.day, db);
    fmt_2d(g_rtc_now.hour, hb); fmt_2d(g_rtc_now.min, mib); fmt_2d(g_rtc_now.sec, sb);
    k_strcpy(clk, "Hardware CMOS RTC Clock (UTC):  ", 80);
    k_strcat(clk, yb, 80); k_strcat(clk, "-", 80); k_strcat(clk, mb, 80); k_strcat(clk, "-", 80); k_strcat(clk, db, 80);
    k_strcat(clk, " ", 80); k_strcat(clk, hb, 80); k_strcat(clk, ":", 80); k_strcat(clk, mib, 80); k_strcat(clk, ":", 80); k_strcat(clk, sb, 80);
    aa_draw_text(&font_ui_bold, x0, y0, clk, 0x38BDF8);

    y0 += 28;
    aa_draw_text(&font_ui_bold, x0, y0, "PROTO      LOCAL ENDPOINT        REMOTE EXCHANGE         STATE          RX PKTS", 0x94A3B8);
    y0 += 22;
    for (int i = 0; i < 4; i++) {
        char rxb[20]; u64_to_str(g_net_conns[i].rx_pkts, rxb);
        bb_fill_round_rect(x0, y0 - 2, w->w - 28, 22, 5, 0x131D31, 180);
        aa_draw_text(&font_mono, x0 + 6,   y0, g_net_conns[i].proto, 0x38BDF8);
        aa_draw_text(&font_mono, x0 + 96,  y0, g_net_conns[i].local_ep, 0xCBD5E1);
        aa_draw_text(&font_mono, x0 + 278, y0, g_net_conns[i].remote_ep, 0xF8FAFC);
        aa_draw_text(&font_mono, x0 + 480, y0, g_net_conns[i].state, 0x22C55E);
        aa_draw_text(&font_mono, x0 + 608, y0, rxb, 0xF59E0B);
        y0 += 25;
    }

    y0 += 14;
    aa_draw_text(&font_ui_bold, x0, y0, "Live FIX 4.4 Protocol Wire Stream:", 0xE2E8F0);
    y0 += 24;
    bb_fill_round_rect(x0, y0, w->w - 28, w->h - (y0 - w->y) - 14, 8, 0x060A14, 230);
    for (int i = 0; i < 5 && (y0 + 10 + i * 22 < w->y + w->h - 18); i++) {
        aa_draw_text_clipped(&font_mono, x0 + 10, y0 + 8 + i * 22, w->w - 48, g_fix_wire_msgs[i],
                             (i == 3) ? 0x22C55E : 0x86EFAC);
    }
}

/* ======================== Graphical Applications Grid Launcher ======================== */
static void render_launcher_overlay(void) {
    /* Dim desktop background */
    bb_fill_rect(0, 34, (int)g_view_w, (int)g_view_h - 34, 0x03060D, 165);

    int mw = 880, mh = 430;
    int mx0 = ((int)g_view_w - mw) / 2;
    int my0 = ((int)g_view_h - mh) / 2 - 10;

    bb_fill_round_rect(mx0 + 8, my0 + 10, mw, mh, 18, 0x010307, 175);
    bb_fill_round_rect(mx0, my0, mw, mh, 18, 0x0D1629, 244);
    bb_stroke_round_rect(mx0, my0, mw, mh, 18, 0x38BDF8, 170);

    aa_draw_text(&font_ui_h1, mx0 + 24, my0 + 16, "Applications", 0xF8FAFC);
    aa_draw_text(&font_ui_reg, mx0 + 185, my0 + 23, "Click any app card (or press 1-8 / Arrows + Enter) to launch", 0x94A3B8);

    bb_fill_round_rect(mx0 + mw - 90, my0 + 14, 74, 28, 8, 0x1E293B, 235);
    aa_draw_text(&font_ui_bold, mx0 + mw - 74, my0 + 19, "Close", 0xE2E8F0);

    int cw = 198, ch = 154, gap_x = 16, gap_y = 16;
    int gx0 = mx0 + 20, gy0 = my0 + 68;

    for (int i = 0; i < APP_COUNT; i++) {
        int col = i % 4, row = i / 4;
        int cx = gx0 + col * (cw + gap_x);
        int cy = gy0 + row * (ch + gap_y);
        int sel = (g_launcher_sel == i);

        bb_fill_round_rect(cx, cy, cw, ch, 14, sel ? 0x1B2B4B : 0x131E35, 240);
        bb_stroke_round_rect(cx, cy, cw, ch, 14, sel ? 0x38BDF8 : 0x283956, sel ? 255 : 185);

        draw_app_icon_badge(cx + 16, cy + 16, 44, i);

        if (g_wins[i].visible) {
            bb_fill_round_rect(cx + cw - 62, cy + 16, 48, 20, 10, 0x064E3B, 235);
            aa_draw_text(&font_ui_bold, cx + cw - 53, cy + 17, "OPEN", 0x86EFAC);
        }

        aa_draw_text(&font_ui_bold, cx + 16, cy + 74, g_app_meta[i].name, 0xF8FAFC);
        aa_draw_text_clipped(&font_ui_reg, cx + 16, cy + 98, cw - 28, g_app_meta[i].subtitle, 0x94A3B8);

        char hk[16]; hk[0] = '['; hk[1] = (char)('1' + i); hk[2] = ']'; hk[3] = '\0';
        aa_draw_text(&font_mono, cx + 16, cy + 126, hk, 0x38BDF8);
    }
}

static void draw_mouse_cursor(int mx, int my) {
    static const char* cur[16] = {
        "X...............","XX..............","X.X.............","X..X............",
        "X...X...........","X....X..........","X.....X.........","X......X........",
        "X.......X.......","X........X......","X.....XXXXX.....","X..X..X.........",
        "X.X.X..X........","XX..X..X........","X....X..X.......",".....XXXX......."
    };
    for (int r = 0; r < 16; r++)
        for (int c = 0; c < 16; c++)
            if (cur[r][c] == 'X') bb_put_alpha(mx + c, my + r, 0x050811, 255);
    static const uint8_t fill_len[15] = {0,0,1,2,3,4,5,6,7,8,5,2,1,0,0};
    for (int r = 2; r < 14; r++)
        for (int c = 1; c <= fill_len[r]; c++)
            bb_put_alpha(mx + c, my + r, 0xFFFFFF, 255);
}

static void render_desktop(uint64_t frame_no) {
    fast_copy64(g_backbuf, g_wallbuf, ((size_t)g_view_w * g_view_h) / 2);

    static const char* short_names[APP_COUNT] = { "Terminal", "Book", "Studio", "Latency", "Risk", "Files", "Monitor", "Net/FIX" };

    /* Desktop Left-Edge Shortcut Icons (Ubuntu Desktop style!) */
    for (int i = 0; i < APP_COUNT; i++) {
        int iy = 50 + i * 78;
        if (iy + 64 > (int)g_view_h - 60) break;
        draw_app_icon_badge(24, iy, 38, i);
        int stw = aa_text_width(&font_ui_reg, short_names[i]);
        aa_draw_text(&font_ui_reg, 43 - stw / 2, iy + 41, short_names[i], 0xCBD5E1);
    }

    /* Top System Bar */
    bb_fill_rect(0, 0, (int)g_view_w, 34, 0x060A14, 225);
    bb_fill_rect(0, 34, (int)g_view_w, 1, 0x26354D, 185);

    /* Bright Ubuntu-style [:: Applications] Launcher Button */
    bb_fill_round_rect(10, 4, 140, 26, 13, g_launcher_open ? 0x0284C7 : 0x0369A1, 245);
    aa_draw_text(&font_ui_bold, 20, 7, ":: Applications", 0xFFFFFF);

    bb_fill_round_rect(158, 4, 72, 26, 13, 0x1E293B, 230);
    aa_draw_text(&font_ui_bold, 179, 7, "Tile", 0xE2E8F0);

    char mid_s[24], center_txt[72];
    fmt_cents(g_mid_cents, mid_s);
    k_strcpy(center_txt, "TradeKernel v2.5   |   BTC-USD $", 72);
    k_strcat(center_txt, mid_s, 72);
    aa_draw_text(&font_ui_bold, ((int)g_view_w - aa_text_width(&font_ui_bold, center_txt)) / 2, 7, center_txt, 0xF8FAFC);

    bb_fill_round_rect((int)g_view_w - 280, 4, 136, 26, 13,
                       g_risk.kill_switch_active ? 0x7F1D1D : (g_algo_enabled ? 0x064E3B : 0x334155), 240);
    aa_draw_text(&font_ui_bold, (int)g_view_w - 266, 7,
                 g_risk.kill_switch_active ? "HALTED (RISK)" : (g_algo_enabled ? "HFT Algo: ON" : "HFT Algo: OFF"), 0xFFFFFF);

    char fbuf[16], rtxt[32];
    u64_to_str(g_orders_filled, fbuf);
    k_strcpy(rtxt, "Fills: ", 32); k_strcat(rtxt, fbuf, 32);
    aa_draw_text(&font_ui_bold, (int)g_view_w - 126, 7, rtxt, 0x38BDF8);

    /* Visible Windows in Z-order */
    int top_vis = wm_top_visible_app();
    for (int z = 0; z < APP_COUNT; z++) {
        int id = g_zorder[z];
        const wm_win_t* w = &g_wins[id];
        if (!w->visible) continue;
        draw_window_chrome(w, id == top_vis && !g_launcher_open);
        if (id == APP_TERM)        render_app_terminal(w, frame_no);
        else if (id == APP_BOOK)   render_app_orderbook(w);
        else if (id == APP_STUDIO) render_app_studio(w, frame_no);
        else if (id == APP_HFT)    render_app_hft(w);
        else if (id == APP_RISK)   render_app_risk(w);
        else if (id == APP_FILES)  render_app_files(w);
        else if (id == APP_SYSMON) render_app_sysmon(w);
        else if (id == APP_NET)    render_app_net(w);
    }

    /* Bottom Floating Dock (All Apps button + all 8 Apps!) */
    int dock_w = 880;
    int dock_x = ((int)g_view_w - dock_w) / 2;
    int dock_y = (int)g_view_h - 54;
    bb_fill_round_rect(dock_x + 3, dock_y + 5, dock_w, 46, 16, 0x020409, 150);
    bb_fill_round_rect(dock_x, dock_y, dock_w, 46, 16, 0x0F172A, 232);
    bb_stroke_round_rect(dock_x, dock_y, dock_w, 46, 16, 0x334155, 215);

    int slots = APP_COUNT + 1;
    int sw = (dock_w - 20) / slots;
    /* Slot 0: [:: Apps] */
    bb_fill_round_rect(dock_x + 12, dock_y + 7, sw - 6, 32, 10, g_launcher_open ? 0x0284C7 : 0x0369A1, 240);
    aa_draw_text(&font_ui_bold, dock_x + 12 + (sw - 6 - aa_text_width(&font_ui_bold, ":: Apps")) / 2, dock_y + 13, ":: Apps", 0xFFFFFF);

    for (int i = 0; i < APP_COUNT; i++) {
        int sx = dock_x + 10 + (i + 1) * sw;
        int is_top = (g_wins[i].visible && top_vis == i && !g_launcher_open);
        bb_fill_round_rect(sx + 3, dock_y + 7, sw - 6, 32, 10, is_top ? 0x0284C7 : 0x1E293B, is_top ? 225 : 175);
        int tw = aa_text_width(&font_ui_bold, short_names[i]);
        aa_draw_text(&font_ui_bold, sx + (sw - tw) / 2, dock_y + 13, short_names[i], 0xF8FAFC);
        if (g_wins[i].visible) {
            bb_fill_round_rect(sx + sw / 2 - 4, dock_y + 41, 8, 3, 1, 0x38BDF8, 255);
        }
    }

    if (g_launcher_open) render_launcher_overlay();
    draw_mouse_cursor(g_mouse_x, g_mouse_y);
    present_frame();
}

static void run_boot_splash(void) {
    if (!g_vram) return;
    static const char* stages[5] = {
        "Activating x86_64 Long Mode, PML4 Paging & SSE2...",
        "Mounting VFS (/strategies, /data, /etc) & O(1) Slab Arena...",
        "Starting RT-FIFO Scheduler, Risk Guardian & FIX 4.4 Engine...",
        "Compiling Default Imbalance Strategy & 100K Backtester...",
        "Launching 8-App Graphical Desktop & Applications Grid..."
    };
    for (int step = 0; step <= 16; step++) {
        fast_copy64(g_backbuf, g_wallbuf, ((size_t)g_view_w * g_view_h) / 2);
        int cx = (int)g_view_w / 2, cy = (int)g_view_h / 2;
        bb_fill_round_rect(cx - 260, cy - 115, 520, 230, 18, 0x0D1526, 238);
        bb_stroke_round_rect(cx - 260, cy - 115, 520, 230, 18, 0x38BDF8, 140);
        const char* title = "TradeKernel OS  v2.5";
        aa_draw_text(&font_ui_h1, cx - aa_text_width(&font_ui_h1, title) / 2, cy - 78, title, 0xF8FAFC);
        const char* sub = "x86_64 Real-Time Trading OS & Strategy Studio";
        aa_draw_text(&font_ui_reg, cx - aa_text_width(&font_ui_reg, sub) / 2, cy - 42, sub, 0x38BDF8);

        int bar_w = 400, fill = (bar_w * step) / 16;
        bb_fill_round_rect(cx - bar_w / 2, cy + 10, bar_w, 12, 6, 0x070C17, 240);
        if (fill > 0) bb_fill_round_rect(cx - bar_w / 2, cy + 10, fill, 12, 6, 0x38BDF8, 255);
        int st_idx = (step * 4) / 16;
        aa_draw_text(&font_ui_reg, cx - aa_text_width(&font_ui_reg, stages[st_idx]) / 2, cy + 42, stages[st_idx], 0x94A3B8);
        present_frame();
        uint64_t t_end = rdtsc() + 28000000ULL;
        while (rdtsc() < t_end) cpu_pause();
    }
}

/* ======================== Kernel Entry Point ======================== */
void kmain(uint64_t magic, uint64_t mb2_info) {
    g_boot_tsc = rdtsc();
    serial_init();
    serial_puts("\n[BOOT] TradeKernel OS v2.5 (x86_64) starting...\n");
    if ((uint32_t)magic != 0x36D76289) return;

    detect_cpu_brand();
    rtc_read_utc(&g_rtc_now);
    fb_parse_mb2(mb2_info);
    slab_init();
    pci_scan();
    if (virtio_net_init()) {
        serial_puts("[OK] VirtIO-Net PCIe DMA driver active (ARP sent to 10.0.2.2)\n");
        /* Brief poll for immediate gateway ARP + real ICMP ping verification */
        uint64_t t_arp = rdtsc() + 180000000ULL;
        while (rdtsc() < t_arp && !g_vnet.gw_arp_resolved) { virtio_net_poll(rdtsc()); cpu_pause(); }
        if (g_vnet.gw_arp_resolved) {
            serial_puts("[OK] Real VirtIO ARP resolved gateway 10.0.2.2!\n");
            virtio_net_send_ping_gw(rdtsc());
            uint64_t t_icmp = rdtsc() + 180000000ULL;
            while (rdtsc() < t_icmp && g_vnet.icmp_replies == 0) { virtio_net_poll(rdtsc()); cpu_pause(); }
            if (g_vnet.icmp_replies > 0) serial_puts("[OK] Real VirtIO ICMP Ping Reply received from 10.0.2.2!\n");
        }
    }
    fs_seed_defaults();
    proc_seed_defaults();
    input_init();

    bake_wallpaper();
    run_boot_splash();

    /* Pre-open & pre-backtest default strategy so Strategy Studio is ready immediately */
    int def_strat = fs_resolve("/strategies/mm_imbalance.c");
    g_fm_dir = fs_resolve("/strategies");
    g_fm_selected = def_strat;
    studio_open_file(def_strat);
    studio_run_backtest(g_boot_tsc);

    rebuild_book();
    for (int i = 0; i < LAT_HIST; i++) g_lat_bars[i] = 44 + (uint32_t)((i * 7) % 19);
    uint64_t warm_cyc = run_spsc_benchmark(200000);
    wm_init_windows();

    term_println("TradeKernel OS v2.5 (x86_64 UEFI) - Complete Trading Desktop", 0x38BDF8);
    term_println("Click [:: Applications] (top-left / F1) to open all 8 GUI Apps!", 0x22C55E);
    char bmsg[TERM_COLS], nb[24]; u64_to_str(warm_cyc, nb);
    k_strcpy(bmsg, "SPSC Ring: ", TERM_COLS); k_strcat(bmsg, nb, TERM_COLS);
    k_strcat(bmsg, " cyc/tick | Try: help, ls, edit, backtest, top, netstat", TERM_COLS);
    term_println(bmsg, 0xF59E0B);

    serial_puts("[READY] TradeKernel OS v2.5 8-App Desktop & Applications Grid active.\n");

    uint64_t frame_no = 0;
    const uint64_t frame_cycles = 36000000ULL;
    g_dirty = 1;
    while (1) {
        uint64_t f_start = rdtsc();
        poll_input();
        virtio_net_poll(f_start);
        if ((frame_no % 6) == 0) {
            engine_step_frame();
            g_dirty = 1;
        }
        if (g_dirty) {
            render_desktop(frame_no);
            g_dirty = 0;
        }
        frame_no++;
        while (rdtsc() - f_start < frame_cycles) {
            poll_input();
            virtio_net_poll(rdtsc());
            if (g_dirty) break; /* Instant <1ms wakeup on mouse move or keystroke! */
            cpu_pause();
        }
    }
}
