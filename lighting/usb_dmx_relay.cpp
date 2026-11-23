#include "usb_dmx_relay.h"
#include <cerrno>
#include "open_dmx_serial.h"
#include <arpa/inet.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <sys/socket.h>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
static volatile std::sig_atomic_t stopping = 0;
static void stop(int) { stopping = 1; }

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "Usage: schema-usb-dmx-relay /dev/serial/by-id/… seconds\n");
        return 2;
    }
    char* end = nullptr;
    const auto seconds = std::strtol(argv[2], &end, 10);
    if (!*argv[2] || *end || seconds < 0 || seconds > 2400)
        return 2;
    const bool bench = seconds > 0;
    constexpr const char* status = "/run/schema-usb-dmx/online";
    if (bench)
        alarm(static_cast<unsigned>(seconds + 5));
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    const int udp = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(6454);
    if (udp < 0 || bind(udp, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        std::perror("Binding loopback Art-Net");
        return 1;
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const auto start = Clock::now();
    const auto until = start + std::chrono::seconds(seconds);
    auto next = start;
    auto openAt = start;
    auto statusAt = start;
    DmxLease lease;
    int fd = -1;
    std::puts("listening");
    while (!stopping && (!bench || Clock::now() < until)) {
        const auto now = Clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
        if (fd < 0 && now >= openAt) {
            fd = openDmx(argv[1]);
            openAt = now + 1s;
            if (bench || fd >= 0)
                std::printf("adapter %lld %s\n", static_cast<long long>(ms), fd >= 0 ? "online" : "unavailable");
        }
        unsigned char packet[531];
        for (int i = 0; i < 64; ++i) {
            const auto size = recv(udp, packet, sizeof(packet), 0);
            if (size < 0)
                break;
            if (fd >= 0)
                lease.receive(packet, static_cast<std::size_t>(size), 31001, ms);
        }
        if (fd >= 0) {
            const auto value = lease.level(ms);
            if (sendDmx(fd, lease.frame(ms).data())) {
                if (bench)
                    std::printf("frame %lld %u\n", static_cast<long long>(ms), unsigned(value));
                else if (now >= statusAt) {
                    const int marker = open(status, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
                    if (marker >= 0) {
                        futimens(marker, nullptr);
                        close(marker);
                    }
                    statusAt = now + 1s;
                }
            } else {
                std::printf("adapter %lld disconnected\n", static_cast<long long>(ms));
                close(fd);
                fd = -1;
                lease.clear();
                if (!bench)
                    unlink(status);
            }
        }
        next += 33333us;
        if (next <= now)
            next = now + 33333us;
        std::this_thread::sleep_until(next);
    }
    if (fd >= 0) {
        for (int i = 0; i < 3 && sendDmx(fd, static_cast<unsigned char>(0)); ++i)
            std::this_thread::sleep_for(33ms);
        close(fd);
    }
    close(udp);
    if (!bench)
        unlink(status);
}
