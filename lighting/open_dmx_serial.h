#pragma once

#include <asm/termbits.h>
#include <asm/ioctls.h>
#include <cerrno>
#include <cstddef>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>

inline int openDmx(const char* device)
{
    const int fd = open(device, O_WRONLY | O_NOCTTY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return -1;
    termios2 settings{};
    if (ioctl(fd, TIOCEXCL) == 0 && ioctl(fd, TCGETS2, &settings) == 0) {
        settings.c_iflag = 0;
        settings.c_oflag = 0;
        settings.c_lflag = 0;
        settings.c_cflag = BOTHER | CS8 | CSTOPB | CLOCAL | CREAD;
        settings.c_ispeed = settings.c_ospeed = 250000;
        if (ioctl(fd, TCSETS2, &settings) == 0)
            return fd;
    }
    const int error = errno;
    close(fd);
    errno = error;
    return -1;
}

inline bool sendDmx(int fd, const unsigned char* channels)
{
    unsigned char frame[513]{};
    std::memcpy(frame + 1, channels, 512);
    const auto control = [fd](unsigned long operation, int value) {
        int result;
        do {
            result = ioctl(fd, operation, value);
        } while (result < 0 && errno == EINTR);
        return result == 0;
    };
    if (!control(TIOCSBRK, 0))
        return false;
    std::this_thread::sleep_for(std::chrono::microseconds(180));
    if (!control(TIOCCBRK, 0))
        return false;
    std::this_thread::sleep_for(std::chrono::microseconds(25));
    for (std::size_t offset = 0; offset < sizeof(frame);) {
        const auto count = write(fd, frame + offset, sizeof(frame) - offset);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return false;
        offset += static_cast<std::size_t>(count);
    }
    return control(TCSBRK, 1);
}

inline bool sendDmx(int fd, unsigned char brightness)
{
    const unsigned char channels[512]{brightness};
    return sendDmx(fd, channels);
}
