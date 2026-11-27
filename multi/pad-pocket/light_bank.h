#pragma once
#include "ble_packet.h"
#include <algorithm>
#include <array>

namespace pocket {
inline constexpr int LightRecordSize = 26;
inline constexpr int LightBankSize = 16 * LightRecordSize;
inline constexpr int LightRgbOffset = 5;
using Rgb = std::array<uint8_t,3>;
using PadRgb = std::array<Rgb,16>;

constexpr int flipPadRow(int pad)
{
    return (3 - pad / 4) * 4 + pad % 4;
}

constexpr int lightOffset(int pad)
{
    return flipPadRow(pad) * LightRecordSize + LightRgbOffset;
}

inline Bytes rgbBank(const Bytes& baseline, const PadRgb& colors)
{
    auto bank = baseline;
    for (int pad = 0; pad < 16; ++pad)
        std::copy(colors[pad].begin(), colors[pad].end(), bank.begin() + lightOffset(pad));
    return bank;
}

struct LightSpan {
    int first = 0;
    int last = 0;

    int offset() const { return first * LightRecordSize + LightRgbOffset; }
    int size() const { return (last - first) * LightRecordSize + 3; }
};

struct LightSpans {
    std::array<LightSpan,16> spans{};
    unsigned count = 0;
};

inline LightSpans lightSpans(const PadRgb& current, const PadRgb& target, unsigned capacity)
{
    LightSpans result;
    for (int physical = 0; physical < 16; ++physical) {
        const auto pad = flipPadRow(physical);
        if (current[pad] == target[pad]) continue;
        if (result.count && (physical - result.spans[result.count - 1].first) * LightRecordSize + 3 <=
                static_cast<int>(capacity)) {
            result.spans[result.count - 1].last = physical;
        } else {
            result.spans[result.count++] = {physical, physical};
        }
    }
    return result;
}
}
