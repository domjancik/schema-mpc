#include "usb_dmx_output.h"
#include <cassert>

int main()
{
    int attempts = 0;
    int failures = 0;
    int darkFrames = 0;
    int releases = 0;
    UsbDmxOutput output;
    using Status = UsbDmxOutput::Status;
    const auto open = [&] {
        ++attempts;
        return attempts == 1 ? UsbDmxOutput::Port{-1, Status::NoAdapter}
                             : UsbDmxOutput::Port{3, Status::Direct};
    };
    const auto release = [&](int fd) { assert(fd == 3); ++releases; };
    const auto write = [&](int fd, const unsigned char* channels) {
        assert(fd == 3);
        if (!channels[0]) ++darkFrames;
        return !failures;
    };
    const unsigned char frame[512]{100};
    assert(output.send(frame, 0, open, write, release) == Status::NoAdapter);
    assert(output.send(frame, 50, open, write, release) == Status::NoAdapter);
    assert(attempts == 1);
    assert(output.send(frame, 1000, open, write, release) == Status::Direct);
    failures = 1;
    assert(output.send(frame, 1033, open, write, release) == Status::SendFailed);
    assert(releases == 1);
    failures = 0;
    assert(output.send(frame, 2033, open, write, release) == Status::Direct);
    output.stop(write, release);
    output.stop(write, release);
    assert(darkFrames == 1 && releases == 2);
}
