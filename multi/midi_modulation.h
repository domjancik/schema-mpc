#pragma once

#include "midi_route.h"

#include <cmath>

inline constexpr unsigned MidiTargetCount = 8;

struct MidiControlTarget {
    uint64_t node = 0;
    uint32_t fixtureLayer = 0, kind = 0, channel = 0, number = 0;
    float level = 0, start = 0, end = 0, response = 0;
};

class MidiModulation {
public:
    using Targets = std::array<MidiControlTarget, MidiTargetCount>;

    template<class Send>
    void update(const Targets& targets, int64_t now, Send send)
    {
        for (auto& state : active_) {
            if (!state.target.kind) continue;
            const auto matching = std::find_if(targets.begin(), targets.end(), [&](const auto& target) {
                return sameOutput(state.target, target);
            });
            if (matching == targets.end()) {
                if (!state.held || note(state, false, send)) state = {};
            }
        }
        for (const auto& target : targets) {
            if (!target.kind || !std::isfinite(target.level)) continue;
            auto state = std::find_if(active_.begin(), active_.end(), [&](const auto& state) {
                return sameOutput(state.target, target);
            });
            if (state == active_.end()) {
                state = std::find_if(active_.begin(), active_.end(), [](const auto& state) {
                    return !state.target.kind;
                });
                if (state == active_.end()) continue;
                state->filtered = target.level;
            }
            state->target = target;
            if (target.kind == 2) {
                const float threshold = state->held ? std::max(0.f, target.start - target.end) : target.start;
                const bool open = state->held ? target.level > threshold : target.level >= threshold;
                if (open != state->held && note(*state, open, send)) state->held = open;
                continue;
            }

            if (target.response <= 0.f) {
                state->filtered = target.level;
            } else {
                const float elapsed = static_cast<float>(std::max<int64_t>(0, now - state->sampleAt));
                const float mix = -std::expm1(-elapsed / target.response);
                state->filtered += (target.level - state->filtered) * mix;
            }
            state->sampleAt = now;
            if (now < state->nextCC) continue;
            const int value = static_cast<int>(std::lround(target.start + (target.end - target.start) * state->filtered));
            if (value != state->lastCC &&
                send(MidiRoute::Message{MidiRoute::Kind::Control, static_cast<uint8_t>(target.channel),
                    static_cast<uint8_t>(target.number), static_cast<uint8_t>(std::clamp(value, 0, 127))})) {
                state->lastCC = value;
                state->nextCC = now + 40;
            }
        }
    }

private:
    struct State {
        MidiControlTarget target;
        bool held = false;
        int lastCC = -1;
        float filtered = 0;
        int64_t nextCC = 0, sampleAt = 0;
    };

    static bool sameOutput(const MidiControlTarget& a, const MidiControlTarget& b)
    {
        return a.kind == b.kind && a.node == b.node && a.fixtureLayer == b.fixtureLayer &&
               a.channel == b.channel && a.number == b.number;
    }

    template<class Send>
    bool note(const State& state, bool open, Send send)
    {
        const int velocity = open ? std::clamp(static_cast<int>(state.target.response), 1, 127) : 0;
        return send(MidiRoute::Message{open ? MidiRoute::Kind::NoteOn : MidiRoute::Kind::NoteOff,
            static_cast<uint8_t>(state.target.channel), static_cast<uint8_t>(state.target.number),
            static_cast<uint8_t>(velocity)});
    }

    std::array<State, MidiTargetCount> active_{};
};
