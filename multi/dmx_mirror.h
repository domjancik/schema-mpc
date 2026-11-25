#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

class DmxMirror {
public:
    explicit DmxMirror(const std::string& path)
    {
        std::FILE* config = std::fopen(path.c_str(), "r");
        if (!config)
            return;
        char address[16]{};
        unsigned port = 0;
        char extra = 0;
        const int items = std::fscanf(config, "%15s %u %c", address, &port, &extra);
        std::fclose(config);
        if (items != 2 || port != ArchivePort ||
            inet_pton(AF_INET, address, &archive_.sin_addr) != 1)
            return;
        const auto host = ntohl(archive_.sin_addr.s_addr);
        if (host == INADDR_ANY || host == INADDR_BROADCAST || IN_MULTICAST(host))
            return;
        archive_.sin_family = AF_INET;
        archive_.sin_port = htons(ArchivePort);
        socket_ = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    }

    ~DmxMirror()
    {
        if (socket_ >= 0)
            ::close(socket_);
    }

    DmxMirror(const DmxMirror&) = delete;
    DmxMirror& operator=(const DmxMirror&) = delete;

    // Call only after the real output writer succeeds. Archive failures never
    // change its result, block for a receiver, or trigger a retry.
    void publish(unsigned universe, const uint8_t* levels, std::size_t count)
    {
        if (socket_ < 0 || universe > 32767 || count < 2 || count > 512 || count % 2)
            return;
        uint8_t packet[530]{'A', 'r', 't', '-', 'N', 'e', 't', 0, 0, 0x50, 0, 14,
            sequence_, 0, static_cast<uint8_t>(universe), static_cast<uint8_t>(universe >> 8),
            static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count)};
        std::copy_n(levels, count, packet + 18);
        sequence_ = sequence_ == 255 ? 1 : sequence_ + 1;
        ::sendto(socket_, packet, 18 + count, MSG_DONTWAIT,
                 reinterpret_cast<const sockaddr*>(&archive_), sizeof(archive_));
    }

private:
    static constexpr unsigned ArchivePort = 19110;
    sockaddr_in archive_{};
    int socket_ = -1;
    uint8_t sequence_ = 1;
};
