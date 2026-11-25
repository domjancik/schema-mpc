#define SCHEMA_AUDIO_BENCH
#include "../stack/src/SchemaAudioStack.cpp"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>

using Clock = std::chrono::steady_clock;

namespace {
struct RustPlan {
    struct Step {
        int32_t kind, index, count;
        int32_t inputs[4];
        float values[4];
    };
    int32_t count;
    Step steps[Capacity];
};

extern "C" {
void* schema_audio_bench_open(const uint8_t*, size_t);
bool schema_audio_bench_compile(void*, uint64_t, float, RustPlan*);
void schema_audio_bench_drop(void*);
void schema_audio_bench_callback(void (*)(void*), void*);
}

[[noreturn]] void fail(const char* reason)
{
    std::fprintf(stderr, "%s\n", reason);
    std::exit(1);
}

std::string serializeNode(const Graph& graph, int index)
{
    const auto& node = graph.nodes[index];
    const char* keys[4]{};
    switch (node.kind) {
    case Kind::Oscillator: keys[0] = "wave"; keys[1] = "pitch"; keys[2] = "width"; break;
    case Kind::Lfo: keys[0] = "rate"; keys[1] = "shape"; keys[2] = "sync"; keys[3] = "division"; break;
    case Kind::Envelope: keys[0] = "attack"; keys[1] = "decay"; keys[2] = "sustain"; keys[3] = "release"; break;
    default: break;
    }
    const auto& block = definition(node.kind);
    std::string result = "{\"id\":" + std::to_string(index + 1) +
                         ",\"behavior\":\"" + block.name + "\",\"properties\":{";
    for (int i = 0; i < block.count; ++i) {
        if (i) result += ',';
        result += '"' + std::string(keys[i]) + "\":" + std::to_string(node.value[i]);
    }
    result += "},\"children\":[";
    std::array<int, 4> children{};
    const int count = graph.children(index, children);
    for (int i = 0; i < count; ++i) {
        if (i) result += ',';
        result += serializeNode(graph, children[i]);
    }
    return result + "]}";
}

Program compileRust(void* stack, const Graph& graph, int lfo, float rate)
{
    RustPlan candidate{};
    if (!schema_audio_bench_compile(stack, lfo + 1, rate, &candidate) ||
        candidate.count < 1 || candidate.count > Capacity) fail("Rust graph compile failed");
    Program output;
    output.count = candidate.count;
    for (int i = 0; i < candidate.count; ++i) {
        const auto& step = candidate.steps[i];
        if (step.index < 0 || step.index >= Capacity || step.count < 0 || step.count > 4)
            fail("Invalid Rust plan");
        auto& dest = output.steps[i];
        dest.index = step.index;
        dest.count = step.count;
        dest.node = graph.nodes[step.index];
        if (step.kind != static_cast<int>(dest.node.kind)) fail("Block kind changed");
        for (int j = 0; j < step.count; ++j) {
            if (step.inputs[j] < 0 || step.inputs[j] >= i) fail("Invalid Rust plan order");
            dest.inputs[j] = step.inputs[j];
        }
        for (int j = 0; j < definition(dest.node.kind).count; ++j) {
            const auto& property = definition(dest.node.kind).properties[j];
            if (step.values[j] < property.minimum || step.values[j] > property.maximum)
                fail("Rust plan value outside renderer limits");
            dest.node.value[j] = step.values[j];
        }
    }
    return output;
}

void comparePlans(const Program& first, const Program& second)
{
    if (first.count != second.count) fail("Compiled node counts differ");
    for (int i = 0; i < first.count; ++i) {
        const auto& a = first.steps[i];
        const auto& b = second.steps[i];
        if (a.node.kind != b.node.kind || a.index != b.index || a.count != b.count ||
            a.inputs != b.inputs || a.node.value != b.node.value) fail("Compiled plans differ");
    }
}

struct Trial {
    SchemaAudioStack plugin;
    std::array<float, 256> left{}, right{};
    float* outputs[2]{left.data(), right.data()};
    std::array<mpc::MidiEvent, 8> midi{};
    mpc::ProcessContext ctx{};

    Trial(const std::vector<uint8_t>& state, const Program& program, int frames, int voices)
    {
        plugin.loadExtraState(state.data(), state.size());
        plugin.publishBenchmarkProgram(program);
        plugin.prepare(48000, frames);
        plugin.reset();
        ctx.outputs = outputs;
        ctx.numOutputs = 2;
        ctx.numFrames = frames;
        ctx.sampleRate = 48000;
        ctx.transport.bpm = 120;
        ctx.midi = midi.data();
        ctx.numMidiEvents = voices;
        for (int i = 0; i < voices; ++i) {
            midi[i].data[0] = 0x90;
            midi[i].data[1] = static_cast<uint8_t>(48 + i * 3);
            midi[i].data[2] = 96;
        }
    }
};

extern "C" [[gnu::noinline]] void renderBlock(void* state)
{
    auto& trial = *static_cast<Trial*>(state);
    trial.plugin.process(trial.ctx);
    trial.ctx.numMidiEvents = 0;
}

uint64_t timed(auto&& operation)
{
    const auto start = Clock::now();
    operation();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void stats(const char* name, int nodes, int frames, int voices, std::vector<uint64_t> times)
{
    std::sort(times.begin(), times.end());
    const auto percentile = [&times](size_t p) { return times[(times.size() - 1) * p / 100]; };
    const auto deadline = static_cast<uint64_t>(frames) * 1'000'000'000 / 48'000;
    const auto misses = frames ? times.end() - std::upper_bound(times.begin(), times.end(), deadline) : 0;
    std::printf("%s,%d,%d,%d,%zu,%llu,%llu,%llu,%llu,%td\n", name, nodes, frames, voices, times.size(),
        static_cast<unsigned long long>(percentile(50)), static_cast<unsigned long long>(percentile(95)),
        static_cast<unsigned long long>(percentile(99)), static_cast<unsigned long long>(times.back()), misses);
}

void measure(Graph& graph, int lfo, int nodes)
{
    const auto document = "{\"name\":\"Audio benchmark\",\"root\":" + serializeNode(graph, graph.root) + "}";
    std::unique_ptr<void, decltype(&schema_audio_bench_drop)> stack(
        schema_audio_bench_open(reinterpret_cast<const uint8_t*>(document.data()), document.size()),
        schema_audio_bench_drop);
    if (!stack) fail("Could not read shared Schéma document");
    std::vector<uint64_t> graphTimes[2];
    for (int i = 0; i < 2000; ++i) {
        const float rate = static_cast<float>(2 + i % 7);
        Program cpp, rust;
        const auto measureCpp = [&] {
            graphTimes[0].push_back(timed([&] { graph.nodes[lfo].value[0] = rate; cpp = graph.compile(); }));
        };
        const auto measureRust = [&] {
            graphTimes[1].push_back(timed([&] { rust = compileRust(stack.get(), graph, lfo, rate); }));
        };
        if (i % 2) { measureCpp(); measureRust(); }
        else { measureRust(); measureCpp(); }
        comparePlans(cpp, rust);
    }
    stats("cpp_compile", nodes, 0, 0, graphTimes[0]);
    stats("rust_compile", nodes, 0, 0, graphTimes[1]);
    const auto cpp = graph.compile();
    const auto rust = compileRust(stack.get(), graph, lfo, graph.nodes[lfo].value[0]);
    const auto saved = graph.encode();
    for (const int frames : {64, 128, 256}) for (const int voices : {1, 8}) {
        Trial baseline(saved, cpp, frames, voices), hybrid(saved, rust, frames, voices),
              ffi(saved, rust, frames, voices);
        const bool featureComparison = frames == 128 && voices == 8;
        std::unique_ptr<Trial> mapped;
        std::unique_ptr<Trial> exports;
        if (featureComparison) {
            auto macroGraph = graph;
            const float rate = graph.nodes[lfo].value[0];
            if (!macroGraph.setMacroMapping(lfo, 0, {1, rate, rate}))
                fail("Could not map benchmark macro");
            mapped = std::make_unique<Trial>(macroGraph.encode(), macroGraph.compile(), frames, voices);
            auto exportGraph = graph;
            exportGraph.setExport(lfo, 1);
            exportGraph.setExport(exportGraph.root, 2);
            exports = std::make_unique<Trial>(exportGraph.encode(), exportGraph.compile(), frames, voices);
        }
        std::array<std::vector<uint64_t>, 5> times;
        const int variants = featureComparison ? 5 : 3;
        for (int variant = 0; variant < variants; ++variant) times[variant].reserve(2400);
        float peak = 0.f;
        for (int i = -80; i < 2400; ++i) {
            // Rotate execution order to balance warm caches and frequency changes.
            for (int visit = 0; visit < variants; ++visit) {
                const int variant = (i + 81 + visit) % variants;
                const auto elapsed = timed([&] {
                    if (variant == 0) renderBlock(&baseline);
                    if (variant == 1) renderBlock(&hybrid);
                    if (variant == 2) schema_audio_bench_callback(renderBlock, &ffi);
                    if (variant == 3) renderBlock(mapped.get());
                    if (variant == 4) renderBlock(exports.get());
                });
                if (i >= 0) times[variant].push_back(elapsed);
            }
            if (baseline.left != hybrid.left || baseline.right != hybrid.right ||
                baseline.left != ffi.left || baseline.right != ffi.right ||
                (mapped && (baseline.left != mapped->left || baseline.right != mapped->right)) ||
                (exports && (baseline.left != exports->left || baseline.right != exports->right)))
                fail("Audio output differs");
            for (const auto output : baseline.left) peak = std::max(peak, std::abs(output));
        }
        if (peak < .01f) fail("Audition rendered silence");
        const char* labels[]{"cpp_callback", "hybrid_callback", "rust_bridge_callback",
                             "mapped_macro_callback", "two_exports_callback"};
        for (int variant = 0; variant < variants; ++variant)
            stats(labels[variant], nodes, frames, voices, std::move(times[variant]));
    }
}
}

int main()
{
    std::puts("path,nodes,frames,voices,count,p50_ns,p95_ns,p99_ns,max_ns,deadline_misses");
    Graph small;
    const int envelope = small.add(-1, Kind::Envelope);
    const int multiply = small.add(envelope, Kind::Multiply);
    small.add(multiply, Kind::Oscillator);
    const int lfo = small.add(multiply, Kind::Lfo);
    measure(small, lfo, 4);

    Graph large;
    const int largeEnvelope = large.add(-1, Kind::Envelope);
    const int sum = large.add(largeEnvelope, Kind::Add);
    int largeLfo = -1;
    for (int i = 0; i < 4; ++i) {
        const int product = large.add(sum, Kind::Multiply);
        large.add(product, Kind::Oscillator);
        largeLfo = large.add(product, Kind::Lfo);
        if (i < 2) large.add(product, Kind::Oscillator);
    }
    measure(large, largeLfo, 16);
}
