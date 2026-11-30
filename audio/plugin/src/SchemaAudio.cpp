#include "mpc_plugin.h"
#include "dsp/adsr.h"
#include "dsp/lfo.h"
#include "dsp/oscillator.h"
#include "dsp/svf.h"
#include "dsp/smoother.h"
#include "dsp/tempo.h"
#include "dsp/voice.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace mpc::dsp;

class SchemaAudio final : public mpc::Plugin
{
    enum Param {
        Tone, Mix, Ring, Level, WaveA, WaveB, TuneB, Width, Resonance, Drive, Spread,
        Attack, Decay, Sustain, Release, LfoShape, Sync, Rate, Division, LfoTarget, LfoDepth,
        MidiChannel, Bend, MidiSource, CC, MidiTarget, MidiDepth,
    };
    enum Target { Unassigned, ToPitch, ToTone, ToMix, ToLevel };
    static constexpr int Voices = 8;
    struct Voice {
        PolyBlepOsc oscillatorA, oscillatorB;
        ADSR envelope;
        SVF filter;
        float velocity = 0.f;
    };

public:
    SchemaAudio() : Plugin(info())
    {
        using namespace mpc;
        const std::vector<std::string> waves{"Sine", "Triangle", "Saw", "Pulse"};
        const std::vector<std::string> targets{"Off", "Pitch", "Tone", "Mix", "Level"};
        addParam(logParam("tone", "Tone", 45, 18000, 2400, "Hz", 0));
        addParam(floatParam("mix", "Osc B mix", 0, 100, 35, "%", 0));
        addParam(floatParam("ring", "Multiply", 0, 100, 0, "%", 0));
        addParam(floatParam("level", "Level", -48, 0, -9, "dB", 1));
        addParam(choiceParam("wave_a", "Osc A", waves, 2));
        addParam(choiceParam("wave_b", "Osc B", waves, 1));
        addParam(intParam("tune_b", "Osc B pitch", -24, 24, -12, "st"));
        addParam(floatParam("width", "Pulse width", 5, 95, 50, "%", 0));
        addParam(floatParam("resonance", "Resonance", 0, 85, 18, "%", 0));
        addParam(floatParam("drive", "Drive", 0, 100, 12, "%", 0));
        addParam(floatParam("spread", "Spread", 0, 100, 25, "%", 0));
        addParam(logParam("attack", "Attack", 1, 2500, 12, "ms", 0));
        addParam(logParam("decay", "Decay", 5, 3500, 480, "ms", 0));
        addParam(floatParam("sustain", "Sustain", 0, 100, 68, "%", 0));
        addParam(logParam("release", "Release", 5, 5000, 310, "ms", 0));
        addParam(choiceParam("lfo_shape", "LFO shape", LFO::shapeNames(), 0));
        addParam(boolParam("sync", "Tempo sync", false));
        addParam(logParam("rate", "Rate", 0.05f, 22, 2, "Hz", 2));
        addParam(choiceParam("division", "Division", divisionNames(), kDivisionQuarter));
        addParam(choiceParam("lfo_target", "LFO target", targets, ToTone));
        addParam(floatParam("lfo_depth", "LFO depth", -100, 100, 15, "%", 0));
        addParam(intParam("midi_channel", "MIDI channel", 0, 16, 0));
        addParam(intParam("bend", "Bend range", 0, 24, 2, "st"));
        addParam(choiceParam("midi_source", "MIDI source", {"CC", "Pressure", "Velocity"}, 0));
        addParam(intParam("cc", "CC number", 0, 119, 1));
        addParam(choiceParam("midi_target", "MIDI target", targets, ToTone));
        addParam(floatParam("midi_depth", "MIDI depth", -100, 100, 25, "%", 0));

        const auto preset = [this](const char* name, std::initializer_list<std::pair<int, float>> values) {
            std::vector<float> state;
            for (int i = 0; i < numParams(); ++i) state.push_back(param(i).def);
            for (const auto& [parameter, value] : values) state[parameter] = value;
            addProgram(name, std::move(state));
        };
        preset("Warm Keys", {});
        preset("Low Current", {{WaveB, 0}, {Tone, 680}, {Mix, 55}, {Drive, 35}, {Sustain, 88}, {Spread, 5}});
        preset("Glass Pluck", {{WaveA, 0}, {WaveB, 1}, {TuneB, 19}, {Ring, 52}, {Attack, 3}, {Decay, 270}, {Sustain, 0}});
        preset("Moving Air", {{WaveA, 1}, {WaveB, 2}, {TuneB, 7}, {Tone, 1150}, {Sync, 1}, {LfoDepth, 45},
                              {Attack, 490}, {Release, 1050}, {Spread, 72}});
    }

    bool formatValue(int index, float value, std::string& result) override
    {
        if (index == MidiChannel && value == 0) {
            result = "Omni";
            return true;
        }
        return false;
    }

    void prepare(double rate, int) override
    {
        for (auto& voice : voices_) {
            voice.oscillatorA.setSampleRate(rate);
            voice.oscillatorB.setSampleRate(rate);
            voice.envelope.setSampleRate(rate);
            voice.filter.setSampleRate(rate);
        }
        lfo_.setSampleRate(rate);
        gain_.setTime(12.f, rate);
        reset();
    }

    void reset() override
    {
        allocator_.reset();
        lfo_.reset();
        controls_.fill({});
        for (auto& voice : voices_) {
            voice.envelope.reset();
            voice.filter.reset();
        }
        gain_.snap(dbToGain(get(Level)));
    }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numOutputs < 2 || !ctx.outputs[0] || !ctx.outputs[1])
            return;
        const int channel = getInt(MidiChannel);
        const int midiSource = getInt(MidiSource);
        const int cc = getInt(CC);
        if (channel != channel_ || cc != controller_) {
            if (channel != channel_) reset();
            for (auto& control : controls_) control.cc = 0.f;
            channel_ = channel;
            controller_ = cc;
        }
        lfo_.setShape(getInt(LfoShape));
        if (getBool(Sync)) {
            lfo_.setTempoSync(ctx.transport.bpm, divisionBeats(getInt(Division)));
            if (ctx.transport.playing && ctx.transport.ppqValid)
                lfo_.syncToPpq(ctx.transport.ppqPos);
        } else {
            lfo_.setFrequency(get(Rate));
        }
        gain_.setTarget(dbToGain(get(Level)));
        const float tone = get(Tone), bRatio = semitonesToRatio(get(TuneB)), q = get(Resonance) * .01f;
        const float mix = get(Mix) * .01f, ring = get(Ring) * .01f, spread = get(Spread) * .01f;
        const float midiDepth = get(MidiDepth) * .01f, lfoDepth = get(LfoDepth) * .01f, bend = get(Bend);
        const int lfoTarget = getInt(LfoTarget), midiTarget = getInt(MidiTarget);
        for (auto& voice : voices_) {
            voice.oscillatorA.setWave(getInt(WaveA));
            voice.oscillatorB.setWave(getInt(WaveB));
            voice.oscillatorA.setPulseWidth(get(Width) * .01f);
            voice.oscillatorB.setPulseWidth(get(Width) * .01f);
            voice.filter.setDrive(1.f + get(Drive) * .035f);
            voice.envelope.set(get(Attack), get(Decay), get(Sustain) * .01f, get(Release));
        }

        int event = 0;
        for (int i = 0; i < ctx.numFrames; ++i) {
            bool refresh = i % 16 == 0;
            while (event < ctx.numMidiEvents && ctx.midi[event].sampleOffset <= i) {
                refresh |= handle(ctx.midi[event++], channel, cc);
            }
            const float lfo = lfo_.process() * lfoDepth;
            float left = 0.f, right = 0.f;
            for (int slot = 0; slot < Voices; ++slot) {
                if (!allocator_.isActive(slot)) continue;
                const auto& note = allocator_.slot(slot);
                auto& voice = voices_[slot];
                const auto& control = controls_[note.note / 128];
                const float midi = (midiSource == 0 ? control.cc : midiSource == 1 ? control.pressure : voice.velocity)
                    * midiDepth;
                const auto modulation = [&](Target destination) {
                    return (lfoTarget == destination ? lfo : 0.f) + (midiTarget == destination ? midi : 0.f);
                };
                if (refresh) {
                    const float pitch = static_cast<float>(note.note % 128) + control.bend * bend +
                        2.f * modulation(ToPitch);
                    const float hz = 440.f * semitonesToRatio(pitch - 69.f);
                    voice.oscillatorA.setFrequency(hz);
                    voice.oscillatorB.setFrequency(hz * bRatio);
                    voice.filter.set(tone * std::exp2(4.f * modulation(ToTone)), q);
                }
                const float a = voice.oscillatorA.process(), b = voice.oscillatorB.process();
                const float blend = std::clamp(mix + .5f * modulation(ToMix), 0.f, 1.f);
                const float layered = a + (b - a) * blend;
                const float input = layered + (a * b - layered) * ring;
                const float envelope = voice.envelope.process();
                const float amplitude = std::clamp(1.f + modulation(ToLevel), 0.f, 2.f);
                const float signal = voice.filter.process(input, SVF::Mode::Lowpass) * envelope * voice.velocity * amplitude;
                const float pan = spread * (2.f * static_cast<float>(slot) / (Voices - 1) - 1.f);
                left += signal * (1.f - pan);
                right += signal * (1.f + pan);
                if (!voice.envelope.isActive()) allocator_.voiceFinished(slot);
            }
            const float gain = gain_.process() * .33f;
            ctx.outputs[0][i] = softLimit(left * gain);
            ctx.outputs[1][i] = softLimit(right * gain);
        }
    }

private:
    struct Control {
        float cc = 0.f, pressure = 0.f, bend = 0.f;
        bool sustain = false;
    };

    static mpc::PluginInfo info()
    {
        mpc::PluginInfo data;
        data.name = "Schéma Audio";
        data.vendor = "Schema Lab";
        data.uniqueId = MPC_FOURCC('S', 'c', 'A', 'u');
        data.isInstrument = true;
        data.numInputs = 0;
        data.numOutputs = 2;
        data.version = 100;
        return data;
    }

    static float softLimit(float value) { return value / (1.f + std::abs(value)); }

    bool handle(const mpc::MidiEvent& event, int filter, int cc)
    {
        const int channel = event.channel();
        if (filter != 0 && filter != channel + 1) return false;
        const int note = channel * 128 + event.note();
        auto& control = controls_[channel];

        if (event.isNoteOn()) {
            const auto slot = allocator_.noteOn(note, event.velocity());
            auto& voice = voices_[slot];
            if (!voice.envelope.isActive()) {
                voice.oscillatorA.resetPhase();
                voice.oscillatorB.resetPhase(.25f);
                voice.filter.reset();
            }
            voice.velocity = event.velocity() / 127.f;
            voice.envelope.noteOn();
        } else if (event.isNoteOff()) {
            const int slot = allocator_.noteOff(note);
            if (slot >= 0 && !control.sustain) voices_[slot].envelope.noteOff();
        } else if (event.isAllNotesOff()) {
            for (int i = 0; i < Voices; ++i) {
                const auto& slot = allocator_.slot(i);
                if (!slot.active || slot.note / 128 != channel) continue;
                if (event.controller() == 120) {
                    voices_[i].envelope.reset();
                    allocator_.voiceFinished(i);
                } else {
                    if (slot.held) allocator_.noteOff(slot.note);
                    voices_[i].envelope.noteOff();
                }
            }
        } else if (event.isController()) {
            if (event.controller() == 64) {
                control.sustain = event.controllerValue() >= 64;
                if (!control.sustain) {
                    for (int i = 0; i < Voices; ++i) {
                        const auto& slot = allocator_.slot(i);
                        if (slot.active && !slot.held && slot.note / 128 == channel && !voices_[i].envelope.isReleasing())
                            voices_[i].envelope.noteOff();
                    }
                }
            }
            if (event.controller() == cc) control.cc = event.controllerValue() / 127.f;
        } else if (event.isAftertouch()) {
            control.pressure = event.data[1] / 127.f;
        } else if (event.isPitchBend()) {
            control.bend = event.pitchBend() / 8192.f;
        } else {
            return false;
        }
        return true;
    }

    std::array<Voice, Voices> voices_{};
    VoiceAllocator<Voices> allocator_;
    std::array<Control, 16> controls_{};
    LFO lfo_;
    Smoother gain_;
    int channel_ = 0, controller_ = 1;
};

MPC_PLUGIN_ENTRY(SchemaAudio)
