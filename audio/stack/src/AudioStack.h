#pragma once

#include "dsp/adsr.h"
#include "dsp/lfo.h"
#include "dsp/oscillator.h"
#include "dsp/svf.h"
#include "dsp/tempo.h"

#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace schema_audio {

constexpr int Capacity = 16;
enum class Kind : uint8_t { Empty, Oscillator, Lfo, Midi, Gain, Envelope, Filter, Add, Multiply };

struct Property {
    const char* name;
    float minimum, maximum, initial;
    bool stepped = false;

    float decode(float unit) const
    {
        const float value = minimum + unit * (maximum - minimum);
        return stepped ? std::round(value) : value;
    }
};

struct Definition {
    const char* name;
    int inputs, count;
    int category;
    std::array<Property, 4> properties;
};

inline constexpr Definition Catalog[] = {
    {"", 0, 0, 0, {}},
    {"Oscillator", 0, 3, 0, {{{"Wave", 0, 3, 2, true}, {"Pitch", -24, 24, 0, true}, {"Width", 5, 95, 50}}}},
    {"LFO", 0, 4, 0, {{{"Rate (Hz)", .05f, 16, 2}, {"Shape", 0, 2, 0, true}, {"Sync", 0, 1, 0, true}, {"Division", 0, 6, 3, true}}}},
    {"MIDI", 0, 2, 0, {{{"Source", 0, 2, 0, true}, {"CC", 0, 119, 1, true}}}},
    {"Gain", 1, 1, 1, {{{"Gain (%)", 0, 200, 50}}}},
    {"Envelope", 1, 4, 1, {{{"Attack (ms)", 1, 500, 12}, {"Decay (ms)", 5, 1000, 220},
                            {"Sustain (%)", 0, 100, 70}, {"Release (ms)", 5, 1500, 180}}}},
    {"Filter", 1, 3, 1, {{{"Cutoff (Hz)", 40, 12000, 2000}, {"Resonance (%)", 0, 90, 15},
                          {"Mode", 0, 2, 0, true}}}},
    {"Add", 4, 0, 2, {}},
    {"Multiply", 4, 0, 2, {}},
};

inline const Definition& definition(Kind kind) { return Catalog[static_cast<int>(kind)]; }

struct Node {
    Kind kind = Kind::Empty;
    int parent = -1;
    uint32_t generation = 0;
    std::array<float, 4> value{};
    uint8_t slot = 0;
};

struct Program {
    struct Step {
        Node node;
        int index = 0, count = 0;
        std::array<int, 4> inputs{};
    };
    std::array<Step, Capacity> steps{};
    int count = 0;
};

class Graph {
public:
    std::array<Node, Capacity> nodes{};
    int root = -1;

    bool contains(int index) const
    {
        return index >= 0 && index < Capacity && nodes[index].kind != Kind::Empty;
    }

    int children(int parent, std::array<int, 4>& result) const
    {
        int count = 0;
        for (int i = 0; i < Capacity; ++i)
            if (contains(i) && nodes[i].parent == parent) {
                result[nodes[i].slot] = i;
                ++count;
            }
        return count;
    }

    int add(int parent, Kind kind, int slot = -1)
    {
        const int index = freeSlot();
        if (index < 0 || kind == Kind::Empty) return -1;
        if (parent == -1) {
            if (root >= 0) return -1;
            root = index;
            assign(index, -1, kind);
        } else {
            if (!contains(parent)) return -1;
            std::array<int, 4> inputs{};
            const int count = children(parent, inputs);
            if (count >= definition(nodes[parent].kind).inputs || slot > count) return -1;
            assign(index, -1, kind);
            insert(index, parent, slot < 0 ? count : slot);
        }
        return index;
    }

    int wrap(int index, Kind kind)
    {
        const int wrapper = freeSlot();
        if (wrapper < 0 || !contains(index) || definition(kind).inputs == 0) return -1;
        assign(wrapper, nodes[index].parent, kind, nodes[index].slot);
        if (root == index) root = wrapper;
        nodes[index].parent = wrapper;
        nodes[index].slot = 0;
        return wrapper;
    }

    bool exchange(int index, Kind kind)
    {
        std::array<int, 4> inputs{};
        if (!contains(index) || kind == Kind::Empty || children(index, inputs) > definition(kind).inputs)
            return false;
        if (nodes[index].kind != kind) assign(index, nodes[index].parent, kind, nodes[index].slot);
        return true;
    }

    bool move(int branch, int destination, int slot = -1)
    {
        if (!contains(branch) || branch == root || !contains(destination)) return false;
        const auto& node = nodes[branch];
        const bool sameParent = node.parent == destination;
        if (sameParent && slot < 0) return true;
        std::array<int, 4> inputs{};
        const int count = children(destination, inputs);
        if (slot > count || (!sameParent && count >= definition(nodes[destination].kind).inputs))
            return false;
        for (int parent = destination; parent >= 0; parent = nodes[parent].parent)
            if (parent == branch) return false;
        if (slot < 0) slot = count;
        if (sameParent && node.slot < slot) --slot;
        detach(branch);
        insert(branch, destination, slot);
        return true;
    }

    bool erase(int index)
    {
        if (!contains(index)) return false;
        std::array<int, 4> inputs{};
        const int count = children(index, inputs);
        if (count > 1) return false;
        if (count == 1) {
            nodes[inputs[0]].parent = nodes[index].parent;
            nodes[inputs[0]].slot = nodes[index].slot;
        } else if (root != index) {
            detach(index);
        }
        if (root == index) root = count == 1 ? inputs[0] : -1;
        nodes[index] = {};
        return true;
    }

    Program compile() const
    {
        Program result;
        if (root >= 0) emit(root, result);
        return result;
    }

    std::vector<uint8_t> encode() const
    {
        std::vector<uint8_t> result{'S', 'A', 'G', 2};
        for (const auto& node : nodes) {
            result.push_back(static_cast<uint8_t>(node.kind));
            result.push_back(static_cast<uint8_t>(node.parent + 1));
            result.push_back(node.slot);
            for (float value : node.value) {
                uint32_t bits = 0;
                std::memcpy(&bits, &value, sizeof(bits));
                for (int shift = 0; shift < 32; shift += 8)
                    result.push_back(static_cast<uint8_t>(bits >> shift));
            }
        }
        return result;
    }

    bool decode(const uint8_t* bytes, size_t size)
    {
        const bool legacy = size == 4 + Capacity * 18 && std::memcmp(bytes, "SAG\x01", 4) == 0;
        if (!legacy && (size != 4 + Capacity * 19 || std::memcmp(bytes, "SAG\x02", 4) != 0))
            return false;
        Graph candidate;
        std::array<int, Capacity> counts{}, slots{};
        candidate.generation_ = generation_;
        bytes += 4;
        for (int index = 0; index < Capacity; ++index) {
            if (bytes[0] > static_cast<int>(Kind::Multiply) || bytes[1] > Capacity) return false;
            const Kind kind = static_cast<Kind>(*bytes++);
            const int parent = *bytes++ - 1;
            const int slot = legacy ? (kind != Kind::Empty && parent >= 0 ? counts[parent] : 0) : *bytes++;
            if (slot >= 4 || ((kind == Kind::Empty || parent < 0) && slot != 0)) return false;
            if (kind != Kind::Empty && parent >= 0) {
                ++counts[parent];
                if (slots[parent] & (1 << slot)) return false;
                slots[parent] |= 1 << slot;
            }
            candidate.assign(index, kind == Kind::Empty ? -1 : parent, kind, slot);
            auto& node = candidate.nodes[index];
            for (int field = 0; field < 4; ++field) {
                uint32_t bits = 0;
                for (int shift = 0; shift < 32; shift += 8)
                    bits |= static_cast<uint32_t>(*bytes++) << shift;
                auto& value = node.value[field];
                std::memcpy(&value, &bits, sizeof(value));
                const auto& property = definition(kind).properties[field];
                if (!std::isfinite(value) || value < property.minimum || value > property.maximum)
                    return false;
            }
            if (candidate.contains(index) && parent == -1) {
                if (candidate.root >= 0) return false;
                candidate.root = index;
            }
        }
        for (int index = 0; index < Capacity; ++index) {
            if (!candidate.contains(index)) continue;
            const int count = counts[index];
            if (count > definition(candidate.nodes[index].kind).inputs || slots[index] != (1 << count) - 1)
                return false;
            int ancestor = index;
            for (int depth = 0; ancestor != candidate.root; ++depth) {
                if (depth >= Capacity || !candidate.contains(ancestor)) return false;
                ancestor = candidate.nodes[ancestor].parent;
                if (ancestor < 0) return false;
            }
        }
        *this = candidate;
        return true;
    }

private:
    uint32_t generation_ = 0;

    int freeSlot() const
    {
        for (int i = 0; i < Capacity; ++i)
            if (!contains(i)) return i;
        return -1;
    }

    void detach(int index)
    {
        auto& node = nodes[index];
        for (auto& sibling : nodes)
            if (sibling.parent == node.parent && sibling.slot > node.slot && sibling.kind != Kind::Empty)
                --sibling.slot;
        node.parent = -1;
    }

    void insert(int index, int parent, int slot)
    {
        for (auto& sibling : nodes)
            if (sibling.parent == parent && sibling.slot >= slot && sibling.kind != Kind::Empty)
                ++sibling.slot;
        nodes[index].parent = parent;
        nodes[index].slot = static_cast<uint8_t>(slot);
    }

    void assign(int index, int parent, Kind kind, int slot = 0)
    {
        auto& node = nodes[index];
        node = {kind, parent, ++generation_, {}, static_cast<uint8_t>(slot)};
        const auto& type = definition(kind);
        for (int i = 0; i < type.count; ++i) node.value[i] = type.properties[i].initial;
    }

    int emit(int index, Program& program) const
    {
        Program::Step step{nodes[index], index};
        step.count = children(index, step.inputs);
        for (int i = 0; i < step.count; ++i) step.inputs[i] = emit(step.inputs[i], program);
        program.steps[program.count] = step;
        return program.count++;
    }
};

// One writer and one reader own private buffers. The atomic exchange transfers
// ownership of the third buffer, even when UI edits arrive faster than audio blocks.
class ProgramMailbox {
public:
    void publish(const Program& program)
    {
        slots_[writer_] = program;
        writer_ = exchange_.exchange(writer_ | Ready, std::memory_order_acq_rel) & Index;
    }

    const Program& receive()
    {
        if (exchange_.load(std::memory_order_acquire) & Ready)
            reader_ = exchange_.exchange(reader_, std::memory_order_acq_rel) & Index;
        return slots_[reader_];
    }

private:
    static constexpr int Ready = 4, Index = 3;
    std::array<Program, 3> slots_{};
    std::atomic<int> exchange_{1};
    int writer_ = 2, reader_ = 0;
};

struct SampleContext {
    float pitchHz, velocity, pressure, tempo;
    const float* controls = nullptr;
    double ppq = -1;
};

class Runtime {
public:
    void prepare(double rate)
    {
        for (auto& state : states_) {
            state.osc.setSampleRate(rate);
            state.lfo.setSampleRate(rate);
            state.envelope.setSampleRate(rate);
            state.filter.setSampleRate(rate);
        }
    }

    void start()
    {
        held_ = true;
        for (auto& state : states_) state.generation = 0;
    }

    void release()
    {
        held_ = false;
        for (auto& state : states_) state.envelope.noteOff();
    }

    float render(const Program& program, const SampleContext& context,
                 float* peaks = nullptr, bool refresh = true, bool syncPhase = false,
                 int probe = -1, float* probeSample = nullptr)
    {
        std::array<float, Capacity> output{};
        for (int i = 0; i < program.count; ++i) {
            const auto& step = program.steps[i];
            auto& state = states_[step.index];
            const bool fresh = state.generation != step.node.generation;
            const auto& p = step.node.value;
            if (fresh) {
                state.generation = step.node.generation;
                state.osc.resetPhase();
                state.lfo.reset();
                state.envelope.reset();
                state.filter.reset();
            }
            const float input = step.count ? output[step.inputs[0]] : 0;
            float result = 0;
            using namespace mpc::dsp;
            switch (step.node.kind) {
            case Kind::Oscillator:
                if (refresh || fresh) {
                    state.osc.setWave(static_cast<int>(p[0]));
                    state.osc.setFrequency(context.pitchHz * semitonesToRatio(p[1]));
                    state.osc.setPulseWidth(p[2] * .01f);
                }
                result = state.osc.process();
                break;
            case Kind::Lfo: {
                constexpr float divisions[]{.125f, .25f, .5f, 1.f, 2.f, 4.f, 8.f};
                if (refresh || fresh) {
                    state.lfo.setShape(static_cast<int>(p[1]));
                    if (p[2] >= .5f) state.lfo.setTempoSync(context.tempo, divisions[static_cast<int>(p[3])]);
                    else state.lfo.setFrequency(p[0]);
                }
                if ((syncPhase || fresh) && p[2] >= .5f && context.ppq >= 0)
                    state.lfo.syncToPpq(context.ppq);
                result = .5f + .5f * state.lfo.process();
                break;
            }
            case Kind::Midi:
                result = p[0] == 0 ? context.velocity : p[0] == 1 ? context.pressure :
                    context.controls ? context.controls[static_cast<int>(p[1])] : 0.f;
                break;
            case Kind::Gain:
                result = input * p[0] * .01f;
                break;
            case Kind::Envelope:
                if (refresh || fresh) state.envelope.set(p[0], p[1], p[2] * .01f, p[3]);
                if (fresh && held_) state.envelope.noteOn();
                result = input * state.envelope.process();
                break;
            case Kind::Filter:
                if (refresh || fresh) state.filter.set(p[0], p[1] * .01f);
                result = state.filter.process(input, static_cast<int>(p[2]));
                break;
            case Kind::Add:
                for (int child = 0; child < step.count; ++child) result += output[step.inputs[child]];
                break;
            case Kind::Multiply:
                result = input;
                for (int child = 1; child < step.count; ++child) result *= output[step.inputs[child]];
                break;
            case Kind::Empty:
                break;
            }
            output[i] = std::clamp(result, -32.f, 32.f);
            if (peaks) peaks[step.index] = std::max(peaks[step.index], std::abs(output[i]));
            if (probeSample && step.index == probe) *probeSample = output[i];
        }
        return program.count ? output[program.count - 1] : 0.f;
    }

private:
    struct State {
        mpc::dsp::PolyBlepOsc osc;
        mpc::dsp::LFO lfo;
        mpc::dsp::ADSR envelope;
        mpc::dsp::SVF filter;
        uint32_t generation = 0;
    };
    std::array<State, Capacity> states_{};
    bool held_ = false;
};
} // namespace schema_audio
