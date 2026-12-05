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

inline constexpr std::size_t AnalysisBusCount = 8;
inline constexpr std::size_t GraphExportCount = 8;
inline constexpr char MeterBusName[] = "\0schema-analysis-buses-v1";

inline MeterPacket analysisBusPacket(uint32_t bus, uint64_t owner, Meter meter)
{
    return MeterPacket{bus, owner, meter.peak, meter.rms};
}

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

    bool present(unsigned slot, int64_t now) const
    {
        if (slot < 1 || slot > slots_.size()) return false;
        const auto& source = slots_[slot - 1];
        return now < source.expires && now >= source.conflict;
    }

    Meter read(unsigned slot, int64_t now) const
    {
        return present(slot, now) ? slots_[slot - 1].meter : Meter{};
    }

    Meter merged(int64_t now) const
    {
        Meter result;
        for (unsigned slot = 1; slot <= slots_.size(); ++slot) {
            const auto meter = read(slot, now);
            result.peak = std::max(result.peak, meter.peak);
            result.rms = std::max(result.rms, meter.rms);
        }
        return result;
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
    std::array<Source, AnalysisBusCount> slots_{};
};
