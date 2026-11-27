
#pragma once

#include "../lighting/plugin/src/live_gate.h"
#include <array>
#include <cstdint>
#include <mutex>

class UsbDmxLiveGate
{
public:
    bool accept(bool playing, int level, uint32_t frames, float elapsed, uint32_t rate, int64_t now)
    {
        if (!playing || level == 4) {
            gate_ = {};
            validUntil_ = 0;
            return false;
        }
        if (gate_.accept(playing, level, frames, elapsed, rate))
            validUntil_ = now + 220;
        return now < validUntil_;
    }

private:
    LiveGate gate_;
    int64_t validUntil_ = 0;
};

class UsbDmxFrames
{
public:
    using Channels = std::array<uint8_t, 512>;
    struct Frame {
        Channels channels{};
        std::size_t count = 0;
    };

    void publish(uint32_t owner, const Channels& channels, int64_t now, std::size_t count = 512)
    {
        const std::scoped_lock lock(mutex_);
        frame_ = {channels, count};
        owner_ = owner;
        validUntil_ = now + 500;
    }

    Frame frame(uint32_t owner, int64_t now)
    {
        const std::scoped_lock lock(mutex_);
        return owner == owner_ && now < validUntil_ ? frame_ : Frame{};
    }

private:
    std::mutex mutex_;
    Frame frame_{};
    uint32_t owner_ = 0;
    int64_t validUntil_ = 0;
};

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
