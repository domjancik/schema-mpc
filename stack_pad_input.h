#pragma once

#include <array>
#include <atomic>
#include <cstdint>

inline int stackPadIndex(unsigned midiNote)
{
    return midiNote >= 36 && midiNote <= 51 ? static_cast<int>(midiNote - 36) : -1;
}

class StackPadQueue {
public:
    void push(unsigned pad, uint32_t epoch)
    {
        const auto write = write_.load(std::memory_order_relaxed);
        if (write - read_.load(std::memory_order_acquire) >= entries_.size()) return;
        entries_[write % entries_.size()] = {pad, epoch};
        write_.store(write + 1, std::memory_order_release);
    }

    int take(uint32_t epoch)
    {
        auto read = read_.load(std::memory_order_relaxed);
        const auto write = write_.load(std::memory_order_acquire);
        while (read != write) {
            const auto entry = entries_[read % entries_.size()];
            read_.store(++read, std::memory_order_release);
            if (entry.epoch == epoch) return static_cast<int>(entry.pad);
        }
        return -1;
    }

private:
    struct Entry { unsigned pad = 0; uint32_t epoch = 0; };
    std::array<Entry, 32> entries_{};
    std::atomic<uint32_t> read_{0}, write_{0};
};
