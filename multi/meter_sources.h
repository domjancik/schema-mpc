#pragma once

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

struct Meter
{
    float peak = 0;
    float rms = 0;
};

struct MeterPacket
{
    uint32_t slot;
    uint64_t owner;
    float peak;
    float rms;
};

class MeterSources
{
public:
    bool accept(const MeterPacket& packet, int64_t now)
    {
        if (packet.slot < 1 || packet.slot > slots_.size() || !packet.owner ||
            !valid(packet.peak) || !valid(packet.rms))
            return false;
        auto& slot = slots_[packet.slot - 1];
        if (slot.owner == packet.owner || (now >= slot.expires && now >= slot.conflict)) {
            slot.owner = packet.owner;
            slot.meter = {packet.peak, packet.rms};
            slot.expires = now + LeaseMs;
        } else {
            slot.conflict = now + LeaseMs;
        }
        return true;
    }

    Meter read(unsigned slot, int64_t now) const
    {
        const auto& source = slots_[slot - 1];
        return now < source.expires && now >= source.conflict ? source.meter : Meter{};
    }

    Meter merged(int64_t now) const
    {
        const auto a = read(1, now);
        const auto b = read(2, now);
        return {std::max(a.peak, b.peak), std::max(a.rms, b.rms)};
    }

private:
    static constexpr int64_t LeaseMs = 120;
    static bool valid(float value)
    {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    }

    struct Source
    {
        Meter meter;
        uint64_t owner = 0;
        int64_t expires = 0;
        int64_t conflict = 0;
    };
    std::array<Source, 2> slots_{};
};
