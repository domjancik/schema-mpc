#pragma once

#include <array>
#include <cstdint>
#include <cstring>

struct RemoteOscFloat
{
    std::array<uint8_t, 64> bytes{};
    std::size_t size = 0;
};

inline RemoteOscFloat remoteOscFloat(const char* address, float value)
{
    RemoteOscFloat packet;
    const auto length = std::strlen(address);
    const auto padded = (length + 4) & ~std::size_t{3};
    if (padded > packet.bytes.size() - 8)
        return packet;
    std::memcpy(packet.bytes.data(), address, length);
    packet.bytes[padded] = ',';
    packet.bytes[padded + 1] = 'f';
    static_assert(sizeof(float) == sizeof(uint32_t));
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int i = 0; i < 4; ++i)
        packet.bytes[padded + 4 + i] = static_cast<uint8_t>(bits >> (24 - 8 * i));
    packet.size = padded + 8;
    return packet;
}
