#include "session_sender_linux.h"
#include <arpa/inet.h>
#include <sys/time.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

using namespace schema::pcm;

int main() {
    const int listener = socket(AF_INET, SOCK_DGRAM, 0);
    assert(listener >= 0);
    const timeval timeout{1, 0};
    assert(setsockopt(listener, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
    socklen_t size = sizeof(address);
    assert(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size) == 0);

    SessionSender sender;
    assert(sender.start(address));
    sender.setLive(true);
    std::array<float, BlockFrames> samples;
    samples.fill(0.25f);
    const auto receive = [&] {
        Packet packet;
        return recv(listener, packet.data(), packet.size(), 0) == static_cast<ssize_t>(packet.size())
            ? packet : Packet{};
    };
    const auto epochEquals = [](const Packet& a, const Packet& b) {
        return std::memcmp(a.data() + 4, b.data() + 4, 4) == 0;
    };
    sender.capture(samples.data(), nullptr, BlockFrames, 48000, true);
    const auto first = receive();
    assert(std::memcmp(first.data(), "SCP1", 4) == 0);
    sender.capture(samples.data(), nullptr, BlockFrames, 48000, true);
    const auto second = receive();
    assert(epochEquals(first, second) && second[8] == BlockFrames);
    sender.capture(samples.data(), nullptr, BlockFrames, 48000, false);
    assert(receive() == Packet{});
    sender.capture(samples.data(), nullptr, BlockFrames, 48000, true);
    const auto resumed = receive();
    assert(!epochEquals(first, resumed) && resumed[8] == 0);
    sender.capture(samples.data(), nullptr, BlockFrames, 44100, true);
    const auto changedRate = receive();
    assert(!epochEquals(resumed, changedRate) && changedRate[8] == 0 && changedRate[16] == (44100 & 255));
    sender.setLive(false);
    sender.setLive(true);
    sender.capture(samples.data(), nullptr, BlockFrames, 44100, true);
    const auto changedSource = receive();
    assert(!epochEquals(changedRate, changedSource) && changedSource[8] == 0);
    sender.stop();
    close(listener);
}
