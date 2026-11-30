#include "mpc_plugin.h"
#include "AudioStack.h"
#include "../../../stack_pad_input.h"
#if defined(__linux__) && defined(__arm__)
#include "../../../multi/meter_sources.h"
#include "../../../multi/pad-pocket/editor_socket_linux.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include "SignalFeedback.h"
#include "Timing.h"
#include "dsp/voice.h"
#include "../../../multi/stack_navigation.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <thread>

using namespace schema_audio;

namespace {
constexpr int Columns = 3, Rows = 3, Cells = 12, VoiceCount = 8;
constexpr int StudMaskCount = 13, SocketCount = 6;
constexpr int OverviewColumns = 4, OverviewRows = 5, OverviewCells = OverviewColumns * OverviewRows;
constexpr int OverviewStudMaskCount = 34, OverviewSocketCount = 8;
constexpr int CompactColumns = 6, CompactRows = 7, CompactCells = CompactColumns * CompactRows;
constexpr int CompactStudMaskCount = 233, CompactSocketCount = 12;
enum Param {
    Level, Block, Field, Value, Scroll, Previous, Next, PreviousField, NextField,
    AddInput, Wrap, Exchange, Remove, Mark, Paste, Cancel, Category,
    SelectedName, FieldName, FieldValue, Status, Editing, CatalogMode, CatalogCategory,
    HasSelection, HasField, HasAdd, HasRemove, CanPaste, CanMark, MoreAbove, MoreBelow, MoreLeft, MoreRight,
    Left, Right, Up, Down, ChoiceFirst, ChoiceEnd = ChoiceFirst + 8,
    CellFirst = ChoiceEnd, SpanFirst = CellFirst + Cells, StyleFirst = SpanFirst + Cells,
    StudFirst = StyleFirst + Cells, SocketFirst = StudFirst + Cells, ClipFirst = SocketFirst + Cells,
    CreateTab = ClipFirst + Cells, ModifyTab, CombineTab, PropertyCount, PropertyCursor,
    PropertyLabelFirst, CardValueFirst = PropertyLabelFirst + 4, SeamFirst = CardValueFirst + Cells * 3,
    PickerActive = SeamFirst + Cells,
    Zoom, Live, ScopeEnabled, ScopeKind, DetailActivityFirst,
    OverviewHitFirst = DetailActivityFirst + Cells,
    OverviewSpanFirst = OverviewHitFirst + OverviewCells,
    OverviewStyleFirst = OverviewSpanFirst + OverviewCells,
    OverviewStudFirst = OverviewStyleFirst + OverviewCells,
    OverviewSocketFirst = OverviewStudFirst + OverviewCells,
    OverviewClipFirst = OverviewSocketFirst + OverviewCells,
    OverviewActivityFirst = OverviewClipFirst + OverviewCells,
    ScopeFirst = OverviewActivityFirst + OverviewCells,
    ScopeBankFirst = ScopeFirst + ScopeColumns,
    SlotDial = ScopeBankFirst + ScopeColumns, SlotPosition, NextSlot, HasSlots, InputMarker,
    MacroFirst, MacroEnd = MacroFirst + MacroCount,
    MacroMappingState = MacroEnd, MacroMappingMode, MacroMappingOpen, MacroMappingLane, MacroMappingA, MacroMappingB,
    MacroMappingApply, MacroMappingClear, MacroMappingUndo, MacroMappingCancel, MacroMappingCanUndo, MacroMappingError, ExportSlot, PadEdit, MacroChoice, MacroTargetsFirst,
    ZoomOut = MacroTargetsFirst + MacroCount, ZoomIn, FoldBranch, FoldState,
    CompactHitFirst, CompactSpanFirst = CompactHitFirst + CompactCells,
    CompactBodyFirst = CompactSpanFirst + CompactCells, CompactStudFirst = CompactBodyFirst + CompactCells,
    CompactSocketFirst = CompactStudFirst + CompactCells, CompactClipFirst = CompactSocketFirst + CompactCells,
    CompactActivityFirst = CompactClipFirst + CompactCells,
    UndoBranch = CompactActivityFirst + CompactCells, CanUndoBranch,
    EnumCount, EnumCursor, EnumVisible, EnumLabelFirst, ExportSelectFirst = EnumLabelFirst + MacroCount,
    ExportStateFirst = ExportSelectFirst + ExportCount + 1,
    Diagnostics = ExportStateFirst + ExportCount + 1, CardExportFirst,
};

enum class Edit { None, Add, Wrap, Exchange, Remove };
enum class Message { None, Full, Incompatible, MoveReady };

int studFrame(int mask)
{
    int frame = 0;
    for (int value = 0; value < mask; ++value)
        if (!(value & (value >> 1))) ++frame;
    return frame;
}

int choiceCount(Kind kind, int field)
{
    if (kind == Kind::Oscillator && field == 0) return 4;
    if (kind == Kind::Lfo && field != 0) return field == 1 ? 3 : field == 2 ? 2 : 7;
    if (kind == Kind::Midi && field == 0) return 3;
    if (kind == Kind::Macro) return MacroCount;
    if (kind == Kind::Filter && field == 2) return 3;
    return 0;
}

std::string propertyText(const Node& node, int field)
{
    const float value = node.value[field];
    const int count = choiceCount(node.kind, field);
    const int index = std::clamp(static_cast<int>(value) - (node.kind == Kind::Macro ? 1 : 0), 0, std::max(0, count - 1));
    switch (node.kind) {
    case Kind::Oscillator:
        if (field == 0) return std::array{"Sine", "Triangle", "Saw", "Pulse"}[index];
        break;
    case Kind::Lfo:
        if (field == 1) return std::array{"Sine", "Triangle", "Saw"}[index];
        if (field == 2) return index ? "On" : "Off";
        if (field == 3) return std::array{"1/32", "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars"}[index];
        break;
    case Kind::Midi:
        if (field == 0) return std::array{"Velocity", "Pressure", "CC"}[index];
        break;
    case Kind::Macro: return "Macro " + std::to_string(index + 1);
    case Kind::Filter:
        if (field == 2) return std::array{"Low-pass", "Band-pass", "High-pass"}[index];
        break;
    default:
        break;
    }
    char text[32];
    std::snprintf(text, sizeof(text), node.kind == Kind::Lfo && field == 0 ? "%.2f" : "%.0f", value);
    return text;
}
}

class SchemaAudioStack final : public mpc::Plugin {
public:
    SchemaAudioStack() : Plugin(infoForStack())
    {
        using namespace mpc;
        addParam(floatParam("level", "Level", -48, 0, -9, "dB", 1));
        addParam(floatParam("block", "Block", 0, 1, .5f, "", 3));
        addParam(floatParam("field", "Property", 0, 1, .5f, "", 3));
        addParam(floatParam("value", "Value", 0, 1, 0, "", 3));
        addParam(floatParam("scroll", "Rows", 0, 1, 0, "", 3));
        for (const char* name : {"Previous block", "Next block", "Previous property", "Next property",
                                 "Add input", "Wrap", "Exchange", "Delete", "Mark branch", "Paste branch", "Cancel"})
            addFlag(name);
        addParam(intParam("category", "Category", 0, 2, 0));
        for (const char* name : {"Selection name", "Field name", "Field value", "Status", "Edit mode"})
            addFlag(name);
        addParam(intParam("catalog_mode", "Catalog mode", 0, 4, 0));
        addParam(intParam("catalog_category", "Catalog category", 0, 3, 0));
        for (const char* name : {"Has selection", "Has property", "Has add", "Has remove", "Can paste",
                                 "Can mark", "More above", "More below", "More left", "More right",
                                 "Pan left", "Pan right", "Pan up", "Pan down"})
            addFlag(name);
        for (int type = 1; type < BlockKinds; ++type) addFlag(definition(static_cast<Kind>(type)).name);
        for (const auto& group : {std::pair{"card", 1}, {"span", Columns}, {"style", 7},
                                  {"studs", 8 * StudMaskCount - 1}, {"socket", 8 * SocketCount - 1}, {"clip", 24}})
            for (int i = 0; i < Cells; ++i)
                addParam(intParam((std::string(group.first) + std::to_string(i)).c_str(),
                    (std::string(group.first) + " " + std::to_string(i)).c_str(), 0, group.second, 0));

        for (const char* name : {"Show Create", "Show Modify", "Show Combine"}) addFlag(name);
        addParam(intParam("field_count", "Property count", 0, 32, 0));
        addParam(intParam("field_cursor", "Property cursor", 0, 208, 0));
        for (int i = 0; i < 4; ++i) addFlag(("Property label " + std::to_string(i)).c_str());
        for (int i = 0; i < Cells * 3; ++i) addFlag(("Card value " + std::to_string(i)).c_str());
        for (int i = 0; i < Cells; ++i)
            addParam(intParam(("seam" + std::to_string(i)).c_str(),
                ("Selected seam " + std::to_string(i)).c_str(), 0, SocketCount - 1, 0));
        addFlag("Picker active");
        addParam(intParam("overview", "Overview", 0, 2, 0));
        addParam(boolParam("live_feedback", "Live feedback", true));
        addParam(boolParam("show_scope", "Show scope", true));
        addGridParams("Scope kind", 1, 2);
        addGridParams("Detail activity", Cells, 37);
        addGridParams("Overview block", OverviewCells, 1);
        addGridParams("Overview span", OverviewCells, OverviewColumns);
        addGridParams("Overview body", OverviewCells, 7);
        addGridParams("Overview studs", OverviewCells, 8 * OverviewStudMaskCount - 1);
        addGridParams("Overview socket", OverviewCells, 8 * OverviewSocketCount - 1);
        addGridParams("Overview edge", OverviewCells, 24);
        addGridParams("Overview activity", OverviewCells, 37);
        addGridParams("Scope column", ScopeColumns, ScopeFrames - 1);
        addGridParams("Scope bank", ScopeColumns, ScopeBanks - 1);
        addParam(intParam("input_slot", "Input slot", 0, 2 * StackDial::Center, StackDial::Center));
        addFlag("Slot position");
        addFlag("Next slot");
        addFlag("Has slots");
        addParam(intParam("input_marker", "Selected input marker", 0, CompactRows * (2 * CompactColumns + 3), 0));
        for (int lane = 1; lane <= MacroCount; ++lane) {
            const auto id = "macro_" + std::to_string(lane);
            const auto name = "Macro " + std::to_string(lane);
            addParam(floatParam(id.c_str(), name.c_str(), 0, 1, 0, "", 3));
        }
        const auto panel = [&](mpc::Param parameter) {
            parameter.automatable = false;
            addParam(parameter);
        };
        panel(intParam("macro_mapping_state", "Mapping state", 0, 3, 0));
        panel(boolParam("macro_mapping_mode", "Macro mapping editor", false));
        panel(boolParam("macro_mapping_open", "Open macro mapping", false));
        panel(intParam("macro_mapping_lane", "Mapping lane", 1, MacroCount, 1));
        panel(floatParam("macro_mapping_a", "Mapping start", 0, 1, 0, "", 3));
        panel(floatParam("macro_mapping_b", "Mapping end", 0, 1, 1, "", 3));
        panel(boolParam("macro_mapping_apply", "Apply macro mapping", false));
        panel(boolParam("macro_mapping_clear", "Clear macro mapping", false));
        panel(boolParam("macro_mapping_undo", "Undo macro clear", false));
        panel(boolParam("macro_mapping_cancel", "Close macro mapping", false));
        panel(boolParam("macro_mapping_can_undo", "Mapping can undo", false));
        panel(boolParam("macro_mapping_error", "Mapping error", false));
        panel(intParam("export_slot", "Audio export", 0, ExportCount, 0));
        panel(boolParam("pad_edit", "Pad editing", false));
        panel(boolParam("add_macro_source", "Macro", false));
        for (int lane = 1; lane <= MacroCount; ++lane) {
            const auto id = "macro_targets_" + std::to_string(lane);
            const auto name = "Macro targets " + std::to_string(lane);
            panel(intParam(id.c_str(), name.c_str(), 0, 1, 0));
        }
        panel(boolParam("zoom_out", "Stack zoom out", false));
        panel(boolParam("zoom_in", "Stack zoom in", false));
        panel(boolParam("branch_fold", "Fold selected branch", false));
        panel(intParam("branch_fold_state", "Branch fold state", 0, 2, 0));
        addGridParams("Compact block", CompactCells, 1);
        addGridParams("Compact span", CompactCells, CompactColumns);
        addGridParams("Compact body", CompactCells, 7);
        addGridParams("Compact studs", CompactCells, CompactStudMaskCount - 1);
        addGridParams("Compact socket", CompactCells, 8 * CompactSocketCount - 1);
        addGridParams("Compact edge", CompactCells, 24);
        addGridParams("Compact activity", CompactCells, 37);
        addFlag("Undo branch move");
        addFlag("Can undo branch move");
        panel(intParam("enum_count", "Enum count", 0, 32, 0));
        panel(intParam("enum_cursor", "Enum cursor", 0, 208, 0));
        panel(boolParam("enum_visible", "Enum visible", false));
        addGridParams("Enum label", MacroCount, 1);
        addGridParams("Export choice", ExportCount + 1, 1);
        addGridParams("Export state", ExportCount + 1, 2);
        panel(boolParam("diagnostics", "Local diagnostics", false));
        addGridParams("Card export", CompactCells, ExportCount);
        // The graph owns its defaults. VST preset selection must not write to the
        // editor's action, cursor, property value, or derived display parameters.
        addProgram("Audio Stack", {});

        selected_ = graph_.add(-1, Kind::Oscillator);
        graph_.wrap(selected_, Kind::Envelope);
        commit();
        try {
            feedbackThread_ = std::thread(&SchemaAudioStack::runFeedback, this);
        } catch (...) {
            mpc::log("Schema Audio Stack feedback thread could not start");
        }
    }

    ~SchemaAudioStack() override
    {
        stopped_.store(true, std::memory_order_relaxed);
        if (feedbackThread_.joinable()) feedbackThread_.join();
    }

    void prepare(double rate, int) override
    {
        for (auto& voice : voices_) voice.prepare(rate);
        allocator_.reset();
        macroSlew_ = static_cast<float>(1. - std::exp(-1. / (rate * .015)));
        releaseStep_ = static_cast<float>(1.0 / (rate * .008));
        feedbackReady_.store(true, std::memory_order_release);
    }

    void reset() override
    {
        allocator_.reset();
        controls_.fill({});
        for (int i = 0; i < MacroCount; ++i) {
            smoothMacro_[i] = get(MacroFirst + i);
            heardMacro_[i].store(smoothMacro_[i], std::memory_order_relaxed);
        }
        level_ = mpc::dsp::dbToGain(get(Level));
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const bool diagnostics = getBool(Diagnostics);
        const auto started = diagnostics ? Timing::Clock::now() : Timing::Clock::time_point{};
        const bool playing = ctx.transport.playing || ctx.transport.recording;
        const bool wasPlaying = padPlaying_.exchange(playing, std::memory_order_release);
        if (playing && !wasPlaying) padEpoch_.fetch_add(1, std::memory_order_relaxed);
        const auto& program = mailbox_.receive();
        const bool hasMapping = std::any_of(program.steps.begin(), program.steps.begin() + program.count,
            [](const auto& step) { return step.mapped || step.node.kind == Kind::Macro; });
        const bool hasEnvelope = std::any_of(program.steps.begin(), program.steps.begin() + program.count,
            [](const auto& step) { return step.node.kind == Kind::Envelope; });
        const float level = mpc::dsp::dbToGain(get(Level));
        const float tempo = static_cast<float>(ctx.transport.bpm);
        const bool clock = ctx.transport.playing && ctx.transport.ppqValid && tempo > 0;
        const double beatStep = clock ? tempo / (60.0 * ctx.sampleRate) : 0;
        const bool monitor = getBool(Live);
        const unsigned probeConfig = scopeProbe_.load(std::memory_order_relaxed);
        const int probe = static_cast<int>(probeConfig & 31) - 1;
        const int token = static_cast<int>(probeConfig >> 6);
        const bool controlScope = (probeConfig & 32) != 0;
        const double span = controlScope ? .8 : .010;
        scope_.begin(token, static_cast<float>(ctx.sampleRate * span / ScopeColumns));
        std::array<float, Capacity> peaks{};
        std::array<float, MacroCount> targets{};
        if (hasMapping)
            for (int i = 0; i < MacroCount; ++i) targets[i] = get(MacroFirst + i);
        std::array<float, ExportCount> exportPeak{};
        std::array<double, ExportCount> exportSquares{};
        int event = 0;
        for (int frame = 0; frame < ctx.numFrames; ++frame) {
            if (hasMapping)
                for (int i = 0; i < MacroCount; ++i)
                    smoothMacro_[i] += (targets[i] - smoothMacro_[i]) * macroSlew_;
            bool refresh = frame % 32 == 0;
            while (event < ctx.numMidiEvents && ctx.midi[event].sampleOffset <= frame) {
                const auto& midi = ctx.midi[event++];
                const int pad = stackPadIndex(midi.note());
                if (!playing && getBool(PadEdit) && pad >= 0 && midi.isNoteOn()) {
                    padQueue_.push(static_cast<unsigned>(pad), padEpoch_.load(std::memory_order_relaxed));
                } else {
                    handleMidi(midi);
                }
                refresh = true;
            }
            float mixed = 0.f, probeSum = 0.f;
            std::array<float, ExportCount> exportSum{};
            unsigned exportVoices = 0;
            int probeVoices = 0;
            for (int slot = 0; slot < VoiceCount; ++slot) {
                if (!allocator_.isActive(slot)) continue;
                auto& voice = voices_[slot];
                const auto& note = allocator_.slot(slot);
                const auto& control = controls_[note.note / 128];
                if (refresh) voice.pitch = 440.f * mpc::dsp::semitonesToRatio(
                    static_cast<float>(note.note % 128 - 69) + control.bend * 2.f);
                const SampleContext sample{voice.pitch, voice.velocity, control.pressure, tempo,
                    control.cc.data(), clock ? ctx.transport.ppqPos + frame * beatStep : -1.0, smoothMacro_.data()};
                if (voice.releasing) {
                    voice.releaseFrames++;
                    if (!hasEnvelope)
                        voice.ramp = std::max(0.f, voice.ramp - releaseStep_);
                    if (voice.ramp <= 0 || voice.releaseFrames > ctx.sampleRate * 1.51) {
                        allocator_.voiceFinished(slot);
                        continue;
                    }
                }
                float tapped = 0.f;
                mixed += voice.runtime.render(program, sample, monitor ? peaks.data() : nullptr, refresh, frame == 0,
                                              probe, probe >= 0 ? &tapped : nullptr,
                                              program.exports ? exportSum.data() : nullptr) *
                    voice.ramp * voice.velocity;
                probeSum += tapped;
                if (controlScope) ++probeVoices;
                if (program.controlExports) ++exportVoices;
            }
            for (unsigned active = program.exports; active != 0; active &= active - 1) {
                const unsigned slot = static_cast<unsigned>(__builtin_ctz(active));
                if (program.macroExports[slot]) {
                    const auto& selector = program.macroExportSelectors[slot];
                    const int lane = selector.lane ? static_cast<int>(std::round(selector.map(smoothMacro_[selector.lane - 1])))
                                                   : static_cast<int>(program.macroExports[slot]);
                    exportSum[slot] = smoothMacro_[lane - 1];
                }
                else if (program.controlExports & (1u << slot))
                    exportSum[slot] /= std::max(1u, exportVoices);
                const float amplitude = std::min(1.f, std::abs(exportSum[slot]));
                exportPeak[slot] = std::max(exportPeak[slot], amplitude);
                exportSquares[slot] += amplitude * amplitude;
            }
            if (probe >= 0)
                scope_.sample(controlScope && probeVoices ? probeSum / probeVoices : probeSum);
            level_ += (level - level_) * .005f;
            const float output = mixed * level_ * .30f;
            for (int channel = 0; channel < ctx.numOutputs; ++channel)
                if (ctx.outputs[channel]) ctx.outputs[channel][frame] = output / (1.f + std::abs(output));
        }
        if (program.exports || hadExports_) {
            for (unsigned slot = 0; slot < ExportCount; ++slot) {
                uint32_t packed = 0;
                if (program.exports & (1u << slot)) {
                    const auto peak = static_cast<uint32_t>(exportPeak[slot] * 32767.f + .5f);
                    const auto rms = static_cast<uint32_t>(std::sqrt(exportSquares[slot] / std::max(1, ctx.numFrames)) * 32767. + .5);
                    packed = (1u << 30) | (rms << 15) | peak;
                }
                exportFrame_[slot].store(packed, std::memory_order_relaxed);
            }
            exportSequence_.fetch_add(1, std::memory_order_release);
        }
        hadExports_ = program.exports != 0;
        if (hasMapping)
            for (int i = 0; i < MacroCount; ++i)
                heardMacro_[i].store(smoothMacro_[i], std::memory_order_relaxed);
        if (monitor) for (int i = 0; i < Capacity; ++i) {
            const int incoming = std::clamp(static_cast<int>(peaks[i] * 1600.f), 0, 1600);
            int current = meterPeak_[i].load(std::memory_order_relaxed);
            while (incoming > current && !meterPeak_[i].compare_exchange_weak(current, incoming, std::memory_order_relaxed)) {}
        }
        if (diagnostics)
            audioTiming_.observe(Timing::elapsed(started), ctx.sampleRate > 0 ?
                static_cast<uint32_t>(1e6 * ctx.numFrames / ctx.sampleRate) : 0);
    }

    void parameterChanged(int index, float value) override
    {
        if (propertyEchoOwner_ == this && propertyEchoIndex_ == index) return;
        if (index == PadEdit) {
            padEpoch_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (index == Field || index == Value || index == NextField || index == PreviousField ||
            (index == SlotDial && getBool(MacroMappingMode))) {
            changeProperty(index, value);
            return;
        }
        if (index == ExportSlot || (index >= ExportSelectFirst && index < ExportStateFirst)) {
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            if (!publishing_ && !getBool(MacroMappingMode) && edit_ == Edit::None && std::isfinite(value) &&
                (index == ExportSlot || value >= .5f)) {
                publishing_ = true;
                const unsigned slot = index == ExportSlot ? static_cast<unsigned>(value) : index - ExportSelectFirst;
                if (graph_.setExport(selected_, slot)) {
                    branchUndo_.reset();
                    mailbox_.publish(graph_.compile());
                    show(CanUndoBranch, 0);
                }
                if (index != ExportSlot) show(index, 0);
                refreshExport();
                publishing_ = false;
            }
            return;
        }
        if ((index >= ZoomOut && index <= FoldBranch) || (index >= CompactHitFirst && index < CompactSpanFirst) ||
            index == UndoBranch) {
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            if (!publishing_ && value >= .5f) {
                publishing_ = true;
                if (index == ZoomOut || index == ZoomIn) {
                    show(Zoom, std::clamp(getInt(Zoom) + (index == ZoomOut ? 1 : -1), 0, 2));
                    followSelection();
                } else {
                    action(index);
                }
                show(index, 0);
                refreshPanel();
                publishing_ = false;
            }
            return;
        }
        if (index >= MacroFirst) {
            if (index == MacroChoice) {
                const std::lock_guard<std::recursive_mutex> lock(editor_);
                if (!publishing_ && !getBool(MacroMappingMode) && value >= .5f &&
                    edit_ != Edit::None && edit_ != Edit::Remove) {
                    publishing_ = true;
                    action(index);
                    show(index, 0);
                    refreshPanel();
                    publishing_ = false;
                }
            }
            if (index == MacroMappingOpen || (index >= MacroMappingApply && index <= MacroMappingCancel)) {
                const std::lock_guard<std::recursive_mutex> lock(editor_);
                if (!publishing_ && value >= .5f) {
                    publishing_ = true;
                    runMacroMapping(index);
                    show(index, 0);
                    refreshPanel();
                    publishing_ = false;
                }
            }
            return;
        }
        const bool overviewHit = index >= OverviewHitFirst && index < OverviewSpanFirst;
        if (index == Level || (index >= CatalogMode && index < Left) ||
            (index >= SpanFirst && index < CreateTab) || (index >= PropertyCount && index < Zoom) ||
            (index >= ScopeKind && !overviewHit && index != SlotDial && index != NextSlot))
            return;
        const std::lock_guard<std::recursive_mutex> lock(editor_);
        if (publishing_ || !std::isfinite(value) || getBool(MacroMappingMode)) return;
        publishing_ = true;
        if (index == Zoom) {
            followSelection();
        } else if (index == SlotDial) {
            if (edit_ == Edit::None && slotLimit_ > 0) {
                slotDial_.move(static_cast<int>(value));
                const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                const int step = slotDial_.take(now);
                if (step) {
                    slot_ = stackStep(slot_, slotLimit_, step);
                    slotDial_.recenter();
                    show(SlotDial, StackDial::Center);
                }
            }
        } else if (index == Block || index == Scroll || index == Category) {
            adjust(index, value);
        } else if (index != Live && index != ScopeEnabled && value >= .5f) {
            action(index);
            show(index, 0);
        }
        refreshPanel();
        publishing_ = false;
    }

    bool formatValue(int index, float value, std::string& result) override
    {
        if (index >= MacroTargetsFirst && index < MacroTargetsFirst + MacroCount) {
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            const int lane = index - MacroTargetsFirst + 1;
            int count = 0;
            for (const auto& node : graph_.nodes) {
                const auto& type = definition(node.kind);
                for (int field = 0; field < type.count; ++field) {
                    if (node.macro[field].lane != lane) continue;
                    if (++count == 1)
                        result = std::string(type.name) + " " + type.properties[field].name;
                }
            }
            if (count == 0) result = "No assignments";
            if (count > 1) result += " +" + std::to_string(count - 1);
            return true;
        }
        if (index == ExportSlot) {
            result = value == 0 ? "Export off" : "Export " + std::to_string(static_cast<int>(value));
            return true;
        }
        if (index == MacroMappingOpen) {
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            const auto lane = graph_.contains(selected_) ? graph_.nodes[selected_].macro[field_].lane : 0;
            result = lane == 0 ? "Assign macro" : "Edit Macro " + std::to_string(lane);
            return true;
        }
        const bool mapping = getBool(MacroMappingMode);
        if (index == MacroMappingLane || (index == Field && mapping)) {
            result = "Macro " + std::to_string(index == Field ? getInt(MacroMappingLane) : static_cast<int>(value));
            return true;
        }
        if (index == MacroMappingA || index == MacroMappingB ||
            (mapping && (index == Value || index == SlotDial))) {
            if (index == SlotDial) value = get(MacroMappingB);
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            char text[32]{};
            if (graph_.contains(selected_) && field_ < definition(graph_.nodes[selected_].kind).count) {
                const auto& property = definition(graph_.nodes[selected_].kind).properties[field_];
                if (choiceCount(graph_.nodes[selected_].kind, field_)) {
                    auto node = graph_.nodes[selected_];
                    node.value[field_] = property.decode(value);
                    result = propertyText(node, field_);
                    return true;
                }
                std::snprintf(text, sizeof(text), property.stepped ? "%.0f" : "%.3f", double(property.decode(value)));
            }
            result = text;
            return true;
        }
        if (index >= EnumLabelFirst && index < ExportSelectFirst) {
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            result.clear();
            if (graph_.contains(selected_)) {
                auto node = graph_.nodes[selected_];
                const auto& type = definition(node.kind);
                const int option = index - EnumLabelFirst;
                if (field_ < type.count && option < choiceCount(node.kind, field_)) {
                    node.value[field_] = type.properties[field_].minimum + option;
                    result = propertyText(node, field_);
                }
            }
            return true;
        }
        const bool card = index >= CellFirst && index < SpanFirst;
        const bool overviewCard = index >= OverviewHitFirst && index < OverviewSpanFirst;
        const bool compactCard = index >= CompactHitFirst && index < CompactSpanFirst;
        const bool cardValue = index >= CardValueFirst && index < SeamFirst;
        const bool propertyLabel = index >= PropertyLabelFirst && index < CardValueFirst;
        if (!(index == SelectedName || index == FieldName || index == FieldValue || index == Status ||
              index == Editing || index == SlotPosition || index == SlotDial ||
              card || overviewCard || compactCard || cardValue || propertyLabel)) return false;
        const std::lock_guard<std::recursive_mutex> lock(editor_);
        if (card || overviewCard || compactCard) {
            const int node = visible_[index - (card ? CellFirst : compactCard ? CompactHitFirst : OverviewHitFirst)];
            result = graph_.contains(node) ? definition(graph_.nodes[node].kind).name : "";
        } else if (cardValue) {
            const int offset = index - CardValueFirst;
            const int node = visible_[offset / 3];
            const int field = offset % 3;
            result = graph_.contains(node) && field < definition(graph_.nodes[node].kind).count
                ? displayedProperty(graph_.nodes[node], field) : "";
        } else if (propertyLabel) {
            const int field = index - PropertyLabelFirst;
            const auto& type = definition(selected_ < 0 ? Kind::Empty : graph_.nodes[selected_].kind);
            result = field < type.count ? type.properties[field].name : "";
        } else if (index == SlotPosition || index == SlotDial) {
            result = !slotLimit_ ? "First input" : slot_ == slotLimit_ ? "After inputs" :
                     "Before input " + std::to_string(slot_ + 1);
        } else if (index == Status) {
            switch (message_) {
            case Message::None: result.clear(); break;
            case Message::Full: result = "Stack is full (16 blocks)"; break;
            case Message::Incompatible: result = "This block cannot take that input"; break;
            case Message::MoveReady: result = "Q1 parent  ·  Q4 input seam"; break;
            }
        } else if (index == Editing) {
            result = std::array{"", "Add input", "Insert below", "Exchange block", "Delete block?"}[static_cast<int>(edit_)];
        } else if (graph_.contains(selected_)) {
            const auto& node = graph_.nodes[selected_];
            const auto& type = definition(node.kind);
            if (index == SelectedName) result = type.name;
            else if (type.count > 0) {
                result = index == FieldName ? type.properties[field_].name : displayedProperty(node, field_);
            }
            else result.clear();
        } else {
            result = index == SelectedName ? "Empty stack" : "";
        }
        return true;
    }

    void saveExtraState(std::vector<uint8_t>& result) override
    {
        const std::lock_guard<std::recursive_mutex> lock(editor_);
        result = graph_.encode();
    }

    void loadExtraState(const uint8_t* bytes, size_t size) override
    {
        const std::lock_guard<std::recursive_mutex> lock(editor_);
        if (!graph_.decode(bytes, size)) return;
        folded_.fill(0);
        show(MacroMappingMode, 0);
        show(PadEdit, 0);
        show(Diagnostics, 0);
        padEpoch_.fetch_add(1, std::memory_order_relaxed);
        clearUndo_ = {};
        edit_ = Edit::None;
        marked_ = -1;
        branchUndo_.reset();
        message_ = Message::None;
        offsetX_ = offsetY_ = 0;
        slotOwner_ = -2;
        commit();
    }

#ifdef SCHEMA_AUDIO_BENCH
    void publishBenchmarkProgram(const Program& program) { mailbox_.publish(program); }
#endif

private:
    struct Channel {
        float bend = 0, pressure = 0;
        bool sustain = false;
        std::array<float, 120> cc{};
    };
    struct Voice {
        Runtime runtime;
        float pitch = 440, velocity = 0, ramp = 1;
        int releaseFrames = 0;
        bool releasing = false;
        void prepare(double rate) { runtime.prepare(rate); }
    };
    struct Tile { int x = 0, row = 0, width = 0; };
    struct View {
        int columns, rows, cells, hit, span, body, studs, socket, clip, activity, masks, sockets;
    };

    View view() const
    {
        if (getInt(Zoom) == 2)
            return {CompactColumns, CompactRows, CompactCells, CompactHitFirst, CompactSpanFirst, CompactBodyFirst,
                    CompactStudFirst, CompactSocketFirst, CompactClipFirst, CompactActivityFirst,
                    CompactStudMaskCount, CompactSocketCount};
        if (getInt(Zoom) == 1)
            return {OverviewColumns, OverviewRows, OverviewCells, OverviewHitFirst, OverviewSpanFirst,
                    OverviewStyleFirst, OverviewStudFirst, OverviewSocketFirst, OverviewClipFirst,
                    OverviewActivityFirst, OverviewStudMaskCount, OverviewSocketCount};
        return {Columns, Rows, Cells, CellFirst, SpanFirst, StyleFirst, StudFirst, SocketFirst, ClipFirst,
                DetailActivityFirst, StudMaskCount, SocketCount};
    }

    void addGridParams(const char* label, int count, int maximum)
    {
        for (int i = 0; i < count; ++i) {
            const auto name = std::string(label) + " " + std::to_string(i);
            auto parameter = mpc::intParam(name.c_str(), name.c_str(), 0, maximum, 0);
            parameter.automatable = false;
            addParam(parameter);
        }
    }

    static mpc::PluginInfo infoForStack()
    {
        mpc::PluginInfo info;
        info.name = "Schéma Audio Stack";
        info.vendor = "Schema Lab";
        info.uniqueId = MPC_FOURCC('S', 'c', 'A', 'g');
        info.isInstrument = true;
        info.numInputs = 0;
        info.numOutputs = 2;
        info.version = 113;
        return info;
    }

    void addFlag(const char* name)
    {
        addParam(mpc::intParam(name, name, 0, 1, 0));
    }

    void release(int slot)
    {
        auto& voice = voices_[slot];
        if (voice.releasing) return;
        voice.releasing = true;
        voice.runtime.release();
    }

    void handleMidi(const mpc::MidiEvent& event)
    {
        const int channel = event.channel();
        auto& control = controls_[channel];
        const int note = channel * 128 + event.note();
        if (event.isNoteOn()) {
            auto& voice = voices_[allocator_.noteOn(note, event.velocity())];
            voice.runtime.start();
            voice.velocity = event.velocity() / 127.f;
            voice.releasing = false;
            voice.releaseFrames = 0;
            voice.ramp = 1.f;
        } else if (event.isNoteOff()) {
            const int slot = allocator_.noteOff(note);
            if (slot >= 0 && !control.sustain) release(slot);
        } else if (event.isAllNotesOff()) {
            for (int slot = 0; slot < VoiceCount; ++slot) {
                const auto& current = allocator_.slot(slot);
                if (!current.active || current.note / 128 != channel) continue;
                if (event.controller() == 120) allocator_.voiceFinished(slot);
                else {
                    if (current.held) allocator_.noteOff(current.note);
                    release(slot);
                }
            }
        } else if (event.isController()) {
            const int cc = event.controller();
            if (cc < 120) control.cc[cc] = event.controllerValue() / 127.f;
            if (cc == 64) {
                control.sustain = event.controllerValue() >= 64;
                if (!control.sustain) {
                    for (int slot = 0; slot < VoiceCount; ++slot) {
                        const auto& current = allocator_.slot(slot);
                        if (current.active && !current.held && current.note / 128 == channel) release(slot);
                    }
                }
            }
        } else if (event.isAftertouch()) {
            control.pressure = event.data[1] / 127.f;
        } else if (event.isPitchBend()) {
            control.bend = event.pitchBend() / 8192.f;
        }
    }

    bool folded(int index) const
    {
        return graph_.contains(index) && folded_[index] == graph_.nodes[index].generation;
    }

    int layout(int index, int x, int depth, int& deepest)
    {
        deepest = std::max(depth, deepest);
        order_[count_++] = index;
        std::array<int, 4> inputs{};
        const int count = folded(index) ? 0 : graph_.children(index, inputs);
        int width = 0;
        for (int i = 0; i < count; ++i) width += layout(inputs[i], x + width, depth + 1, deepest);
        tiles_[index] = {x, depth, std::max(1, width)};
        return tiles_[index].width;
    }

    void commit(bool follow = true, bool graphChanged = true)
    {
        if (graphChanged) {
            branchUndo_.reset();
            mailbox_.publish(graph_.compile());
            refreshMacroTargets();
        }
        count_ = 0;
        int deepest = 0;
        columns_ = graph_.root >= 0 ? layout(graph_.root, 0, 0, deepest) : 1;
        rows_ = deepest + 1;
        for (int i = 0; i < count_; ++i) tiles_[order_[i]].row = deepest - tiles_[order_[i]].row;
        if (!graph_.contains(selected_)) selected_ = graph_.root;
        if (follow) followSelection();
        const bool updating = publishing_;
        publishing_ = true;
        centerSelection();
        refreshPanel();
        publishing_ = updating;
    }

    void followSelection()
    {
        if (selected_ < 0) return;
        const auto viewport = view();
        const auto& tile = tiles_[selected_];
        if (tile.x + tile.width <= offsetX_ || tile.x >= offsetX_ + viewport.columns) offsetX_ = tile.x;
        if (tile.row < offsetY_) offsetY_ = tile.row;
        if (tile.row >= offsetY_ + viewport.rows) offsetY_ = tile.row - viewport.rows + 1;
    }

    static int zone(float value, int count)
    {
        return stackZoneAt(value, count);
    }

    void show(int index, float value)
    {
        if (std::abs(get(index) - value) <= .00001f) return;
        set(index, value);
        announceProperty(index);
    }

    struct PropertyNotices {
        const SchemaAudioStack* owner;
        std::array<int, 32> handles{};
        size_t count = 0;
    };
    static inline thread_local PropertyNotices* propertyNotices_ = nullptr;
    static inline thread_local const SchemaAudioStack* propertyEchoOwner_ = nullptr;
    static inline thread_local int propertyEchoIndex_ = -1;

    void announceProperty(int index)
    {
        auto* notices = propertyNotices_;
        if (!notices || notices->owner != this) {
            notifyHostParameterChanged(index);
            return;
        }
        const auto end = notices->handles.begin() + notices->count;
        if (notices->count < notices->handles.size() && std::find(notices->handles.begin(), end, index) == end)
            notices->handles[notices->count++] = index;
    }

    void sendPropertyNotices(const PropertyNotices& notices)
    {
        const auto* owner = propertyEchoOwner_;
        const int oldIndex = propertyEchoIndex_;
        propertyEchoOwner_ = this;
        for (size_t i = 0; i < notices.count; ++i) {
            propertyEchoIndex_ = notices.handles[i];
            notifyHostParameterChanged(propertyEchoIndex_);
        }
        propertyEchoOwner_ = owner;
        propertyEchoIndex_ = oldIndex;
    }

    void centerSelection()
    {
        for (int i = 0; i < count_; ++i)
            if (order_[i] == selected_) show(Block, (i + .5f) / count_);
        const int fields = selected_ < 0 ? 0 : definition(graph_.nodes[selected_].kind).count;
        field_ = std::clamp(field_, 0, std::max(0, fields - 1));
        show(Field, fields ? (field_ + .5f) / fields : .5f);
        positionValue();
    }

    void positionValue()
    {
        if (selected_ < 0) return;
        const auto& node = graph_.nodes[selected_];
        const auto& type = definition(node.kind);
        if (type.count == 0) return;
        const auto& p = type.properties[field_];
        const int choices = choiceCount(node.kind, field_);
        show(Value, choices ? (node.value[field_] - p.minimum + .5f) / choices :
                              (node.value[field_] - p.minimum) / (p.maximum - p.minimum));
    }

    void select(int index, bool center)
    {
        if (selected_ == index || !graph_.contains(index)) return;
        selected_ = index;
        field_ = 0;
        followSelection();
        if (center) centerSelection();
        else {
            const int fields = definition(graph_.nodes[selected_].kind).count;
            show(Field, fields ? .5f / fields : .5f);
            positionValue();
        }
    }

    std::string displayedProperty(const Node& node, int field) const
    {
        const auto& mapping = node.macro[field];
        if (mapping.lane == 0) return propertyText(node, field);
        auto effective = node;
        effective.value[field] = definition(node.kind).properties[field].quantize(
            mapping.map(heardMacro_[mapping.lane - 1].load(std::memory_order_relaxed)));
        return propertyText(effective, field);
    }

    void refreshMacroTargets()
    {
        for (int lane = 0; lane < MacroCount; ++lane)
            notifyHostParameterChanged(MacroTargetsFirst + lane);
    }

    void runMacroMapping(int control)
    {
        if (!graph_.contains(selected_) || edit_ != Edit::None) return;
        auto& node = graph_.nodes[selected_];
        const auto& type = definition(node.kind);
        if (field_ >= type.count) return;
        const auto& property = type.properties[field_];
        auto& mapping = node.macro[field_];
        const auto normalize = [&](float value) {
            return (value - property.minimum) / (property.maximum - property.minimum);
        };

        if (control == MacroMappingOpen) {
            show(MacroMappingLane, mapping.lane == 0 ? 1 : mapping.lane);
            show(MacroMappingA, mapping.lane == 0 ? 0 : normalize(mapping.start));
            show(MacroMappingB, mapping.lane == 0 ? 1 : normalize(mapping.end));
            show(MacroMappingError, 0);
            show(MacroMappingMode, 1);
            show(Field, (getInt(MacroMappingLane) - .5f) / MacroCount);
            show(Value, get(MacroMappingA));
            slotDial_.clear();
            show(SlotDial, StackDial::Center);
            return;
        }
        if (!getBool(MacroMappingMode)) return;
        if (control == MacroMappingCancel) {
            closeMacroMapping();
            return;
        }

        bool changed = false;
        if (control == MacroMappingApply) {
            const auto lane = static_cast<uint8_t>(getInt(MacroMappingLane));
            changed = graph_.setMacroMapping(selected_, field_,
                {lane, property.decode(get(MacroMappingA)), property.decode(get(MacroMappingB))});
            if (changed) clearUndo_ = {};
        } else if (control == MacroMappingClear && mapping.lane != 0) {
            clearUndo_ = {selected_, field_, node.generation, node.value[field_], mapping};
            changed = graph_.clearMacroMapping(selected_, field_,
                heardMacro_[mapping.lane - 1].load(std::memory_order_relaxed));
        } else if (control == MacroMappingUndo && canUndoMapping()) {
            changed = graph_.setMacroMapping(selected_, field_, clearUndo_.mapping);
            if (changed) {
                node.value[field_] = clearUndo_.manual;
                clearUndo_ = {};
            }
        }
        show(MacroMappingError, !changed);
        if (changed) {
            branchUndo_.reset();
            closeMacroMapping();
            mailbox_.publish(graph_.compile());
            refreshMacroTargets();
        }
    }

    void closeMacroMapping()
    {
        show(MacroMappingMode, 0);
        const int count = definition(graph_.nodes[selected_].kind).count;
        show(Field, (field_ + .5f) / count);
        positionValue();
        slotDial_.clear();
        show(SlotDial, StackDial::Center);
    }

    bool canUndoMapping() const
    {
        return graph_.contains(selected_) && clearUndo_.node == selected_ && clearUndo_.field == field_ &&
               clearUndo_.generation == graph_.nodes[selected_].generation;
    }

    void changeProperty(int index, float value)
    {
        if (!std::isfinite(value) || ((index == NextField || index == PreviousField) && value < .5f)) return;
        const bool diagnostics = getBool(Diagnostics);
        const auto started = diagnostics ? Timing::Clock::now() : Timing::Clock::time_point{};
        PropertyNotices notices{this};
        {
            const std::lock_guard<std::recursive_mutex> lock(editor_);
            if (publishing_ || edit_ != Edit::None || !graph_.contains(selected_)) return;
            auto* earlier = propertyNotices_;
            propertyNotices_ = &notices;
            publishing_ = true;
            const int previous = field_;
            const bool mapping = getBool(MacroMappingMode);
            if (mapping) {
                if (index == Field) show(MacroMappingLane, 1 + stackZoneAt(value, MacroCount));
                if (index == Value) show(MacroMappingA, value);
                if (index == SlotDial) {
                    slotDial_.move(static_cast<int>(value));
                    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count();
                    const int step = slotDial_.take(now, 38);
                    if (step) {
                        const int choices = choiceCount(graph_.nodes[selected_].kind, field_);
                        const float increments = choices > 1 ? choices - 1.f : 50.f;
                        show(MacroMappingB, std::clamp(get(MacroMappingB) + step / increments, 0.f, 1.f));
                        slotDial_.recenter();
                        show(SlotDial, StackDial::Center);
                    }
                }
            } else if (index == NextField || index == PreviousField) {
                const int count = definition(graph_.nodes[selected_].kind).count;
                field_ = std::clamp(field_ + (index == NextField ? 1 : -1), 0, std::max(0, count - 1));
                show(Field, count ? (field_ + .5f) / count : .5f);
                positionValue();
                show(index, 0);
            } else if (index == Field || index == Value) {
                adjust(index, value);
            }
            if (!mapping) refreshProperty(field_ != previous);
            if (!mapping && index == Value && view().columns == Columns && field_ < 3) {
                const auto found = std::find(visible_.begin(), visible_.begin() + Cells, selected_);
                if (found != visible_.begin() + Cells)
                    announceProperty(CardValueFirst + static_cast<int>(found - visible_.begin()) * 3 + field_);
                show(CanUndoBranch, branchUndo_.has_value() && marked_ < 0);
            }
            publishing_ = false;
            propertyNotices_ = earlier;
        }
        // The host may query a display string on another thread during this call.
        // Publish only after giving that reader access to the editor state.
        sendPropertyNotices(notices);
        if (diagnostics) uiTiming_.observe(Timing::elapsed(started), 16000);
    }

    void refreshExport()
    {
        const auto selectedSlot = graph_.contains(selected_) ? graph_.nodes[selected_].exportSlot : 0;
        show(ExportSlot, selectedSlot);
        std::array<int, ExportCount + 1> states{};
        for (const auto& node : graph_.nodes)
            if (node.exportSlot) states[node.exportSlot] = 2;
        states[selectedSlot] = 1;
        for (int slot = 0; slot <= ExportCount; ++slot) show(ExportStateFirst + slot, states[slot]);
        for (int cell = 0; cell < view().cells; ++cell) {
            const int node = visible_[cell];
            show(CardExportFirst + cell, graph_.contains(node) ? graph_.nodes[node].exportSlot : 0);
        }
    }

    void refreshProperty(bool selectionChanged)
    {
        const auto& node = graph_.nodes[std::max(0, selected_)];
        const auto& type = definition(selected_ < 0 ? Kind::Empty : node.kind);
        const bool hasField = field_ < type.count;
        const auto& mapping = node.macro[field_];
        const bool mapped = hasField && mapping.lane != 0;
        show(MacroMappingState, mapped ? 2 : hasField ? 1 : 0);
        show(MacroMappingCanUndo, canUndoMapping());
        if (selectionChanged) announceProperty(MacroMappingOpen);
        show(PropertyCursor, std::round(get(Field) * 208.f));
        const int choices = hasField ? choiceCount(node.kind, field_) : 0;
        show(EnumCount, choices);
        show(EnumVisible, choices != 0);
        if (choices) {
            const float unit = mapped
                ? (type.properties[field_].quantize(mapping.map(heardMacro_[mapping.lane - 1].load(std::memory_order_relaxed)))
                    - type.properties[field_].minimum + .5f) / choices : get(Value);
            show(EnumCursor, std::round(unit * 208.f));
            if (selectionChanged)
                for (int choice = 0; choice < choices; ++choice) announceProperty(EnumLabelFirst + choice);
        }
        if (selectionChanged) announceProperty(FieldName);
        announceProperty(FieldValue);
    }

    void adjust(int index, float value)
    {
        if (index == Scroll) offsetY_ = zone(value, std::max(1, rows_ - view().rows + 1));
        if (index == Category) show(CatalogCategory, value);
        if (edit_ != Edit::None || count_ == 0) return;
        if (index == Block) select(order_[zone(value, count_)], false);
        auto& node = graph_.nodes[selected_];
        const auto& type = definition(node.kind);
        if (index == Field) {
            const int next = zone(value, type.count);
            if (field_ != next) {
                field_ = next;
                positionValue();
            }
        }
        if (index == Value && type.count && node.macro[field_].lane == 0) {
            branchUndo_.reset();
            if (canUndoMapping()) clearUndo_ = {};
            const auto& property = type.properties[field_];
            const int choices = choiceCount(node.kind, field_);
            node.value[field_] = choices ? property.minimum + stackZoneAt(value, choices) : property.decode(value);
            mailbox_.publish(graph_.compile());
        }
    }

    void action(int index)
    {
        if (index == Cancel) {
            edit_ = Edit::None;
            marked_ = -1;
            message_ = Message::None;
        } else if (index >= CreateTab && index <= CombineTab) {
            show(Category, static_cast<float>(index - CreateTab));
            show(CatalogCategory, get(Category));
        } else if (index == MacroChoice || (index >= ChoiceFirst && index < ChoiceEnd)) {
            if (edit_ != Edit::None && edit_ != Edit::Remove)
                choose(index == MacroChoice ? Kind::Macro : static_cast<Kind>(index - ChoiceFirst + 1));
        } else if (index == Remove) {
            if (edit_ == Edit::Remove) {
                if (graph_.erase(selected_)) {
                    marked_ = -1;
                    edit_ = Edit::None;
                    field_ = 0;
                    commit();
                }
            } else if (selected_ >= 0) edit_ = Edit::Remove;
        } else if (edit_ == Edit::None) {
            const auto viewport = view();
            if (index == UndoBranch && branchUndo_ && marked_ < 0) {
                graph_ = branchUndo_->graph;
                selected_ = branchUndo_->source;
                message_ = Message::None;
                commit();
            } else if (index == FoldBranch && graph_.contains(selected_)) {
                std::array<int, 4> children{};
                if (graph_.children(selected_, children) > 0) {
                    folded_[selected_] = folded(selected_) ? 0 : graph_.nodes[selected_].generation;
                    commit(true, false);
                }
            } else if (index >= viewport.hit && index < viewport.hit + viewport.cells)
                select(visible_[index - viewport.hit], true);
            else if ((index == Previous || index == Next) && count_) {
                int at = 0;
                while (at + 1 < count_ && order_[at] != selected_) ++at;
                select(order_[std::clamp(at + (index == Next ? 1 : -1), 0, count_ - 1)], true);
            } else if ((index == PreviousField || index == NextField) && selected_ >= 0) {
                const int count = definition(graph_.nodes[selected_].kind).count;
                field_ = std::clamp(field_ + (index == NextField ? 1 : -1), 0, std::max(0, count - 1));
                centerSelection();
            } else if (index == NextSlot) {
                slot_ = (slot_ + 1) % (slotLimit_ + 1);
            } else if (index == AddInput || (selected_ >= 0 && (index == Wrap || index == Exchange))) {
                edit_ = index == AddInput ? Edit::Add : index == Wrap ? Edit::Wrap : Edit::Exchange;
                show(Category, index == Wrap ? 1.f : 0.f);
                show(CatalogCategory, get(Category));
                message_ = Message::None;
            } else if (index == Mark && selected_ >= 0 && selected_ != graph_.root) {
                marked_ = selected_;
                message_ = Message::MoveReady;
            } else if (index == Paste && marked_ >= 0) {
                const BranchUndo previous{graph_, marked_};
                const bool hidden = folded(selected_);
                const int previousParent = graph_.nodes[marked_].parent;
                const int previousSlot = graph_.nodes[marked_].slot;
                if (graph_.move(marked_, selected_, hidden ? slotLimit_ : slot_)) {
                    const bool moved = graph_.nodes[marked_].parent != previousParent ||
                                       graph_.nodes[marked_].slot != previousSlot;
                    if (!hidden) selected_ = marked_;
                    marked_ = -1;
                    message_ = Message::None;
                    commit(true, moved);
                    if (moved) branchUndo_ = previous;
                } else message_ = Message::Incompatible;
            } else if (index == Left) --offsetX_;
            else if (index == Right) ++offsetX_;
            else if (index == Up) --offsetY_;
            else if (index == Down) ++offsetY_;
        }
    }

    void choose(Kind kind)
    {
        int result = -1;
        if (edit_ == Edit::Add) {
            result = graph_.add(selected_, kind, slot_);
            if (result >= 0 && selected_ >= 0) folded_[selected_] = 0;
        }
        else if (edit_ == Edit::Wrap) result = graph_.wrap(selected_, kind);
        else if (edit_ == Edit::Exchange && graph_.exchange(selected_, kind)) result = selected_;
        if (result < 0) {
            message_ = count_ == Capacity ? Message::Full : Message::Incompatible;
            return;
        }
        selected_ = result;
        field_ = 0;
        edit_ = Edit::None;
        message_ = Message::None;
        commit();
    }

    int inputMarker(const View& viewport, const std::array<int, 4>& inputs) const
    {
        const auto& tile = tiles_[selected_];
        const int row = tile.row - offsetY_;
        if (row < 0 || row >= viewport.rows || tile.x + tile.width <= offsetX_ ||
            tile.x >= offsetX_ + viewport.columns) return 0;
        const int gap = slotLimit_ == 0 ? 2 * tile.x + tile.width :
            2 * (slot_ == slotLimit_ ? tile.x + tile.width : tiles_[inputs[slot_]].x);
        const int relative = gap - 2 * offsetX_;
        const int edge = 2 * viewport.columns;
        const int position = relative < 0 ? edge + 1 : relative > edge ? edge + 2 : relative;
        return 1 + row * (edge + 3) + position;
    }

    void refreshPanel()
    {
        const auto viewport = view();
        visible_.fill(-1);
        offsetX_ = std::clamp(offsetX_, 0, std::max(0, columns_ - viewport.columns));
        offsetY_ = std::clamp(offsetY_, 0, std::max(0, rows_ - viewport.rows));
        std::array<int, CompactCells> spans{}, styles{}, studs{}, sockets{}, clips{}, seams{};
        for (int i = 0; i < count_; ++i) {
            const int index = order_[i];
            const auto& tile = tiles_[index];
            const int row = tile.row - offsetY_;
            const int left = std::max(tile.x, offsetX_), right = std::min(tile.x + tile.width, offsetX_ + viewport.columns);
            if (row < 0 || row >= viewport.rows || left >= right) continue;
            const int cell = row * viewport.columns + left - offsetX_;
            visible_[cell] = index;
            spans[cell] = right - left;
            styles[cell] = 2 * definition(graph_.nodes[index].kind).category + (index == selected_);
            clips[cell] = (left > tile.x ? 1 : 0) + (right < tile.x + tile.width ? 2 : 0);
            const int socket = 2 * (tile.x - left) + tile.width - 1;
            if (graph_.nodes[index].parent >= 0 && socket >= 0 && socket < spans[cell] * 2 - 1)
                sockets[cell] = socket + 1;
            if (index == selected_) seams[cell] = sockets[cell];
            std::array<int, 4> inputs{};
            const int count = folded(index) ? 0 : graph_.children(index, inputs);
            for (int child = 0; child < count; ++child) {
                const auto& input = tiles_[inputs[child]];
                const int stud = 2 * (input.x - left) + input.width - 1;
                if (stud >= 0 && stud < spans[cell] * 2 - 1) studs[cell] |= 1 << stud;
            }
        }
        for (int cell = 0; cell < viewport.cells; ++cell) {
            show(viewport.span + cell, static_cast<float>(spans[cell]));
            show(viewport.body + cell, static_cast<float>(styles[cell]));
            show(viewport.studs + cell, static_cast<float>((viewport.columns == CompactColumns ? 0 : styles[cell] * viewport.masks) + studFrame(studs[cell])));
            show(viewport.socket + cell, static_cast<float>(styles[cell] * viewport.sockets + sockets[cell]));
            show(viewport.clip + cell, static_cast<float>(clips[cell] ? 1 + (clips[cell] - 1) * 8 + styles[cell] : 0));
            notifyHostParameterChanged(viewport.hit + cell);
            if (viewport.columns == Columns) {
                show(SeamFirst + cell, static_cast<float>(seams[cell]));
                for (int field = 0; field < 3; ++field) notifyHostParameterChanged(CardValueFirst + cell * 3 + field);
            }
        }
        std::array<int, 4> children{};
        const int inputs = graph_.children(selected_, children);
        const auto& type = definition(selected_ < 0 ? Kind::Empty : graph_.nodes[selected_].kind);
        slotLimit_ = selected_ >= 0 ? inputs : 0;
        if (slotOwner_ != selected_) {
            slotOwner_ = selected_;
            slot_ = slotLimit_;
            slotDial_.clear();
            show(SlotDial, StackDial::Center);
        }
        slot_ = std::min(slot_, slotLimit_);
        const bool isFolded = folded(selected_);
        show(FoldState, inputs > 0 ? isFolded ? 2 : 1 : 0);
        show(HasSlots, type.inputs > 0 && !isFolded);
        show(InputMarker, selected_ >= 0 && type.inputs > 0 && !isFolded ? inputMarker(viewport, children) : 0);
        show(HasSelection, selected_ >= 0);
        show(HasField, type.count > 0);
        refreshExport();
        show(HasAdd, std::any_of(graph_.nodes.begin(), graph_.nodes.end(), [](const auto& node) { return node.kind == Kind::Empty; }) && (selected_ < 0 || inputs < type.inputs));
        show(HasRemove, selected_ >= 0 && inputs <= 1);
        show(CanMark, selected_ >= 0 && selected_ != graph_.root && marked_ < 0);
        show(CanPaste, marked_ >= 0);
        show(CanUndoBranch, branchUndo_.has_value() && marked_ < 0);
        show(MoreAbove, offsetY_ > 0);
        show(MoreBelow, offsetY_ + viewport.rows < rows_);
        show(MoreLeft, offsetX_ > 0);
        show(MoreRight, offsetX_ + viewport.columns < columns_);
        show(CatalogMode, static_cast<float>(edit_));
        show(PickerActive, edit_ == Edit::Add || edit_ == Edit::Wrap || edit_ == Edit::Exchange);
        show(PropertyCount, static_cast<float>(type.count));
        refreshProperty(true);
        updateProbe();
        for (int field = 0; field < 4; ++field) notifyHostParameterChanged(PropertyLabelFirst + field);
        for (int handle : {SelectedName, Status, Editing, SlotPosition, SlotDial})
            notifyHostParameterChanged(handle);
    }

    void updateProbe()
    {
        const bool enabled = getBool(Live) && getBool(ScopeEnabled) && selected_ >= 0 && edit_ == Edit::None;
        const auto& node = graph_.nodes[std::max(selected_, 0)];
        const bool slow = node.kind == Kind::Lfo || node.kind == Kind::Midi || node.kind == Kind::Macro;
        const unsigned selection = enabled ? static_cast<unsigned>(selected_ + 1) | (slow ? 32u : 0u) : 0;
        if (selection != (scopeProbe_.load(std::memory_order_relaxed) & 63u) || scopeGeneration_ != node.generation) {
            scopeGeneration_ = node.generation;
            scopeToken_ = scopeToken_ % 255 + 1;
            scopeProbe_.store(selection ? (scopeToken_ << 6) | selection : 0, std::memory_order_relaxed);
        }
        show(ScopeKind, enabled ? (slow ? 2.f : 1.f) : 0.f);
    }

    void runPadAction(int pad)
    {
        if (getBool(MacroMappingMode)) return;
        if (edit_ == Edit::Add || edit_ == Edit::Wrap || edit_ == Edit::Exchange) {
            if (pad >= 12 && pad < 15) {
                action(CreateTab + pad - 12);
            } else if (pad < 8) {
                const auto category = getInt(CatalogCategory);
                for (int candidate = 1; candidate <= BlockKinds; ++candidate) {
                    if (definition(static_cast<Kind>(candidate)).category != category) continue;
                    if (pad-- == 0) {
                        action(candidate == BlockKinds ? MacroChoice : ChoiceFirst + candidate - 1);
                        break;
                    }
                }
            }
        } else if (edit_ == Edit::None) {
            for (const int node : visible_) {
                if (node < 0) continue;
                if (pad-- == 0) {
                    select(node, true);
                    break;
                }
            }
        }
        refreshPanel();
    }

    void runFeedback()
    {
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        std::array<int, Capacity> held{};
        ScopePresentation presentation;
        unsigned lastProbe = 0;
        auto feedbackAt = Clock::now() + 50ms;
        auto scopeAt = feedbackAt;
        auto reportAt = feedbackAt + 1s;
#if defined(__linux__) && defined(__arm__)
        static_assert(ExportCount == GraphExportCount);
        static std::atomic<uint32_t> instance{};
        const uint64_t sender = (uint64_t(getpid()) << 32) | (++instance);
        const int bus = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, MeterBusName, sizeof(MeterBusName) - 1);
        constexpr auto addressSize = offsetof(sockaddr_un, sun_path) + sizeof(MeterBusName) - 1;
        uint32_t lastExport = 0;
        pocket::EditorReceiver pocketSelection(pocket::Editor::Audio);
#endif
        while (!stopped_.load(std::memory_order_relaxed)) {
            const auto scopeWake = presentation.pending() ? Clock::now() + 10ms :
                                   lastProbe ? scopeAt : feedbackAt;
            std::this_thread::sleep_until(std::min(feedbackAt, scopeWake));
            if (stopped_.load(std::memory_order_relaxed)) break;
            const auto now = Clock::now();
            const bool updateFeedback = now >= feedbackAt;
            if (updateFeedback) feedbackAt = now + 50ms;
            if (!feedbackReady_.load(std::memory_order_acquire)) continue;

            const auto probe = scopeProbe_.load(std::memory_order_relaxed);
            if (probe != lastProbe || (probe && !presentation.pending() && now >= scopeAt)) {
                const bool controlScope = (probe & 32) != 0;
                const auto trace = scope_.snapshot(static_cast<int>(probe >> 6), !controlScope);
                presentation.submit(trace, controlScope);
                lastProbe = probe;
                scopeAt = now + 100ms;
            }
            // Space out host callbacks. Leave meter and export ticks to their
            // existing work, including when a scope frame has just been captured.
            if (!updateFeedback) {
                const bool measure = presentation.pending() && getBool(Diagnostics);
                const auto start = measure ? Timing::Clock::now() : Timing::Clock::time_point{};
                presentation.publish([&](int column, ScopeSegment segment) {
                    show(ScopeBankFirst + column, static_cast<float>(segment.bank));
                    show(ScopeFirst + column, static_cast<float>(segment.frame));
                });
                if (measure) scopeTiming_.observe(Timing::elapsed(start), 10000);
                continue;
            }
            if (now >= reportAt) {
                reportAt = now + 1s;
                const auto audio = audioTiming_.take();
                const auto ui = uiTiming_.take();
                const auto scope = scopeTiming_.take();
                if (getBool(Diagnostics)) {
                    mpc::log("schema-audio timing instance=%u play=%d scope=%d callbacks=%u dsp_avg_us=%u dsp_max_us=%u dsp_over_buffer=%u property_events=%u property_avg_us=%u property_max_us=%u property_over_16ms=%u scope_updates=%u scope_max_us=%u",
                             diagnosticsId_, padPlaying_.load(std::memory_order_relaxed), probe != 0, audio.count,
                             audio.count ? audio.totalUs / audio.count : 0, audio.maxUs, audio.late,
                             ui.count, ui.count ? ui.totalUs / ui.count : 0, ui.maxUs, ui.late, scope.count, scope.maxUs);
                }
            }
#if defined(__linux__) && defined(__arm__)
            const auto sequence = exportSequence_.load(std::memory_order_acquire);
            if (bus >= 0 && lastExport != sequence) {
                lastExport = sequence;
                for (unsigned slot = 0; slot < ExportCount; ++slot) {
                    const uint32_t data = exportFrame_[slot].load(std::memory_order_relaxed);
                    if (!(data & (1u << 30))) continue;
                    const MeterPacket packet{static_cast<uint32_t>(TapCount + slot + 1), sender,
                        (data & 32767u) / 32767.f, ((data >> 15) & 32767u) / 32767.f};
                    sendto(bus, &packet, sizeof(packet), MSG_DONTWAIT,
                           reinterpret_cast<const sockaddr*>(&address), addressSize);
                }
            }
#endif
            const bool live = getBool(Live);
            std::array<int, CompactCells> visible;
            View viewport;
            PropertyNotices notices{this};
            {
                const std::lock_guard<std::recursive_mutex> lock(editor_);
                if (padPlaying_.load(std::memory_order_acquire) && getBool(PadEdit))
                    show(PadEdit, 0);
                const auto padEpoch = padEpoch_.load(std::memory_order_relaxed);
                for (int pad; (pad = padQueue_.take(padEpoch)) >= 0;) {
                    if (!getBool(PadEdit) || padPlaying_.load(std::memory_order_acquire)) continue;
                    publishing_ = true;
                    runPadAction(pad);
                    publishing_ = false;
                }
#if defined(__linux__) && defined(__arm__)
                const bool pocketArmed = getBool(PadEdit) && !padPlaying_.load(std::memory_order_acquire);
                pocketSelection.poll(pocketArmed, now, [&](pocket::Selection event) {
                    if (event.kind != pocket::SelectionKind::Block || event.slot >= count_ ||
                        edit_ != Edit::None || getBool(MacroMappingMode)) return;
                    const int node = order_[event.slot];
                    if (node == selected_) return;
                    auto* earlier = propertyNotices_;
                    propertyNotices_ = &notices;
                    publishing_ = true;
                    select(node, true);
                    refreshPanel();
                    publishing_ = false;
                    propertyNotices_ = earlier;
                });
#endif
                visible = visible_;
                viewport = view();
                if (graph_.contains(selected_) && field_ < definition(graph_.nodes[selected_].kind).count) {
                    const auto lane = graph_.nodes[selected_].macro[field_].lane;
                    if (lane) {
                        const auto value = heardMacro_[lane - 1].load(std::memory_order_relaxed);
                        if (value != lastMacroDisplay_) {
                            lastMacroDisplay_ = value;
                            auto* earlier = propertyNotices_;
                            propertyNotices_ = &notices;
                            refreshProperty(false);
                            propertyNotices_ = earlier;
                        }
                    }
                }
            }
            sendPropertyNotices(notices);
            for (int i = 0; i < Capacity; ++i) {
                const int peak = meterPeak_[i].exchange(0, std::memory_order_relaxed);
                held[i] = live ? std::max(peak, held[i] * 3 / 4) : 0;
            }
            for (int cell = 0; cell < viewport.cells; ++cell)
                show(viewport.activity + cell, live && visible[cell] >= 0 ?
                    1.f + static_cast<float>((held[visible[cell]] + 50) / 100) : 0.f);
        }
#if defined(__linux__) && defined(__arm__)
        if (bus >= 0) close(bus);
#endif
    }

    StackPadQueue padQueue_;
    std::atomic<bool> padPlaying_{false};
    std::atomic<uint32_t> padEpoch_{0};
    bool hadExports_ = false;
    std::array<std::atomic<uint32_t>, ExportCount> exportFrame_{};
    std::atomic<uint32_t> exportSequence_{};
    struct MacroUndo {
        int node = -1, field = 0;
        uint32_t generation = 0;
        float manual = 0;
        MacroMapping mapping{};
    };
    MacroUndo clearUndo_{};
    std::array<float, MacroCount> smoothMacro_{};
    std::array<std::atomic<float>, MacroCount> heardMacro_{};
    float macroSlew_ = .0015f, lastMacroDisplay_ = -1.f;
    Graph graph_;
    struct BranchUndo { Graph graph; int source; };
    std::optional<BranchUndo> branchUndo_;
    ProgramMailbox mailbox_;
    std::recursive_mutex editor_;
    std::array<Tile, Capacity> tiles_{};
    std::array<uint32_t, Capacity> folded_{};
    std::array<int, Capacity> order_{};
    std::array<int, CompactCells> visible_{};
    int selected_ = -1, marked_ = -1, field_ = 0;
    int slot_ = 0, slotLimit_ = 0, slotOwner_ = -2;
    StackDial slotDial_;
    int columns_ = 1, rows_ = 1, count_ = 0, offsetX_ = 0, offsetY_ = 0;
    bool publishing_ = false;
    Edit edit_ = Edit::None;
    Message message_ = Message::None;
    std::array<Channel, 16> controls_{};
    std::array<Voice, VoiceCount> voices_{};
    mpc::dsp::VoiceAllocator<VoiceCount> allocator_;
    float releaseStep_ = .003f, level_ = 0;
    ScopeHistory scope_;
    Timing audioTiming_, uiTiming_, scopeTiming_;
    static inline std::atomic<uint32_t> diagnosticsIds_{0};
    const uint32_t diagnosticsId_ = diagnosticsIds_.fetch_add(1, std::memory_order_relaxed) + 1;
    std::array<std::atomic<int>, Capacity> meterPeak_{};
    std::atomic<unsigned> scopeProbe_{0};
    unsigned scopeToken_ = 0;
    uint32_t scopeGeneration_ = 0;
    std::atomic<bool> stopped_{false};
    std::atomic<bool> feedbackReady_{false};
    std::thread feedbackThread_;
};

MPC_PLUGIN_ENTRY(SchemaAudioStack)
