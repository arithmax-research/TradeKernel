#pragma once

#include <array>
#include <cstdint>
#include <cmath>

namespace tradeos {

enum class Side : uint8_t { Bid = 0, Ask = 1 };

struct alignas(64) MarketTick {
    uint64_t seq;
    uint64_t tsc_ingest;
    int64_t  price_ticks; // Fixed-point price (e.g. $0.01 per tick)
    uint32_t qty;
    Side     side;
    uint8_t  symbol_id;
    uint16_t flags;
};

struct alignas(64) OrderSignal {
    uint64_t seq;
    uint64_t tsc_emit;
    int64_t  limit_price;
    uint32_t qty;
    Side     side;
    uint8_t  symbol_id;
};

struct BookLevel {
    int64_t  price = 0;
    uint32_t qty   = 0;
};

// Zero-allocation fixed-depth L2 Order Book (16 levels per side).
// Designed to fit entirely inside L1 CPU cache (512 bytes).
class FastOrderBook {
public:
    static constexpr std::size_t kDepth = 16;

    FastOrderBook(int64_t initial_mid = 6842500) noexcept {
        for (std::size_t i = 0; i < kDepth; ++i) {
            bids_[i] = {initial_mid - static_cast<int64_t>(i + 1) * 5, 100 + static_cast<uint32_t>(i * 15)};
            asks_[i] = {initial_mid + static_cast<int64_t>(i + 1) * 5, 100 + static_cast<uint32_t>(i * 15)};
        }
    }

    inline void on_tick(const MarketTick& tick) noexcept {
        if (tick.side == Side::Bid) {
            update_side(bids_, tick.price_ticks, tick.qty, true);
        } else {
            update_side(asks_, tick.price_ticks, tick.qty, false);
        }
    }

    [[nodiscard]] inline int64_t best_bid() const noexcept { return bids_[0].price; }
    [[nodiscard]] inline int64_t best_ask() const noexcept { return asks_[0].price; }
    [[nodiscard]] inline int64_t spread()   const noexcept { return asks_[0].price - bids_[0].price; }
    [[nodiscard]] inline int64_t mid()      const noexcept { return (bids_[0].price + asks_[0].price) >> 1; }

    [[nodiscard]] inline double imbalance() const noexcept {
        uint64_t bid_vol = 0, ask_vol = 0;
        for (std::size_t i = 0; i < 5; ++i) {
            bid_vol += bids_[i].qty;
            ask_vol += asks_[i].qty;
        }
        const uint64_t total = bid_vol + ask_vol;
        return total ? (static_cast<double>(bid_vol) - static_cast<double>(ask_vol)) / static_cast<double>(total) : 0.0;
    }

    const std::array<BookLevel, kDepth>& bids() const noexcept { return bids_; }
    const std::array<BookLevel, kDepth>& asks() const noexcept { return asks_; }

private:
    static inline void update_side(std::array<BookLevel, kDepth>& levels,
                                   int64_t price, uint32_t qty, bool is_bid) noexcept {
        for (std::size_t i = 0; i < kDepth; ++i) {
            if (levels[i].price == price) {
                levels[i].qty = qty;
                return;
            }
            const bool better = is_bid ? (price > levels[i].price) : (price < levels[i].price);
            if (better) {
                for (std::size_t j = kDepth - 1; j > i; --j) {
                    levels[j] = levels[j - 1];
                }
                levels[i] = {price, qty};
                return;
            }
        }
    }

    alignas(64) std::array<BookLevel, kDepth> bids_{};
    alignas(64) std::array<BookLevel, kDepth> asks_{};
};

} // namespace tradeos
