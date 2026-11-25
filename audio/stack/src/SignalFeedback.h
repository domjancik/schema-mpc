#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace schema_audio {

constexpr int ScopeColumns = 40;
constexpr int ScopeLevels = 17;
constexpr int ScopeFrames = 1 + ScopeLevels * (ScopeLevels + 1) / 2;

inline int scopeFrame(float low, float high)
{
    const auto level = [](float sample) {
        return static_cast<int>(std::lround((std::clamp(sample, -1.f, 1.f) + 1.f) *
                                           ((ScopeLevels - 1) * .5f)));
    };
    const int bottom = level(low), top = level(high);
    return 1 + top * (top + 1) / 2 + bottom;
}

// Audio writes each reduced min/max column once. The display thread snapshots
// the ring using a monotonic cursor; the current write never aliases the window.
class ScopeHistory {
public:
    void begin(int token, int samplesPerColumn)
    {
        if (token == token_ && samplesPerColumn == samplesPerColumn_) return;
        stamp_.store(0, std::memory_order_release);
        token_ = token;
        samplesPerColumn_ = samplesPerColumn;
        columns_ = count_ = 0;
        low_ = 1.f;
        high_ = -1.f;
    }

    void sample(float value)
    {
        low_ = std::min(low_, value);
        high_ = std::max(high_, value);
        if (++count_ < samplesPerColumn_) return;
        if (columns_ == CounterMask) columns_ = 0;
        frames_[columns_ % RingSize].store(scopeFrame(low_, high_), std::memory_order_relaxed);
        ++columns_;
        stamp_.store((static_cast<uint32_t>(token_) << CounterBits) | columns_, std::memory_order_release);
        low_ = 1.f;
        high_ = -1.f;
        count_ = 0;
    }

    std::array<int, ScopeColumns> snapshot(int token) const
    {
        std::array<int, ScopeColumns> result{};
        if (!token) return result;
        const auto stamp = stamp_.load(std::memory_order_acquire);
        if (stamp >> CounterBits != static_cast<uint32_t>(token)) return result;
        const auto end = stamp & CounterMask;
        const auto size = std::min(end, static_cast<uint32_t>(ScopeColumns));
        for (uint32_t i = 0; i < size; ++i)
            result[ScopeColumns - size + i] = frames_[(end - size + i) % RingSize].load(std::memory_order_relaxed);
        if (stamp >> CounterBits != stamp_.load(std::memory_order_acquire) >> CounterBits) return {};
        return result;
    }

private:
    static constexpr unsigned RingSize = 2 * ScopeColumns;
    static constexpr unsigned CounterBits = 24;
    static constexpr uint32_t CounterMask = (1u << CounterBits) - 1;
    std::array<std::atomic<int>, RingSize> frames_{};
    std::atomic<uint32_t> stamp_{0};
    int token_ = 0, samplesPerColumn_ = 0, count_ = 0;
    uint32_t columns_ = 0;
    float low_ = 1.f, high_ = -1.f;
};

} // namespace schema_audio
