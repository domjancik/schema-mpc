/* Record the outgoing FTDI serial frame through Linux usbmon. This never opens the tty. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

struct packet {
    uint64_t id;
    uint8_t type, transfer, endpoint, device;
    uint16_t bus;
    uint8_t no_setup, no_data;
    int64_t seconds;
    int32_t microseconds, status;
    uint32_t length, captured;
    uint8_t setup[8];
    uint8_t reserved[16];
};

struct request {
    struct packet* packet;
    void* data;
    size_t capacity;
};

_Static_assert(sizeof(struct packet) == 64, "The Linux usbmon extended header is 64 bytes");

int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    unsigned bus = strtoul(argv[1], NULL, 10), device = strtoul(argv[2], NULL, 10);
    if (bus == 0 || bus > 255 || device == 0 || device > 127) return 2;
    char filename[32];
    snprintf(filename, sizeof(filename), "/dev/usbmon%u", bus);
    int fd = open(filename, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { perror("usbmon open"); return 3; }
    struct pollfd watched[] = {{fd, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
    unsigned used = 0;
    int break_seen = 0, receiving = 0;
    uint8_t levels[513], payload[1024];
    uint64_t timestamp = 0;
    struct packet packet;
    struct request request = {&packet, payload, sizeof(payload)};
    for (;;) {
        int visible = poll(watched, 2, 1000);
        if (visible < 0 && errno == EINTR) continue;
        if (visible < 0 || watched[1].revents || watched[0].revents & (POLLERR | POLLHUP)) break;
        if (!(watched[0].revents & POLLIN)) continue;
        if (ioctl(fd, _IOW(0x92, 10, struct request), &request) < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            perror("usbmon get");
            close(fd);
            return 4;
        }
        if (packet.type != 'S' || packet.device != device || packet.bus != bus) continue;
        if (packet.transfer == 2 && packet.endpoint == 0 && packet.no_setup == 0 &&
            packet.setup[0] == 0x40 && packet.setup[1] == 4) {
            if (packet.setup[3] & 0x40) {
                break_seen = 1;
                receiving = 0;
            } else if (break_seen) {
                receiving = 1;
                break_seen = 0;
                used = 0;
                timestamp = (uint64_t)packet.seconds * 1000000 + packet.microseconds;
            }
        } else if (receiving && packet.transfer == 3 && packet.endpoint == 2) {
            if (packet.no_data || packet.captured != packet.length || packet.length > sizeof(levels) - used) {
                receiving = 0;
                continue;
            }
            memcpy(levels + used, payload, packet.length);
            used += packet.length;
            if (used == sizeof(levels)) {
                if (fwrite(&timestamp, sizeof(timestamp), 1, stdout) != 1 ||
                    fwrite(levels, sizeof(levels), 1, stdout) != 1 || fflush(stdout) != 0) break;
                receiving = 0;
            }
        }
    }
    close(fd);
}
