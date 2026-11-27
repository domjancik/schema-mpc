#include "usb_dmx_output.h"
#include <cassert>

int main()
{
    UsbDmxLiveGate gate;
    assert(!gate.accept(true, 0, 1584, 0.033f, 48000, 33));
    assert(!gate.accept(true, 0, 1584, 0.033f, 48000, 66));
    assert(gate.accept(true, 0, 1584, 0.033f, 48000, 99));
    // A short host stall keeps the open port armed.
    assert(gate.accept(true, 0, 0, 0.033f, 48000, 132));
    assert(gate.accept(true, 0, 1584, 0.033f, 48000, 165));
    assert(gate.accept(true, 0, 1584, 0.033f, 48000, 198));
    assert(gate.accept(true, 0, 1584, 0.033f, 48000, 231));
    assert(gate.accept(true, 0, 0, 0.033f, 48000, 430));
    assert(!gate.accept(true, 0, 0, 0.033f, 48000, 462));
    assert(!gate.accept(true, 0, 1584, 0.033f, 48000, 495));
    assert(!gate.accept(true, 0, 1584, 0.033f, 48000, 528));
    assert(gate.accept(true, 0, 1584, 0.033f, 48000, 561));
    assert(!gate.accept(false, 0, 1584, 0.033f, 48000, 594));
    assert(!gate.accept(true, 0, 1584, 0.033f, 48000, 627));
    assert(!gate.accept(true, 0, 1584, 0.033f, 48000, 660));
    assert(gate.accept(true, 0, 1584, 0.033f, 48000, 693));
    assert(!gate.accept(true, 4, 1584, 0.033f, 48000, 726));

    UsbDmxFrames pending;
    UsbDmxFrames::Channels levels{42};
    pending.publish(1, levels, 100);
    assert(pending.frame(1, 300).channels[0] == 42);
    assert(pending.frame(1, 601).channels[0] == 0);
    assert(pending.frame(2, 300).channels[0] == 0);
    levels[0] = 123;
    pending.publish(2, levels, 310);
    assert(pending.frame(2, 320).channels[0] == 123);
    pending.publish(3, levels, 400, 2);
    const auto fresh = pending.frame(3, 450);
    const auto held = pending.frame(3, 899);
    assert(fresh.count == 2 && held.count == 2 && held.channels[0] == 123);
    assert(pending.frame(3, 900).count == 0);
    assert(pending.frame(4, 450).count == 0);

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
