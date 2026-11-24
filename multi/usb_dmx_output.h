
#pragma once

#include <cstdint>

class UsbDmxOutput
{
public:
    enum class Status {
        Off, Waiting, NoAdapter, MultipleAdapters, Unavailable, Direct, LegacyRelay, SendFailed, OwnedElsewhere,
    };

    struct Port {
        int fd;
        Status status;
    };

    UsbDmxOutput() = default;
    UsbDmxOutput(const UsbDmxOutput&) = delete;
    UsbDmxOutput& operator=(const UsbDmxOutput&) = delete;

    template<class Open, class Write, class Release>
    Status send(const unsigned char* frame, int64_t now, Open open, Write write, Release release)
    {
        if (port_.fd < 0 && now >= retryAt_) {
            port_ = open();
            retryAt_ = now + 1000;
        }
        if (port_.fd >= 0 && !write(port_.fd, frame)) {
            release(port_.fd);
            port_ = {-1, Status::SendFailed};
            retryAt_ = now + 1000;
        }
        return port_.status;
    }

    template<class Write, class Release>
    void stop(Write write, Release release)
    {
        if (port_.fd >= 0) {
            const unsigned char dark[512]{};
            write(port_.fd, dark);
            release(port_.fd);
        }
        port_ = {-1, Status::Off};
        retryAt_ = 0;
    }

private:
    Port port_{-1, Status::Off};
    int64_t retryAt_ = 0;
};
