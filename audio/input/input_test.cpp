#include "src/Input.cpp"
#include <cmath>
#include <cstdio>

int main()
{
    Input input;
    if (std::strcmp(input.info().name, u8"Schéma Input") != 0
        || input.info().uniqueId != MPC_FOURCC('S','c','I','n')) return 1;
    float left[]{-.5f, .25f}, right[]{.75f, -1.f}, leftOut[2]{}, rightOut[2]{};
    const float* inputs[]{left,right};
    float* outputs[]{leftOut,rightOut};
    mpc::ProcessContext context{};
    context.inputs = inputs;
    context.outputs = outputs;
    context.numInputs = context.numOutputs = 2;
    context.numFrames = 2;
    input.process(context);
    if (std::memcmp(leftOut,left,sizeof(left)) || std::memcmp(rightOut,right,sizeof(right))) return 2;
    const auto measured = input.lastMeter();
    if (measured.peak != 1.f || std::abs(measured.rms - std::sqrt(1.875f/4)) > 1e-6f) return 3;
    const auto packet = analysisBusPacket(8, 4, measured);
    if (packet.slot != 8 || packet.owner != 4 || packet.peak != 1.f) return 4;
    std::puts("Schéma Input: ID, stereo pass-through, peak/RMS and bus packet passed");
}
