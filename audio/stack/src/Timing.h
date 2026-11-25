#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace schema_audio {
class Timing {
public:
    using Clock = std::chrono::steady_clock;
    struct Snapshot { uint32_t count, totalUs, maxUs, late; };

    void observe(uint32_t microseconds, uint32_t budget = 0)
    {
        count_.fetch_add(1, std::memory_order_relaxed);
        total_.fetch_add(microseconds, std::memory_order_relaxed);
        if (budget && microseconds > budget) late_.fetch_add(1, std::memory_order_relaxed);
        auto maximum = max_.load(std::memory_order_relaxed);
        while (microseconds > maximum &&
               !max_.compare_exchange_weak(maximum, microseconds, std::memory_order_relaxed)) {}
    }

    Snapshot take()
    {
        return {count_.exchange(0, std::memory_order_relaxed), total_.exchange(0, std::memory_order_relaxed),
                max_.exchange(0, std::memory_order_relaxed), late_.exchange(0, std::memory_order_relaxed)};
    }

    static uint32_t elapsed(Clock::time_point start)
    {
        return static_cast<uint32_t>(std::max<int64_t>(0,
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count()));
    }

private:
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    std::atomic<uint32_t> count_{0}, total_{0}, max_{0}, late_{0};
};
}
