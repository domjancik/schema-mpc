#include "src/SchemaAudioStack.cpp"

#include <cassert>
#include <cmath>

using namespace schema_audio;

static std::array<float, 512> audition(SchemaAudioStack& plugin)
{
    plugin.reset();
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    mpc::MidiEvent note{};
    note.data[0] = 0x90;
    note.data[1] = 60;
    note.data[2] = 100;
    mpc::ProcessContext context{};
    context.outputs = outputs;
    context.numOutputs = 2;
    context.numFrames = static_cast<int>(left.size());
    context.sampleRate = 44100;
    context.transport.bpm = 120;
    context.midi = &note;
    context.numMidiEvents = 1;
    plugin.process(context);
    assert(left == right);
    return left;
}

static void testEditorAndState()
{
    SchemaAudioStack instrument;
    instrument.prepare(44100, 512);
    const auto fresh = audition(instrument);
    instrument.setProgram(0);
    assert(instrument.getInt(SpanFirst) == 1);
    assert(instrument.getInt(SpanFirst + Columns) == 1);
    const auto initial = audition(instrument);
    assert(initial == fresh);
    assert(std::any_of(initial.begin(), initial.end(), [](float sample) { return std::abs(sample) > .01f; }));

    // These are the parameter actions bound directly to the MPC touch targets.
    instrument.set(Wrap, 1);
    instrument.set(ChoiceFirst + static_cast<int>(Kind::Multiply) - 1, 1);
    instrument.set(AddInput, 1);
    instrument.set(ChoiceFirst + static_cast<int>(Kind::Lfo) - 1, 1);
    const auto modulated = audition(instrument);
    assert(initial != modulated);

    instrument.set(Value, .75f);
    const auto edited = audition(instrument);
    assert(edited != modulated);
    instrument.setProgram(0);
    assert(audition(instrument) == edited);
    const auto saved = instrument.internalSaveState();

    SchemaAudioStack reopened;
    reopened.prepare(44100, 512);
    assert(reopened.internalLoadState(saved.data(), saved.size()));
    assert(audition(reopened) == edited);
    std::vector<uint8_t> before, after;
    instrument.saveExtraState(before);
    reopened.saveExtraState(after);
    assert(before == after);

    std::string name;
    assert(reopened.formatValue(SelectedName, 0, name));
    assert(name == "LFO" || name == "Oscillator" || name == "Envelope");
}

static void testInputSlots()
{
    SchemaAudioStack instrument;
    const auto choose = [&](Kind kind) {
        instrument.set(ChoiceFirst + static_cast<int>(kind) - 1, 1);
    };
    const auto slotLabel = [&](const char* expected) {
        std::string label;
        assert(instrument.formatValue(SlotPosition, 0, label) && label == expected);
    };
    const auto cardLabel = [](SchemaAudioStack& plugin, int cell, const char* expected) {
        std::string label;
        assert(plugin.formatValue(CellFirst + cell, 0, label) && label == expected);
    };

    const auto marker = [&] {
        for (int i = 0; i < instrument.numParams(); ++i)
            if (instrument.param(i).name == "Selected input marker") return instrument.getInt(i);
        return -1;
    };
    if (marker() != 0) {
        std::fputs("Expected the marker parameter to be hidden on an oscillator\n", stderr);
        std::exit(1);
    }
    instrument.set(Wrap, 1);
    choose(Kind::Multiply);
    slotLabel("After inputs");
    assert(marker() == 12); // Detail row two, after the first column.
    instrument.set(NextSlot, 1);
    slotLabel("Before input 1");
    assert(marker() == 10); // Same row, before the first column.
    instrument.set(Zoom, 1);
    assert(marker() > 0);
    instrument.set(Zoom, 0);
    assert(marker() == 10);
    instrument.set(AddInput, 1);
    choose(Kind::Lfo);
    cardLabel(instrument, 0, "LFO");
    cardLabel(instrument, 1, "Oscillator");

    instrument.set(Mark, 1);
    instrument.set(CellFirst + Columns, 1);
    slotLabel("After inputs");
    instrument.set(Paste, 1);
    cardLabel(instrument, 0, "Oscillator");
    cardLabel(instrument, 1, "LFO");
    instrument.set(CellFirst + Columns, 1);
    instrument.set(SlotDial, StackDial::Center - 1);
    slotLabel("Before input 2");

    instrument.set(AddInput, 1);
    choose(Kind::Midi);
    cardLabel(instrument, 1, "MIDI");
    cardLabel(instrument, 2, "LFO");
    const auto state = instrument.internalSaveState();
    SchemaAudioStack restored;
    assert(restored.internalLoadState(state.data(), state.size()));
    cardLabel(restored, 0, "Oscillator");
    cardLabel(restored, 1, "MIDI");
    cardLabel(restored, 2, "LFO");
}

static void testOrderedGraphState()
{
    Graph graph;
    const int parent = graph.add(-1, Kind::Add);
    const int first = graph.add(parent, Kind::Oscillator);
    const int second = graph.add(parent, Kind::Lfo, 0);
    const int third = graph.add(parent, Kind::Midi, 1);
    std::array<int, 4> inputs{};
    assert(graph.children(parent, inputs) == 3);
    assert(inputs[0] == second && inputs[1] == third && inputs[2] == first);
    const int wrapper = graph.wrap(third, Kind::Gain);
    assert(graph.exchange(wrapper, Kind::Envelope));
    assert(graph.children(parent, inputs) == 3 && inputs[1] == wrapper);
    assert(graph.erase(wrapper));
    assert(graph.children(parent, inputs) == 3 && inputs[1] == third);
    assert(graph.erase(second));
    assert(graph.children(parent, inputs) == 2 && inputs[0] == third && inputs[1] == first);

    const auto current = graph.encode();
    std::vector<uint8_t> legacy{'S', 'A', 'G', 1};
    for (size_t record = 4; record < current.size(); record += 19) {
        legacy.insert(legacy.end(), current.begin() + record, current.begin() + record + 2);
        legacy.insert(legacy.end(), current.begin() + record + 3, current.begin() + record + 19);
    }
    Graph restored;
    assert(restored.decode(legacy.data(), legacy.size()));
    assert(restored.children(parent, inputs) == 2 && inputs[0] == first && inputs[1] == third);
    assert(restored.decode(current.data(), current.size()));
    assert(restored.children(parent, inputs) == 2 && inputs[0] == third && inputs[1] == first);
    auto corrupt = current;
    corrupt[4 + third * 19 + 2] = 1;
    assert(!restored.decode(corrupt.data(), corrupt.size()));
    corrupt[4 + third * 19 + 2] = 3;
    assert(!restored.decode(corrupt.data(), corrupt.size()));
    assert(restored.encode() == current);
}

static bool testFeedbackAndZoom()
{
    if (ScopeColumns < 80 || ScopeLevels < 24) {
        std::fputs("Scope trace needs at least 80 segments and 24 levels\n", stderr);
        return false;
    }
    ScopeHistory history;
    history.begin(1, 2.f);
    for (int i = 0; i < 280; ++i) history.sample(std::sin(static_cast<float>(i) * .23f));
    const auto rolling = history.snapshot(1, false);
    const auto triggered = history.snapshot(1, true);
    if (!rolling.ready || !triggered.ready || std::abs(triggered.points.front()) > .001f ||
        triggered.points[1] <= .05f || std::abs(rolling.points.front()) <= .001f) {
        std::fputs("Audio scope must align a periodic signal to its rising crossing\n", stderr);
        return false;
    }
    history.begin(2, 2.f);
    if (history.snapshot(1, true).ready || history.snapshot(2, true).ready) return false;
    SchemaAudioStack instrument;
    const auto handle = [&instrument](const std::string& name) {
        for (int i = 0; i < instrument.numParams(); ++i)
            if (instrument.param(i).name == name) return i;
        return -1;
    };
    if (handle("Input slot") < 0 || handle("Next slot") < 0) {
        std::fputs("Audio Stack needs the shared input slot selector\n", stderr);
        return false;
    }
    const int zoom = handle("Overview");
    const int activity = handle("Detail activity 0");
    const int scope = handle("Scope column 0");
    if (zoom < 0 || activity < 0 || scope < 0) {
        std::fputs("Audio Stack needs the shared zoom, block activity and scope handles\n", stderr);
        return false;
    }
    instrument.set(zoom, 1);
    const int secondRow = handle("Overview span 4");
    if (secondRow < 0 || instrument.getInt(secondRow) != 1) {
        std::fputs("Zoom must project the envelope to row two of the wider grid\n", stderr);
        return false;
    }
    instrument.set(zoom, 0);
    if (instrument.getInt(SpanFirst + Columns) != 1) return false;
    instrument.prepare(44100, 512);
    const auto audio = audition(instrument);
    if (std::none_of(audio.begin(), audio.end(), [](float v) { return std::abs(v) > .01f; })) return false;

    // A short rendered note populates the trace and the
    // oscillator meter. Clearing Live must remove both display values.
    const int lastColumn = handle("Scope column " + std::to_string(ScopeColumns - 1));
    const int live = handle("Live feedback");
    const auto waitFor = [](auto predicate) {
        for (int i = 0; i < 40; ++i) {
            if (predicate()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    if (!waitFor([&] { return instrument.getInt(activity) > 1 && instrument.getInt(lastColumn) > 0; }))
        return false;
    instrument.set(live, 0);
    return waitFor([&] { return instrument.getInt(activity) == 0 && instrument.getInt(lastColumn) == 0; });
}

int main()
{
    if (!testFeedbackAndZoom()) return 1;
    testInputSlots();
    testOrderedGraphState();
    Graph graph;
    const int source = graph.add(-1, Kind::Oscillator);
    assert(source >= 0 && graph.root == source);
    assert(graph.add(source, Kind::Oscillator) < 0);
    const int product = graph.wrap(source, Kind::Multiply);
    assert(product >= 0 && graph.root == product);
    const int gain = graph.add(product, Kind::Gain);
    const int lfo = graph.add(gain, Kind::Lfo);
    assert(lfo >= 0 && graph.add(gain, Kind::Lfo) < 0);
    assert(!graph.move(product, gain));
    assert(!graph.exchange(gain, Kind::Oscillator));

    Runtime voice;
    voice.prepare(44100);
    SampleContext context{440, .8f, 0.75f, 120};
    voice.start();
    const auto original = graph.compile();
    float active = 0;
    for (int i = 0; i < 2048; ++i)
        active += std::abs(voice.render(original, context));
    assert(active > 10);

    graph.nodes[gain].value[0] = 0;
    const auto muted = graph.compile();
    for (int i = 0; i < 128; ++i)
        assert(voice.render(muted, context) == 0);

    assert(graph.erase(gain));
    assert(graph.nodes[lfo].parent == product);
    assert(graph.exchange(lfo, Kind::Midi));
    const auto saved = graph.encode();
    Graph restored;
    assert(restored.decode(saved.data(), saved.size()));
    assert(restored.encode() == saved);
    auto invalid = saved;
    invalid[0] ^= 0xff;
    assert(!restored.decode(invalid.data(), invalid.size()));
    assert(restored.encode() == saved);

    Graph note;
    const int oscillator = note.add(-1, Kind::Oscillator);
    const int envelope = note.wrap(oscillator, Kind::Envelope);
    assert(envelope >= 0);
    const auto program = note.compile();
    voice.start();
    for (int i = 0; i < 1024; ++i) voice.render(program, context);
    voice.release();
    for (int i = 0; i < 44100; ++i) voice.render(program, context);
    assert(voice.render(program, context) == 0);
    testEditorAndState();
}
