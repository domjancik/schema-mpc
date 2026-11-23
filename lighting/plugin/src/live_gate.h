#pragma once

#include <cstdint>

// VST2 hosts may report an unknown process level during both playback and mixdown.
// Require a playing transport and a short run of audio callbacks at wall-clock speed.
class LiveGate
{
public:
    bool accept(bool playing, int processLevel, uint32_t frames, float elapsed, uint32_t sampleRate)
    {
        const float expected = elapsed * static_cast<float>(sampleRate);
        const bool inTime = frames >= expected * 0.65f && frames <= expected * 1.40f;
        if (!playing || processLevel == 4 || elapsed < 0.01f || elapsed > 0.12f
            || sampleRate == 0 || frames == 0 || !inTime) {
            consecutive_ = 0;
            return false;
        }
        if (consecutive_ < 3)
            ++consecutive_;
        return consecutive_ == 3;
    }

private:
    unsigned consecutive_ = 0;
};
