#pragma once
#include <cstdint>
#include <optional>
#include <vector>

namespace pocket {
using Bytes = std::vector<uint8_t>;

inline Bytes pocketRegion(uint8_t region, uint32_t address, uint32_t length)
{
    Bytes bytes{region};
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(address >> shift);
    for (int shift = 0; shift < 24; shift += 8) bytes.push_back(length >> shift);
    return bytes;
}

inline Bytes pocketPacket(uint8_t command, const Bytes& data)
{
    const auto size = data.size();
    Bytes bytes{0, 0x59, command, uint8_t(size), uint8_t(size >> 8), uint8_t(size >> 16)};
    uint8_t checksum = 255;
    for (auto byte : data) {
        bytes.push_back(byte);
        checksum -= byte;
    }
    bytes.push_back(checksum);
    return bytes;
}

inline std::optional<Bytes> takePocketPacket(Bytes& incoming)
{
    while (incoming.size() >= 2) {
        if (incoming[0] == 0 && incoming[1] == 0x59) {
            if (incoming.size() < 6) return {};
            const unsigned length = incoming[3] | (incoming[4] << 8) | (incoming[5] << 16);
            if (length <= 2048) {
                const auto size = length + 7;
                if (incoming.size() < size) return {};
                uint8_t checksum = 255;
                for (unsigned index = 6; index < size - 1; ++index) checksum -= incoming[index];
                if (checksum == incoming[size - 1]) {
                    Bytes packet(incoming.begin(), incoming.begin() + size);
                    incoming.erase(incoming.begin(), incoming.begin() + size);
                    return packet;
                }
            }
        }
        incoming.erase(incoming.begin());
    }
    return {};
}
}
