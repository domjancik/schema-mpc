#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace schema::pcm {

constexpr std::size_t BlockFrames = 128;
constexpr std::size_t HeaderBytes = 24;
constexpr std::size_t PacketBytes = HeaderBytes + BlockFrames * 2 * sizeof(float);

struct Block {
    uint64_t firstFrame = 0;
    uint32_t epoch = 0;
    uint32_t sampleRate = 0;
    uint32_t admission = 0;
    std::array<float, BlockFrames * 2> samples{};
};

using Packet = std::array<uint8_t, PacketBytes>;

inline void storeLittleEndian(uint8_t* destination, uint64_t value, std::size_t bytes) noexcept {
    for (std::size_t i = 0; i < bytes; ++i)
        destination[i] = static_cast<uint8_t>(value >> (8 * i));
}

// Run only on the sender worker. The caller supplies a new nonzero epoch on restart.
inline Packet encode(const Block& block, uint32_t epoch, uint32_t sampleRate) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    Packet packet{};
    std::memcpy(packet.data(), "SCP1", 4);
    storeLittleEndian(packet.data() + 4, epoch, 4);
    storeLittleEndian(packet.data() + 8, block.firstFrame, 8);
    storeLittleEndian(packet.data() + 16, sampleRate, 4);
    storeLittleEndian(packet.data() + 20, BlockFrames, 2);
    packet[22] = 2;
    for (std::size_t i = 0; i < block.samples.size(); ++i) {
        uint32_t bits;
        std::memcpy(&bits, &block.samples[i], sizeof(bits));
        storeLittleEndian(packet.data() + HeaderBytes + i * sizeof(float), bits, sizeof(bits));
    }
    return packet;
}

// One audio callback producer, one sender worker consumer. No sockets, locks, or
// allocation in push(). When full, drop one whole block and advance the sample clock.
class Tap {
public:
    static constexpr unsigned MaxPending = 8;

    // Producer only. Queued blocks keep their metadata so a new epoch cannot relabel them.
    void begin(uint32_t epoch, uint32_t sampleRate, uint32_t admission) noexcept {
        building_.firstFrame = 0;
        building_.epoch = epoch;
        building_.sampleRate = sampleRate;
        building_.admission = admission;
        fill_ = 0;
    }

    void push(const float* left, const float* right, std::size_t frames) noexcept {
        for (std::size_t frame = 0; frame < frames; ++frame) {
            building_.samples[fill_ * 2] = left ? left[frame] : 0.0f;
            building_.samples[fill_ * 2 + 1] = right ? right[frame] : building_.samples[fill_ * 2];
            if (++fill_ == BlockFrames) {
                publish();
                fill_ = 0;
                building_.firstFrame += BlockFrames;
            }
        }
    }

    bool pop(Block& block) noexcept {
        const auto read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
            return false;
        block = ready_[read];
        read_.store(next(read), std::memory_order_release);
        return true;
    }

private:
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    static constexpr unsigned RingSize = MaxPending + 1;

    static constexpr unsigned next(unsigned index) noexcept { return (index + 1) % RingSize; }

    void publish() noexcept {
        const auto write = write_.load(std::memory_order_relaxed);
        const auto following = next(write);
        if (following == read_.load(std::memory_order_acquire))
            return;
        ready_[write] = building_;
        write_.store(following, std::memory_order_release);
    }

    alignas(64) std::atomic<unsigned> read_{0};
    alignas(64) std::atomic<unsigned> write_{0};
    std::array<Block, RingSize> ready_{};
    Block building_{};
    std::size_t fill_ = 0;
};

}  // namespace schema::pcm
