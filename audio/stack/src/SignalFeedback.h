#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace schema_audio {

constexpr int ScopeColumns = 80;
constexpr int ScopeLevels = 25;
constexpr int ScopeLevelsPerBank = 5;
constexpr int ScopeBanks = ScopeLevels / ScopeLevelsPerBank;
constexpr int ScopeFrames = 1 + ScopeLevels * ScopeLevelsPerBank;

struct ScopeSegment {
    int bank = 0;
    int frame = 0;
};

inline ScopeSegment scopeSegment(float from, float to)
{
    const auto level = [](float value) {
        return static_cast<int>(std::lround((std::clamp(value, -1.f, 1.f) + 1.f) * ((ScopeLevels - 1) * .5f)));
    };
    const int start = level(from);
    return {start / ScopeLevelsPerBank, 1 + (start % ScopeLevelsPerBank) * ScopeLevels + level(to)};
}

class ScopeHistory {
public:
    struct Trace {
        bool ready = false;
        std::array<float, ScopeColumns + 1> points{};
    };

    void begin(int token, float samplesPerPoint)
    {
        samplesPerPoint = std::max(1.f, samplesPerPoint);
        if (token == token_ && samplesPerPoint == samplesPerPoint_) return;
        stamp_.store(0, std::memory_order_release);
        token_ = token;
        samplesPerPoint_ = samplesPerPoint;
        points_ = count_ = 0;
        elapsed_ = sum_ = 0.f;
    }

    void sample(float value)
    {
        sum_ += value;
        ++count_;
        elapsed_ += 1.f;
        if (elapsed_ < samplesPerPoint_) return;
        // Average the input samples at each screen point and keep the fractional
        // interval so both 44.1 kHz and 48 kHz have the same displayed timebase.
        if (points_ == CounterMask) points_ = 0;
        history_[points_ % RingSize].store(sum_ / count_, std::memory_order_relaxed);
        ++points_;
        stamp_.store((static_cast<uint32_t>(token_) << CounterBits) | points_, std::memory_order_release);
        elapsed_ -= samplesPerPoint_;
        sum_ = 0.f;
        count_ = 0;
    }

    Trace snapshot(int token, bool triggered) const
    {
        if (!token) return {};
        const auto stamp = stamp_.load(std::memory_order_acquire);
        if (stamp >> CounterBits != static_cast<uint32_t>(token)) return {};
        const auto end = stamp & CounterMask;
        const auto size = std::min(end, static_cast<uint32_t>(2 * ScopeColumns + 1));
        if (size <= ScopeColumns) return {};
        std::array<float, 2 * ScopeColumns + 1> samples{};
        for (uint32_t i = 0; i < size; ++i)
            samples[i] = history_[(end - size + i) % RingSize].load(std::memory_order_relaxed);
        const auto after = stamp_.load(std::memory_order_acquire);
        if (after >> CounterBits != stamp >> CounterBits ||
            (after & CounterMask) - end > RingSize - size) return {};

        Trace trace{true, {}};
        int start = static_cast<int>(size) - ScopeColumns - 1;
        float phase = 0.f;
        if (triggered) {
            // Use the newest completed upward zero crossing, with a small
            // hysteresis check to avoid locking onto silence or numerical noise.
            for (int i = start; i > 1; --i) {
                const float left = samples[i - 1], right = samples[i];
                if (left < 0.f && right >= 0.f &&
                    (samples[i - 2] < -.015f || right > .015f)) {
                    start = i - 1;
                    phase = -left / (right - left);
                    break;
                }
            }
        }
        for (int i = 0; i <= ScopeColumns; ++i) {
            const float value = samples[start + i];
            trace.points[i] = phase > 0.f ? value + phase * (samples[start + i + 1] - value) : value;
        }
        return trace;
    }

private:
    static constexpr unsigned RingSize = 4 * ScopeColumns;
    static constexpr unsigned CounterBits = 24;
    static constexpr uint32_t CounterMask = (1u << CounterBits) - 1;
    static_assert(std::atomic<float>::is_always_lock_free, "The scope must publish without a lock");
    std::array<std::atomic<float>, RingSize> history_{};
    std::atomic<uint32_t> stamp_{0};
    int token_ = 0, count_ = 0;
    uint32_t points_ = 0;
    float samplesPerPoint_ = 1.f, elapsed_ = 0.f, sum_ = 0.f;
};

class ScopePresentation {
public:
    bool pending() const { return next_ < ScopeColumns; }

    void submit(const ScopeHistory::Trace& trace, bool controlScope)
    {
        const auto levels = [controlScope](float sample) { return controlScope ? 2.f * sample - 1.f : sample; };
        for (int column = 0; column < ScopeColumns; ++column)
            segments_[column] = trace.ready
                ? scopeSegment(levels(trace.points[column]), levels(trace.points[column + 1])) : ScopeSegment{};
        next_ = 0;
    }

    template <typename Publish>
    void publish(Publish&& emit)
    {
        constexpr int ColumnsPerService = 12;
        const int end = std::min(next_ + ColumnsPerService, ScopeColumns);
        for (; next_ < end; ++next_)
            emit(next_, segments_[next_]);
    }

private:
    std::array<ScopeSegment, ScopeColumns> segments_{};
    int next_ = ScopeColumns;
};

} // namespace schema_audio
