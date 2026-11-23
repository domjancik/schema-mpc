#pragma once

#include <cstdint>
#include <string>

inline std::string studioAddress(uint32_t ipv4, uint16_t port)
{
    if (!ipv4)
        return "No LAN IPv4 address";
    auto host = std::to_string(ipv4 >> 24) + "." + std::to_string((ipv4 >> 16) & 255)
              + "." + std::to_string((ipv4 >> 8) & 255) + "." + std::to_string(ipv4 & 255)
              + ":" + std::to_string(port) + "/mpc";
    // The MPC's VST parameter display allows 31 characters plus NUL.
    if (host.size() + 7 <= 31)
        host.insert(0, "http://");
    return host;
}
