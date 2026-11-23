#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

inline int stackStep(int current, int last, int direction)
{
    return std::clamp(std::clamp(current, 0, last) + std::clamp(direction, -1, 1), 0, last);
}

// The host sends an accelerated absolute angle. Retain its direction and consume
// at most one step per repeat interval. There is no queue of skipped detents.
class StackDial {
public:
    static constexpr int Center = 16;

    void move(int level)
    {
        const int before = angle_.exchange(level, std::memory_order_relaxed);
        if (level != before)
            direction_.store(level > before ? 1 : -1, std::memory_order_release);
    }

    int take(int64_t now, int repeatMs = 95)
    {
        const int direction = direction_.exchange(0, std::memory_order_acq_rel);
        if (now < next_)
            return 0;
        if (direction)
            next_ = now + repeatMs;
        return direction;
    }

    void clear() { recenter(); direction_.store(0, std::memory_order_relaxed); next_ = 0; }

    void recenter() { angle_.store(Center, std::memory_order_relaxed); }

private:
    std::atomic<int> angle_{Center};
    std::atomic<int> direction_{0};
    int64_t next_ = 0;
};
