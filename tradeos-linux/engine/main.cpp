#include "spsc_ring.hpp"
#include "order_book.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <thread>
#include <vector>

#if defined(__x86_64__) || defined(__i386__)
#include <x86intrin.h>
static inline uint64_t rdtsc_now() noexcept {
    unsigned aux;
    return __rdtscp(&aux);
}
#else
static inline uint64_t rdtsc_now() noexcept {
    return static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
}
#endif

static double calibrate_tsc_ghz() {
    auto t0 = std::chrono::steady_clock::now();
    uint64_t c0 = rdtsc_now();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    uint64_t c1 = rdtsc_now();
    auto t1 = std::chrono::steady_clock::now();
    double ns = static_cast<double>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    return static_cast<double>(c1 - c0) / ns; // cycles per nanosecond == GHz
}

static bool pin_thread_to_core(int core_id) {
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);
    return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) == 0;
}

static inline uint64_t xorshift64(uint64_t& state) noexcept {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

int main(int argc, char** argv) {
    bool json_mode = false;
    uint64_t total_ticks = 2'000'000;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--json") == 0) {
            json_mode = true;
        } else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) {
            total_ticks = std::strtoull(argv[++i], nullptr, 10);
        }
    }

    // Attempt to lock memory into RAM to prevent page-fault jitter
    mlockall(MCL_CURRENT | MCL_FUTURE);

    const double tsc_ghz = calibrate_tsc_ghz();
    const unsigned hw_cores = std::max(1u, std::thread::hardware_concurrency());
    const int producer_core = (hw_cores >= 2) ? 0 : 0;
    const int consumer_core = (hw_cores >= 2) ? 1 : 0;

    static tradeos::SpscRingBuffer<tradeos::MarketTick, 65536> ring;
    std::vector<uint64_t> latencies_cycles;
    latencies_cycles.reserve(total_ticks);

    std::atomic<bool> ready{false};
    std::atomic<bool> done{false};
    uint64_t signals_fired = 0;
    tradeos::FastOrderBook book(6842500); // e.g., BTC-USD $68,425.00

    std::thread consumer([&]() {
        pin_thread_to_core(consumer_core);
        ready.store(true, std::memory_order_release);

        tradeos::MarketTick tick{};
        uint64_t processed = 0;

        while (processed < total_ticks) {
            if (ring.try_pop(tick)) {
                book.on_tick(tick);
                // Ultra-fast imbalance strategy check
                const double imb = book.imbalance();
                if (imb > 0.35 || imb < -0.35) {
                    ++signals_fired;
                }
                const uint64_t now = rdtsc_now();
                latencies_cycles.push_back(now - tick.tsc_ingest);
                ++processed;
            } else {
                #if defined(__x86_64__) || defined(__i386__)
                _mm_pause();
                #endif
            }
        }
        done.store(true, std::memory_order_release);
    });

    pin_thread_to_core(producer_core);
    while (!ready.load(std::memory_order_acquire)) {
        #if defined(__x86_64__) || defined(__i386__)
        _mm_pause();
        #endif
    }

    uint64_t rng = 0x9E3779B97F4A7C15ULL;
    int64_t mid = 6842500;

    const auto wall_start = std::chrono::steady_clock::now();
    for (uint64_t seq = 1; seq <= total_ticks; ++seq) {
        const uint64_t r = xorshift64(rng);
        const int64_t delta = static_cast<int64_t>(r % 11) - 5;
        mid += (r & 0xFF) == 0 ? delta : 0;

        tradeos::MarketTick tick{};
        tick.seq = seq;
        tick.side = (r & 1) ? tradeos::Side::Bid : tradeos::Side::Ask;
        tick.price_ticks = mid + (tick.side == tradeos::Side::Bid ? -5 - static_cast<int64_t>((r >> 2) % 40)
                                                                  :  5 + static_cast<int64_t>((r >> 2) % 40));
        tick.qty = 10 + static_cast<uint32_t>((r >> 10) % 500);
        tick.symbol_id = 0;
        tick.tsc_ingest = rdtsc_now();

        while (!ring.try_push(tick)) {
            #if defined(__x86_64__) || defined(__i386__)
            _mm_pause();
            #endif
        }
    }

    consumer.join();
    const auto wall_end = std::chrono::steady_clock::now();
    const double elapsed_sec = std::chrono::duration<double>(wall_end - wall_start).count();
    const double throughput = static_cast<double>(total_ticks) / elapsed_sec;

    std::sort(latencies_cycles.begin(), latencies_cycles.end());
    auto pct_ns = [&](double p) -> double {
        std::size_t idx = static_cast<std::size_t>(p * static_cast<double>(latencies_cycles.size() - 1));
        return static_cast<double>(latencies_cycles[idx]) / tsc_ghz;
    };

    const double p50   = pct_ns(0.50);
    const double p90   = pct_ns(0.90);
    const double p99   = pct_ns(0.99);
    const double p999  = pct_ns(0.999);
    const double p9999 = pct_ns(0.9999);
    const double max_ns = pct_ns(1.0);

    if (json_mode) {
        std::printf(
            "{\"ticks\":%llu,\"elapsed_sec\":%.4f,\"throughput_mps\":%.2f,"
            "\"tsc_ghz\":%.3f,\"cores\":%u,\"signals\":%llu,"
            "\"p50_ns\":%.1f,\"p90_ns\":%.1f,\"p99_ns\":%.1f,\"p999_ns\":%.1f,"
            "\"p9999_ns\":%.1f,\"max_ns\":%.1f,"
            "\"best_bid\":%.2f,\"best_ask\":%.2f,\"imbalance\":%.4f}\n",
            static_cast<unsigned long long>(total_ticks), elapsed_sec, throughput / 1e6,
            tsc_ghz, hw_cores, static_cast<unsigned long long>(signals_fired),
            p50, p90, p99, p999, p9999, max_ns,
            book.best_bid() / 100.0, book.best_ask() / 100.0, book.imbalance());
    } else {
        std::printf("============================================================\n");
        std::printf("  TradeOS Linux — C++20 Lock-Free Engine Benchmark\n");
        std::printf("============================================================\n");
        std::printf("  CPU Cores Detected  : %u (Producer->Core %d, Strategy->Core %d)\n",
                    hw_cores, producer_core, consumer_core);
        std::printf("  TSC Frequency       : %.3f GHz\n", tsc_ghz);
        std::printf("  Ticks Processed     : %llu in %.4f s\n",
                    static_cast<unsigned long long>(total_ticks), elapsed_sec);
        std::printf("  Throughput          : %.2f M ticks/sec\n", throughput / 1e6);
        std::printf("  Strategy Signals    : %llu\n", static_cast<unsigned long long>(signals_fired));
        std::printf("------------------------------------------------------------\n");
        std::printf("  Tick-to-Trade Latency (Core-to-Core SPSC + L2 Book + Signal):\n");
        std::printf("    p50    : %7.1f ns\n", p50);
        std::printf("    p90    : %7.1f ns\n", p90);
        std::printf("    p99    : %7.1f ns\n", p99);
        std::printf("    p99.9  : %7.1f ns\n", p999);
        std::printf("    p99.99 : %7.1f ns\n", p9999);
        std::printf("    max    : %7.1f ns\n", max_ns);
        std::printf("============================================================\n");
    }

    return 0;
}
