#include "pcm_tap.h"
#ifdef __linux__
#include "udp_export_linux.h"
#endif

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <array>
#include <cassert>
#include <fstream>

using namespace schema::pcm;

int main(int argc, char** argv) {
    assert(argc == 2);
    Tap tap;
    std::array<float, BlockFrames> left, right;
    left.fill(0.5f);
    right.fill(-1.25f);
    Block output;
    tap.push(left.data(), right.data(), 100);
    assert(!tap.pop(output));
    tap.push(left.data(), right.data(), 28);
    assert(tap.pop(output) && output.firstFrame == 0);
    assert(output.samples[0] == 0.5f && output.samples.back() == -1.25f);
    const auto packet = encode(output, 7, 48000);
    std::ofstream file(argv[1], std::ios::binary);
    file.write(reinterpret_cast<const char*>(packet.data()), packet.size());
    assert(file.good());
    for (unsigned i = 0; i < Tap::MaxPending + 1; ++i)
        tap.push(left.data(), nullptr, BlockFrames);
    for (unsigned i = 1; i <= Tap::MaxPending; ++i)
        assert(tap.pop(output) && output.firstFrame == i * BlockFrames && output.samples[1] == 0.5f);
    assert(!tap.pop(output));
    tap.push(nullptr, nullptr, BlockFrames);
    assert(tap.pop(output) && output.firstFrame == (Tap::MaxPending + 2) * BlockFrames);
    assert(output.samples[0] == 0.0f && output.samples.back() == 0.0f);

    tap.begin(11, 44100, 1);
    tap.push(left.data(), right.data(), BlockFrames);
    tap.begin(12, 48000, 3);
    tap.push(left.data(), right.data(), BlockFrames);
    assert(tap.pop(output) && output.epoch == 11 && output.sampleRate == 44100 && output.admission == 1);
    assert(output.firstFrame == 0);
    assert(tap.pop(output) && output.epoch == 12 && output.sampleRate == 48000 && output.admission == 3);
    assert(output.firstFrame == 0);
}
