#pragma once

#include "pcm_tap.h"

#include <sys/socket.h>
#include <netinet/in.h>

namespace schema::pcm {

struct DatagramCounts {
    uint64_t sent = 0;
    uint64_t dropped = 0;
};

// Call from a dedicated worker every 1–2 ms at 44.1/48 kHz. A congested socket
// loses blocks, never postpones audio processing or retries stale audio.
inline void sendPending(Tap& tap, int fd, const sockaddr_in& destination,
                        const std::atomic<uint32_t>& activeEpoch, const std::atomic<uint32_t>& admission,
                        DatagramCounts& counts) noexcept {
    Block block;
    for (unsigned drained = 0; drained < Tap::MaxPending && tap.pop(block); ++drained) {
        if (block.admission != admission.load(std::memory_order_acquire) ||
            block.epoch != activeEpoch.load(std::memory_order_acquire))
            continue;
        const auto packet = encode(block, block.epoch, block.sampleRate);
        const auto sent = sendto(fd, packet.data(), packet.size(), MSG_DONTWAIT,
                                 reinterpret_cast<const sockaddr*>(&destination), sizeof(destination));
        if (sent == static_cast<ssize_t>(packet.size()))
            ++counts.sent;
        else
            ++counts.dropped;
    }
}

}  // namespace schema::pcm
