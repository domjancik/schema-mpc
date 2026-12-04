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

static void testGraphExports()
{
    Graph graph;
    const int midi = graph.add(-1, Kind::Midi);
    const int gain = graph.wrap(midi, Kind::Gain);
    graph.nodes[gain].value[0] = 25;
    assert(graph.setExport(midi, 3));
    assert(graph.setExport(gain, 6));
    assert(!graph.setExport(midi, 9));

    Graph reopened;
    const auto state = graph.encode();
    assert(reopened.decode(state.data(), state.size()));
    auto program = reopened.compile();
    std::array<float, ExportCount> exports{};
    Runtime voice;
    voice.prepare(44100);
    voice.start();
    const SampleContext sample{440, .8f, 0, 120};
    voice.render(program, sample, nullptr, true, false, -1, nullptr, exports.data());
    assert(std::abs(exports[2] - .8f) < .00001f);
    assert(std::abs(exports[5] - .2f) < .00001f);
    assert(program.controlExports == (1u << 2));
    assert(program.exports == ((1u << 2) | (1u << 5)));
    assert(!reopened.setExport(gain, 3));
    assert(reopened.nodes[midi].exportSlot == 3 && reopened.nodes[gain].exportSlot == 6);
    assert(reopened.setExport(midi, 0));
    assert(reopened.setExport(gain, 3));
    assert(reopened.nodes[midi].exportSlot == 0);
    assert(reopened.erase(gain));
    assert(reopened.compile().exports == 0);
}

static void testFoldZoomAndMacroDial()
{
    SchemaAudioStack instrument;
    instrument.prepare(44100, 512);
    const auto original = audition(instrument);
    instrument.set(ZoomOut, 1);
    assert(instrument.getInt(Zoom) == 1);
    instrument.set(ZoomOut, 1);
    assert(instrument.getInt(Zoom) == 2);
    instrument.set(ZoomOut, 1);
    assert(instrument.getInt(Zoom) == 2);
    assert(CompactColumns == 6 && CompactRows == 7);
    instrument.set(Next, 1);
    instrument.set(Previous, 1);
    // The root Envelope is the first graph row in navigation order.
    assert(instrument.getInt(FoldState) == 1);
    instrument.set(FoldBranch, 1);
    assert(instrument.getInt(FoldState) == 2);
    instrument.set(Next, 1);
    assert(instrument.getInt(FoldState) == 2);
    assert(audition(instrument) == original);
    instrument.set(FoldBranch, 1);
    assert(instrument.getInt(FoldState) == 1);
    instrument.set(MacroMappingOpen, 1);
    assert(instrument.getBool(MacroMappingMode));
    instrument.set(Field, .4375f);  // Q2
    assert(instrument.getInt(MacroMappingLane) == 4);
    instrument.set(Value, .25f);  // Q3
    assert(instrument.get(MacroMappingA) == .25f);
    instrument.set(SlotDial, StackDial::Center - 10);  // Q4
    assert(instrument.get(MacroMappingB) < 1.f);
    instrument.set(MacroMappingCancel, 1);
    assert(!instrument.getBool(MacroMappingMode));
    assert(instrument.getInt(MacroMappingState) == 1);
}

static void testPadQueue()
{
    assert(stackPadIndex(35) == -1 && stackPadIndex(52) == -1);
    assert(stackPadIndex(36) == 0 && stackPadIndex(51) == 15);
    StackPadQueue queue;
    queue.push(4, 1);
    queue.push(15, 2);
    assert(queue.take(2) == 15);
    assert(queue.take(2) == -1);
}

static void testMacroMapping()
{
    Graph graph;
    const int midi = graph.add(-1, Kind::Midi);
    const int gain = graph.wrap(midi, Kind::Gain);
    assert(graph.setMacroMapping(gain, 0, {2, 180, 20}));
    assert(graph.setMacroMapping(midi, 0, {2, 0, 2}));
    assert(graph.clearMacroMapping(midi, 0, .3f));
    assert(graph.nodes[midi].value[0] == 1.f);
    graph.nodes[midi].value[0] = 0.f;
    assert(!graph.setMacroMapping(gain, 0, {2, -1, 20}));

    std::array<float, MacroCount> macros{};
    macros[1] = .25f;
    const SampleContext sample{440.f, 1.f, 0.f, 120.f, nullptr, -1., macros.data()};
    Runtime runtime;
    runtime.prepare(44100);
    runtime.start();
    assert(std::abs(runtime.render(graph.compile(), sample) - 1.4f) < .00001f);

    Graph loaded;
    const auto saved = graph.encode();
    assert(loaded.decode(saved.data(), saved.size()));
    assert(loaded.nodes[gain].macro[0].lane == 2);
    assert(loaded.clearMacroMapping(gain, 0, macros[1]));
    macros[1] = 1;
    assert(std::abs(runtime.render(loaded.compile(), sample) - 1.4f) < .00001f);
    assert(loaded.nodes[gain].macro[0].lane == 0);
}

static void testMacroEditor()
{
    SchemaAudioStack instrument;
    instrument.prepare(44100, 512);
    instrument.set(Wrap, 1);
    instrument.set(ChoiceFirst + static_cast<int>(Kind::Gain) - 1, 1);
    assert(instrument.getInt(MacroMappingState) == 1);
    instrument.set(MacroMappingOpen, 1);
    instrument.set(Field, (4 - .5f) / MacroCount);
    instrument.set(Value, .5f);
    instrument.set(MacroMappingB, 0);
    instrument.set(MacroMappingApply, 1);
    assert(instrument.getInt(MacroMappingState) == 2);

    instrument.set(MacroFirst + 3, 0);
    const auto loud = audition(instrument);
    assert(std::any_of(loud.begin(), loud.end(), [](float sample) { return std::abs(sample) > .01f; }));
    instrument.set(MacroFirst + 3, 1);
    const auto muted = audition(instrument);
    assert(std::all_of(muted.begin(), muted.end(), [](float sample) { return sample == 0; }));

    const auto saved = instrument.internalSaveState();
    SchemaAudioStack loaded;
    loaded.prepare(44100, 512);
    assert(loaded.internalLoadState(saved.data(), saved.size()));
    assert(loaded.get(MacroFirst + 3) == 1);
    assert(audition(loaded) == muted);

    instrument.set(MacroMappingOpen, 1);
    instrument.set(MacroMappingClear, 1);
    assert(instrument.getInt(MacroMappingState) == 1);
    instrument.set(MacroFirst + 3, 0);
    assert(audition(instrument) == muted);
    instrument.set(MacroMappingOpen, 1);
    assert(instrument.getBool(MacroMappingCanUndo));
    instrument.set(MacroMappingUndo, 1);
    assert(instrument.getInt(MacroMappingState) == 2);
    assert(audition(instrument) == loud);
}

static VstIntPtr propertyDisplayHost(AEffect* effect, VstInt32 opcode, VstInt32 index, VstIntPtr, void*, float)
{
    if (opcode == audioMasterVersion) return 2400;
    if (opcode == audioMasterAutomate && index == FieldValue) {
        std::thread reader([=] {
            char label[128]{};
            effect->dispatcher(effect, effGetParamDisplay, index, 0, label, 0);
            assert(label[0]);
        });
        reader.join();
    }
    return 0;
}

static void testOscillatorInteraction()
{
    auto* vst = VSTPluginMain(propertyDisplayHost);
    assert(vst);
    for (int iteration = 0; iteration < 12; ++iteration)
        vst->setParameter(vst, Field, (iteration % 3 + .5f) / 3.f);
    vst->dispatcher(vst, effClose, 0, 0, nullptr, 0);

    SchemaAudioStack instrument;
    instrument.prepare(44100, 512);
    for (int iteration = 0; iteration < 1500; ++iteration) {
        const int field = iteration % 3;
        instrument.set(Field, (field + .5f) / 3.f);
        assert(instrument.getInt(EnumCount) == (field == 0 ? 4 : 0));
    }
    instrument.set(Field, .1f);
    std::string label;
    assert(instrument.formatValue(EnumLabelFirst + 3, 0, label) && label == "Pulse");
    instrument.set(Value, .26f);
    assert(instrument.formatValue(FieldValue, 0, label) && label == "Triangle");
    instrument.set(MacroMappingOpen, 1);
    assert(instrument.formatValue(MacroMappingB, 1, label) && label == "Pulse");
    instrument.set(MacroMappingApply, 1);
    assert(instrument.getInt(MacroMappingState) == 2);
    const auto state = instrument.internalSaveState();
    SchemaAudioStack recalled;
    assert(recalled.internalLoadState(state.data(), state.size()));
    assert(recalled.getInt(MacroMappingState) == 2);

    instrument.set(ExportSelectFirst + 2, 1);
    assert(instrument.getInt(ExportStateFirst + 2) == 1);
    instrument.set(Block, .1f);
    assert(instrument.getInt(ExportStateFirst + 2) == 2);
    instrument.set(ExportSelectFirst + 2, 1);
    assert(instrument.getInt(ExportSlot) == 0);
    instrument.set(Block, .9f);
    assert(instrument.getInt(ExportSlot) == 2);
    for (int level = 0; level < 3; ++level) {
        const int cells = level == 2 ? CompactCells : level == 1 ? OverviewCells : Cells;
        int badges = 0;
        for (int cell = 0; cell < cells; ++cell)
            badges += instrument.getInt(CardExportFirst + cell) == 2;
        assert(badges == 1);
        instrument.set(ZoomOut, 1);
    }
    instrument.set(ExportSelectFirst, 1);
    for (int cell = 0; cell < CompactCells; ++cell)
        assert(instrument.getInt(CardExportFirst + cell) == 0);

    Timing timing;
    timing.observe(100, 150);
    timing.observe(200, 150);
    const auto report = timing.take();
    assert(report.count == 2 && report.totalUs == 300 && report.maxUs == 200 && report.late == 1);
    assert(timing.take().count == 0);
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
    assert(instrument.getBool(CanUndoBranch));
    instrument.set(UndoBranch, 1);
    cardLabel(instrument, 0, "LFO");
    cardLabel(instrument, 1, "Oscillator");
    assert(!instrument.getBool(CanUndoBranch));
    instrument.set(Mark, 1);
    instrument.set(CellFirst + Columns, 1);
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

static void testScopePresentationBudget()
{
    ScopePresentation presentation;
    assert(!presentation.pending());
    ScopeHistory::Trace trace{true, {}};
    trace.points.fill(.5f);
    presentation.submit(trace, false);
    int total = 0;
    while (presentation.pending()) {
        int columns = 0;
        presentation.publish([&](int column, ScopeSegment segment) {
            assert(column == total++);
            assert(segment.frame > 0);
            ++columns;
        });
        assert(columns > 0 && columns <= 12);
    }
    assert(total == ScopeColumns);

    presentation.submit(trace, true);
    presentation.publish([](int, ScopeSegment) {});
    presentation.submit({}, false); // disabling scope replaces even a partially published frame
    total = 0;
    while (presentation.pending()) {
        presentation.publish([&](int column, ScopeSegment segment) {
            assert(column == total++);
            assert(segment.bank == 0 && segment.frame == 0);
        });
    }
    assert(total == ScopeColumns);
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
    if (!waitFor([&] { return instrument.getInt(activity) == 0 && instrument.getInt(lastColumn) == 0; }))
        return false;
    SchemaAudioStack withoutFeedback;
    withoutFeedback.set(live, 0);
    withoutFeedback.prepare(44100, 512);
    return audio == audition(withoutFeedback);
}

int main()
{
    {
        const SchemaAudioStack instrument;
        if (std::strcmp(instrument.info().name, "Schéma Sound") != 0
            || instrument.info().uniqueId != MPC_FOURCC('S', 'c', 'A', 'g')) {
            std::fputs("Incorrect Schéma Sound name or VST ID\n", stderr);
            return 1;
        }
    }
    testScopePresentationBudget();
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
    testFoldZoomAndMacroDial();
    testPadQueue();
    testGraphExports();
    testMacroMapping();
    testMacroEditor();
    testOscillatorInteraction();
    testEditorAndState();
}
