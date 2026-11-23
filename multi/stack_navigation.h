#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

inline int stackStep(int current, int last, int direction)
{
    return std::clamp(std::clamp(current, 0, last) + std::clamp(direction, -1, 1), 0, last);
}

inline int stackZoneAt(float position, int count)
{
    return std::max(0, std::min(count - 1, static_cast<int>(std::clamp(position, 0.0f, 1.0f) * count)));
}

inline int stackZoneCenter(int index, int count)
{
    return count ? (32 + 64 * index + count / 2) / count : 32;
}

class StackPlayhead {
public:
    void reset(int position)
    {
        from_ = target_ = position;
        started_ = 0;
        dragUntil_ = 0;
    }

    bool dragging(int64_t now) const { return now < dragUntil_; }

    int update(int position, int64_t now, int touch = -1)
    {
        if (touch >= 0) {
            reset(touch);
            dragUntil_ = now + 150;
            return touch;
        }
        if (dragging(now))
            return target_;
        if (position != target_) {
            from_ = sample(now);
            target_ = position;
            started_ = now;
        }
        return sample(now);
    }

private:
    int sample(int64_t now) const
    {
        const auto t = std::clamp((now - started_) / 165.0, 0.0, 1.0);
        return static_cast<int>(std::lround(from_ + (target_ - from_) * t * t * (3.0 - 2.0 * t)));
    }

    int from_ = 32, target_ = 32;
    int64_t started_ = 0, dragUntil_ = 0;
};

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
