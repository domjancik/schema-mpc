#include "mpc_plugin.h"
#include "AudioStack.h"
#include "dsp/voice.h"
#include "../../../multi/stack_navigation.h"

#include <cstdio>
#include <mutex>

using namespace schema_audio;

namespace {
constexpr int Columns = 3, Rows = 3, Cells = 12, VoiceCount = 8;
constexpr int StudMaskCount = 13, SocketCount = 6;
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

std::string propertyText(const Node& node, int field)
{
    const float value = node.value[field];
    const int index = static_cast<int>(value);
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
        for (int type = 1; type <= 8; ++type) addFlag(definition(static_cast<Kind>(type)).name);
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
        // The graph owns its defaults. VST preset selection must not write to the
        // editor's action, cursor, property value, or derived display parameters.
        addProgram("Audio Stack", {});

        selected_ = graph_.add(-1, Kind::Oscillator);
        graph_.wrap(selected_, Kind::Envelope);
        commit();
    }

    void prepare(double rate, int) override
    {
        for (auto& voice : voices_) voice.prepare(rate);
        allocator_.reset();
        releaseStep_ = static_cast<float>(1.0 / (rate * .008));
    }

    void reset() override
    {
        allocator_.reset();
        controls_.fill({});
        level_ = mpc::dsp::dbToGain(get(Level));
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const auto& program = mailbox_.receive();
        const bool hasEnvelope = std::any_of(program.steps.begin(), program.steps.begin() + program.count,
            [](const auto& step) { return step.node.kind == Kind::Envelope; });
        const float level = mpc::dsp::dbToGain(get(Level));
        const float tempo = static_cast<float>(ctx.transport.bpm);
        const bool clock = ctx.transport.playing && ctx.transport.ppqValid && tempo > 0;
        const double beatStep = clock ? tempo / (60.0 * ctx.sampleRate) : 0;
        int event = 0;
        for (int frame = 0; frame < ctx.numFrames; ++frame) {
            bool refresh = frame % 32 == 0;
            while (event < ctx.numMidiEvents && ctx.midi[event].sampleOffset <= frame) {
                handleMidi(ctx.midi[event++]);
                refresh = true;
            }
            float mixed = 0.f;
            for (int slot = 0; slot < VoiceCount; ++slot) {
                if (!allocator_.isActive(slot)) continue;
                auto& voice = voices_[slot];
                const auto& note = allocator_.slot(slot);
                const auto& control = controls_[note.note / 128];
                if (refresh) voice.pitch = 440.f * mpc::dsp::semitonesToRatio(
                    static_cast<float>(note.note % 128 - 69) + control.bend * 2.f);
                const SampleContext sample{voice.pitch, voice.velocity, control.pressure, tempo,
                    control.cc.data(), clock ? ctx.transport.ppqPos + frame * beatStep : -1.0};
                if (voice.releasing) {
                    voice.releaseFrames++;
                    if (!hasEnvelope)
                        voice.ramp = std::max(0.f, voice.ramp - releaseStep_);
                    if (voice.ramp <= 0 || voice.releaseFrames > ctx.sampleRate * 1.51) {
                        allocator_.voiceFinished(slot);
                        continue;
                    }
                }
                mixed += voice.runtime.render(program, sample, nullptr, refresh, frame == 0) *
                    voice.ramp * voice.velocity;
            }
            level_ += (level - level_) * .005f;
            const float output = mixed * level_ * .30f;
            for (int channel = 0; channel < ctx.numOutputs; ++channel)
                if (ctx.outputs[channel]) ctx.outputs[channel][frame] = output / (1.f + std::abs(output));
        }
    }

    void parameterChanged(int index, float value) override
    {
        if (index == Level || (index >= CatalogMode && index < Left) ||
            (index >= SpanFirst && index < CreateTab) || index >= PropertyCount)
            return;
        const std::lock_guard<std::recursive_mutex> lock(editor_);
        if (publishing_ || !std::isfinite(value)) return;
        publishing_ = true;
        if (index == Block || index == Field || index == Value || index == Scroll || index == Category) {
            adjust(index, value);
        } else if (value >= .5f) {
            action(index);
            show(index, 0);
        }
        refreshPanel();
        publishing_ = false;
    }

    bool formatValue(int index, float, std::string& result) override
    {
        const bool card = index >= CellFirst && index < SpanFirst;
        const bool cardValue = index >= CardValueFirst && index < SeamFirst;
        const bool propertyLabel = index >= PropertyLabelFirst && index < CardValueFirst;
        if (!(index == SelectedName || index == FieldName || index == FieldValue || index == Status ||
              index == Editing || card || cardValue || propertyLabel)) return false;
        const std::lock_guard<std::recursive_mutex> lock(editor_);
        if (card) {
            const int node = visible_[index - CellFirst];
            result = graph_.contains(node) ? definition(graph_.nodes[node].kind).name : "";
        } else if (cardValue) {
            const int offset = index - CardValueFirst;
            const int node = visible_[offset / 3];
            const int field = offset % 3;
            result = graph_.contains(node) && field < definition(graph_.nodes[node].kind).count
                ? propertyText(graph_.nodes[node], field) : "";
        } else if (propertyLabel) {
            const int field = index - PropertyLabelFirst;
            const auto& type = definition(selected_ < 0 ? Kind::Empty : graph_.nodes[selected_].kind);
            result = field < type.count ? type.properties[field].name : "";
        } else if (index == Status) {
            switch (message_) {
            case Message::None: result.clear(); break;
            case Message::Full: result = "Stack is full (16 blocks)"; break;
            case Message::Incompatible: result = "This block cannot take that input"; break;
            case Message::MoveReady: result = "Select a destination, then tap Paste"; break;
            }
        } else if (index == Editing) {
            result = std::array{"", "Add input", "Insert below", "Exchange block", "Delete block?"}[static_cast<int>(edit_)];
        } else if (graph_.contains(selected_)) {
            const auto& node = graph_.nodes[selected_];
            const auto& type = definition(node.kind);
            if (index == SelectedName) result = type.name;
            else if (type.count > 0) result = index == FieldName ? type.properties[field_].name : propertyText(node, field_);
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
        edit_ = Edit::None;
        marked_ = -1;
        message_ = Message::None;
        offsetX_ = offsetY_ = 0;
        commit();
    }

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

    static mpc::PluginInfo infoForStack()
    {
        mpc::PluginInfo info;
        info.name = "Schema Audio Stack";
        info.vendor = "Schema Lab";
        info.uniqueId = MPC_FOURCC('S', 'c', 'A', 'g');
        info.isInstrument = true;
        info.numInputs = 0;
        info.numOutputs = 2;
        info.version = 100;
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

    int layout(int index, int x, int depth, int& deepest)
    {
        deepest = std::max(depth, deepest);
        order_[count_++] = index;
        std::array<int, 4> inputs{};
        const int count = graph_.children(index, inputs);
        int width = 0;
        for (int i = 0; i < count; ++i) width += layout(inputs[i], x + width, depth + 1, deepest);
        tiles_[index] = {x, depth, std::max(1, width)};
        return tiles_[index].width;
    }

    void commit(bool follow = true)
    {
        mailbox_.publish(graph_.compile());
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
        const auto& tile = tiles_[selected_];
        if (tile.x + tile.width <= offsetX_ || tile.x >= offsetX_ + Columns) offsetX_ = tile.x;
        if (tile.row < offsetY_) offsetY_ = tile.row;
        if (tile.row >= offsetY_ + Rows) offsetY_ = tile.row - Rows + 1;
    }

    static int zone(float value, int count)
    {
        return stackZoneAt(value, count);
    }

    void show(int index, float value)
    {
        if (std::abs(get(index) - value) <= .00001f) return;
        set(index, value);
        notifyHostParameterChanged(index);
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
        show(Value, (node.value[field_] - p.minimum) / (p.maximum - p.minimum));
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

    void adjust(int index, float value)
    {
        if (index == Scroll) offsetY_ = zone(value, std::max(1, rows_ - Rows + 1));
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
        if (index == Value && type.count) {
            node.value[field_] = type.properties[field_].decode(value);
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
        } else if (index >= ChoiceFirst && index < ChoiceEnd) {
            if (edit_ != Edit::None && edit_ != Edit::Remove)
                choose(static_cast<Kind>(index - ChoiceFirst + 1));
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
            if (index >= CellFirst && index < SpanFirst) select(visible_[index - CellFirst], true);
            else if ((index == Previous || index == Next) && count_) {
                int at = 0;
                while (at + 1 < count_ && order_[at] != selected_) ++at;
                select(order_[std::clamp(at + (index == Next ? 1 : -1), 0, count_ - 1)], true);
            } else if ((index == PreviousField || index == NextField) && selected_ >= 0) {
                const int count = definition(graph_.nodes[selected_].kind).count;
                field_ = std::clamp(field_ + (index == NextField ? 1 : -1), 0, std::max(0, count - 1));
                centerSelection();
            } else if (index == AddInput || (selected_ >= 0 && (index == Wrap || index == Exchange))) {
                edit_ = index == AddInput ? Edit::Add : index == Wrap ? Edit::Wrap : Edit::Exchange;
                show(Category, index == Wrap ? 1.f : 0.f);
                show(CatalogCategory, get(Category));
                message_ = Message::None;
            } else if (index == Mark && selected_ >= 0 && selected_ != graph_.root) {
                marked_ = selected_;
                message_ = Message::MoveReady;
            } else if (index == Paste && marked_ >= 0) {
                if (graph_.move(marked_, selected_)) {
                    selected_ = marked_;
                    marked_ = -1;
                    message_ = Message::None;
                    commit();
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
        if (edit_ == Edit::Add) result = graph_.add(selected_, kind);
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

    void refreshPanel()
    {
        visible_.fill(-1);
        offsetX_ = std::clamp(offsetX_, 0, std::max(0, columns_ - Columns));
        offsetY_ = std::clamp(offsetY_, 0, std::max(0, rows_ - Rows));
        std::array<int, Cells> spans{}, styles{}, studs{}, sockets{}, clips{}, seams{};
        for (int i = 0; i < count_; ++i) {
            const int index = order_[i];
            const auto& tile = tiles_[index];
            const int row = tile.row - offsetY_;
            const int left = std::max(tile.x, offsetX_), right = std::min(tile.x + tile.width, offsetX_ + Columns);
            if (row < 0 || row >= Rows || left >= right) continue;
            const int cell = row * Columns + left - offsetX_;
            visible_[cell] = index;
            spans[cell] = right - left;
            styles[cell] = 2 * definition(graph_.nodes[index].kind).category + (index == selected_);
            clips[cell] = (left > tile.x ? 1 : 0) + (right < tile.x + tile.width ? 2 : 0);
            const int socket = 2 * (tile.x - left) + tile.width - 1;
            if (graph_.nodes[index].parent >= 0 && socket >= 0 && socket < spans[cell] * 2 - 1)
                sockets[cell] = socket + 1;
            if (index == selected_) seams[cell] = sockets[cell];
            std::array<int, 4> inputs{};
            const int count = graph_.children(index, inputs);
            for (int child = 0; child < count; ++child) {
                const auto& input = tiles_[inputs[child]];
                const int stud = 2 * (input.x - left) + input.width - 1;
                if (stud >= 0 && stud < spans[cell] * 2 - 1) studs[cell] |= 1 << stud;
            }
        }
        for (int cell = 0; cell < Cells; ++cell) {
            show(SpanFirst + cell, static_cast<float>(spans[cell]));
            show(StyleFirst + cell, static_cast<float>(styles[cell]));
            show(StudFirst + cell, static_cast<float>(styles[cell] * StudMaskCount + studFrame(studs[cell])));
            show(SocketFirst + cell, static_cast<float>(styles[cell] * SocketCount + sockets[cell]));
            show(ClipFirst + cell, static_cast<float>(clips[cell] ? 1 + (clips[cell] - 1) * 8 + styles[cell] : 0));
            show(SeamFirst + cell, static_cast<float>(seams[cell]));
            notifyHostParameterChanged(CellFirst + cell);
            for (int field = 0; field < 3; ++field) notifyHostParameterChanged(CardValueFirst + cell * 3 + field);
        }
        std::array<int, 4> children{};
        const int inputs = graph_.children(selected_, children);
        const auto& type = definition(selected_ < 0 ? Kind::Empty : graph_.nodes[selected_].kind);
        show(HasSelection, selected_ >= 0);
        show(HasField, type.count > 0);
        show(HasAdd, count_ < Capacity && (selected_ < 0 || inputs < type.inputs));
        show(HasRemove, selected_ >= 0 && inputs <= 1);
        show(CanMark, selected_ >= 0 && selected_ != graph_.root && marked_ < 0);
        show(CanPaste, marked_ >= 0);
        show(MoreAbove, offsetY_ > 0);
        show(MoreBelow, offsetY_ + Rows < rows_);
        show(MoreLeft, offsetX_ > 0);
        show(MoreRight, offsetX_ + Columns < columns_);
        show(CatalogMode, static_cast<float>(edit_));
        show(PickerActive, edit_ == Edit::Add || edit_ == Edit::Wrap || edit_ == Edit::Exchange);
        show(PropertyCount, static_cast<float>(type.count));
        show(PropertyCursor, std::round(get(Field) * 208.f));
        for (int field = 0; field < 4; ++field) notifyHostParameterChanged(PropertyLabelFirst + field);
        for (int handle : {SelectedName, FieldName, FieldValue, Status, Editing})
            notifyHostParameterChanged(handle);
    }

    Graph graph_;
    ProgramMailbox mailbox_;
    std::recursive_mutex editor_;
    std::array<Tile, Capacity> tiles_{};
    std::array<int, Capacity> order_{};
    std::array<int, Cells> visible_{};
    int selected_ = -1, marked_ = -1, field_ = 0;
    int columns_ = 1, rows_ = 1, count_ = 0, offsetX_ = 0, offsetY_ = 0;
    bool publishing_ = false;
    Edit edit_ = Edit::None;
    Message message_ = Message::None;
    std::array<Channel, 16> controls_{};
    std::array<Voice, VoiceCount> voices_{};
    mpc::dsp::VoiceAllocator<VoiceCount> allocator_;
    float releaseStep_ = .003f, level_ = 0;
};

MPC_PLUGIN_ENTRY(SchemaAudioStack)
