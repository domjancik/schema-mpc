#include "mpc_vst2_abi.h"
#include "meter_sources.h"

constexpr unsigned LegacyTapCount = 8;
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <sys/resource.h>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
static VstTimeInfo clockInfo{};
static bool offline = false;

static double cpuSeconds()
{
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_utime.tv_sec + usage.ru_stime.tv_sec
        + (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1e6;
}

static long residentKb()
{
    auto* status = std::fopen("/proc/self/status", "r");
    long value = -1;
    if (status) {
        char line[256];
        while (std::fgets(line, sizeof(line), status) && std::sscanf(line, "VmRSS: %ld", &value) != 1) {}
        std::fclose(status);
    }
    return value;
}

static VstIntPtr host(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    if (opcode == audioMasterVersion)
        return 2400;
    if (opcode == audioMasterGetCurrentProcessLevel)
        return offline ? 4 : 2;
    if (opcode == audioMasterGetTime)
        return reinterpret_cast<VstIntPtr>(&clockInfo);
    return 0;
}

static std::string display(AEffect* effect, int parameter)
{
    char text[64]{};
    effect->dispatcher(effect, effGetParamDisplay, parameter, 0, text, 0);
    return text;
}

static bool editorSmoke(AEffect* effect, std::vector<uint8_t>& state)
{
    auto set = [&](int parameter, float value) { effect->setParameter(effect, parameter, value); };
    auto expect = [&](int parameter, const char* value) {
        const auto actual = display(effect, parameter);
        if (actual == value)
            return true;
        std::fprintf(stderr, "parameter %d: expected %s, got %s\n", parameter, value, actual.c_str());
        return false;
    };
    auto press = [&](int parameter, float value) {
        set(parameter, value);
        const auto deadline = Clock::now() + 1s;
        while (effect->getParameter(effect, parameter) != 0 && Clock::now() < deadline)
            std::this_thread::sleep_for(5ms);
        return expect(parameter, "Idle");
    };
    auto choose = [&](int category, const char* type) {
        set(17, category / 4.0f);
        for (int index = 0; index <= 256; ++index) {
            set(9, index / 256.0f);
            if (display(effect, 9) == type)
                return true;
        }
        std::fprintf(stderr, "could not find %s in category %d\n", type, category);
        return false;
    };
    if (!choose(2, "Clamp") || !press(18, 1) || !expect(7, "1 Clamp")
        || !press(31, 1) || !expect(7, "2 .PeakPower")
        || !press(31, 0.5f) || !expect(7, "1 Clamp"))
        return false;
    set(22, 0.875f);
    if (!press(24, 1) || display(effect, 8).find("0.75") == std::string::npos)
        return false;
    if (!choose(3, "Add") || !press(18, 1) || !expect(7, "1 Add")
        || !choose(2, "Clamp") || !press(18, 0.5f) || !expect(7, "4 .Clamp")
        || !press(19, 0.5f) || !expect(7, "2 .Clamp"))
        return false;
    set(27, 1.0f / 9);
    set(28, 7.0f / 9);
    if (!expect(30, "DMX 17") || !press(29, 1) || !expect(25, "DMX 17"))
        return false;
    void* pointer = nullptr;
    const auto size = effect->dispatcher(effect, effGetChunk, 0, 0, &pointer, 0);
    if (!pointer || size <= 0)
        return false;
    auto* bytes = static_cast<const uint8_t*>(pointer);
    state.assign(bytes, bytes + size);
    return true;
}

static bool stackSmoke(AEffect* effect)
{
    const auto tap = [&](int parameter) {
        effect->setParameter(effect, parameter, 1);
        const auto deadline = Clock::now() + 1s;
        while (effect->getParameter(effect, parameter) != 0 && Clock::now() < deadline)
            std::this_thread::sleep_for(5ms);
        return effect->getParameter(effect, parameter) == 0;
    };
    const auto expect = [&](int parameter, const char* expected) {
        const auto actual = display(effect, parameter);
        if (actual == expected)
            return true;
        std::fprintf(stderr, "stack parameter %d: expected %s, got %s\n", parameter, expected, actual.c_str());
        return false;
    };
    if (!expect(32, "> PeakPower") || !expect(33, "")
        || !tap(37) || !expect(32, "> Clamp") || !expect(33, "·   PeakPower")
        || !tap(33) || !expect(33, ">   PeakPower") || !expect(7, "2 .PeakPower")
        || !tap(36) || !expect(7, "2 .PeakPower"))
        return false;
    for (int index = 0; index < 4; ++index) {
        if (!tap(37))
            return false;
    }
    return tap(39) && expect(32, ">           PeakPower") && expect(33, "")
        && tap(38) && expect(7, "1 Clamp");
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 5)
        return 2;
    const bool web = argc == 3 && std::strcmp(argv[2], "web") == 0;
    const bool bench = argc >= 4 && std::strcmp(argv[2], "bench") == 0;
    const auto taps = bench ? std::atoi(argv[3]) : 0;
    const bool benchStudio = bench && argc == 5 && std::strcmp(argv[4], "studio") == 0;
    if (bench && (taps < 0 || taps > static_cast<int>(LegacyTapCount)))
        return 2;
    void* module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) {
        std::fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    const auto entry = reinterpret_cast<AEffect* (*)(audioMasterCallback)>(dlsym(module, "VSTPluginMain"));
    if (!entry)
        return 1;
    auto create = [&] {
        auto* effect = entry(host);
        if (!effect)
            return effect;
        effect->dispatcher(effect, effOpen, 0, 0, nullptr, 0);
        effect->dispatcher(effect, effSetSampleRate, 0, 0, nullptr, 44100);
        effect->dispatcher(effect, effSetBlockSize, 0, 128, nullptr, 0);
        effect->dispatcher(effect, effMainsChanged, 0, 1, nullptr, 0);
        return effect;
    };
    auto close = [](AEffect* effect) {
        effect->dispatcher(effect, effMainsChanged, 0, 0, nullptr, 0);
        effect->dispatcher(effect, effClose, 0, 0, nullptr, 0);
    };
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc == 3 && std::strcmp(argv[2], "stack") == 0) {
        auto* effect = create();
        if (!effect)
            return 1;
        const bool passed = effect->numParams >= 40 && stackSmoke(effect);
        close(effect);
        dlclose(module);
        if (passed)
            std::puts("Key 37 stack VST: dynamic labels, row selection, empty rows, and paging passed");
        return passed ? 0 : 1;
    }
    if (argc == 3 && std::strcmp(argv[2], "editor") == 0) {
        std::vector<uint8_t> state;
        auto* effect = create();
        if (!effect)
            return 1;
        const bool edited = editorSmoke(effect, state);
        close(effect);
        if (!edited)
            return 1;
        effect = create();
        if (!effect)
            return 1;
        const bool restored = effect->dispatcher(effect, effSetChunk, 0, state.size(), state.data(), 0)
            && display(effect, 25) == "DMX 17" && display(effect, 7) == "2 .Clamp"
            && effect->getParameter(effect, 1) == 0 && effect->getParameter(effect, 4) == 0;
        close(effect);
        if (restored)
            std::puts("Key 37 VST editor: wrap, browse, set property, add, reorder, patch, and chunk reload passed");
        else
            std::fputs("Key 37 VST editor: chunk reload failed\n", stderr);
        dlclose(module);
        return restored ? 0 : 1;
    }
    if (bench) {
        const long initialRss = residentKb();
        std::vector<AEffect*> running(taps + 1);
        for (int index = 0; index <= taps; ++index) {
            auto*& effect = running[index];
            effect = create();
            if (!effect)
                return 1;
            effect->setParameter(effect, 0, static_cast<float>(index) / LegacyTapCount);
        }
        auto* master = running.front();
        master->setParameter(master, 3, 0.0f); // Benchmark the direct Max route.
        master->setParameter(master, 1, 0.5f);
        if (benchStudio)
            master->setParameter(master, 4, 1.0f);
        clockInfo.sampleRate = 44100;
        clockInfo.flags = kVstTransportPlaying;
        float input[2][128]{}, output[2][128]{};
        float* inputs[]{input[0], input[1]};
        float* outputs[]{output[0], output[1]};
        const auto start = Clock::now();
        auto next = start;
        std::printf("bench %d %d\n", taps, benchStudio);
        const auto cpuStart = cpuSeconds();
        while (Clock::now() < start + 10s) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
            const int step = static_cast<int>(elapsed.count() / 1000) % (taps + 1);
            for (int index = 0; index <= taps; ++index) {
                const float level = index && index == step ? static_cast<float>(index) / 10.0f : 0;
                std::fill_n(input[0], 128, level);
                std::fill_n(input[1], 128, level);
                auto* effect = running[index];
                effect->processReplacing(effect, inputs, outputs, 128);
            }
            clockInfo.samplePos += 128;
            next += 2902us;
            std::this_thread::sleep_until(next);
        }
        std::printf("result %d %d %.2f %ld\n", taps, benchStudio,
            (cpuSeconds() - cpuStart) * 10.0, residentKb() - initialRss);
        for (auto* effect : running)
            close(effect);
        dlclose(module);
        return 0;
    }
    std::array<AEffect*, 5> effects{};
    for (auto*& effect : effects) {
        effect = create();
        if (!effect)
            return 1;
    }
    auto* master = effects[0];
    master->setParameter(master, 1, 0.5f);
    effects[1]->setParameter(effects[1], 0, 1.0f / LegacyTapCount);
    effects[2]->setParameter(effects[2], 0, 2.0f / LegacyTapCount);
    effects[3]->setParameter(effects[3], 0, 1.0f / LegacyTapCount);
    effects[4]->setParameter(effects[4], 3, 1.0f / 3.0f);
    clockInfo.sampleRate = 44100;
    clockInfo.flags = kVstTransportPlaying;
    float input[2][128]{}, output[2][128]{};
    float* inputs[]{input[0], input[1]};
    float* outputs[]{output[0], output[1]};
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (web) {
        master->setParameter(master, 3, 1.0f);
        master->setParameter(master, 4, 1.0f);
        std::printf("code %d\n", int(std::lround(master->getParameter(master, 5) * 9999.0f)));
    }
    const auto start = Clock::now();
    auto next = start;
    int previousPhase = -1;
    unsigned mismatches = 0;
    bool reloaded = false;
    bool rearmed = false;
    while (Clock::now() < start + (web ? 28s : 14s)) {
        const auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        const int phase = static_cast<int>(elapsed / 2.0);
        if (web && elapsed >= 20.0 && !reloaded) {
            for (int index = 0; index < 3; ++index) {
                auto*& effect = effects[index];
                void* pointer = nullptr;
                const auto size = effect->dispatcher(effect, effGetChunk, 0, 0, &pointer, 0);
                if (!pointer || size <= 0)
                    return 1;
                std::vector<uint8_t> copy(static_cast<uint8_t*>(pointer), static_cast<uint8_t*>(pointer) + size);
                close(effect);
                effect = create();
                if (!effect || !effect->dispatcher(effect, effSetChunk, 0, size, copy.data(), 0)
                    || effect->getParameter(effect, 0) != static_cast<float>(index) / LegacyTapCount
                    || effect->getParameter(effect, 1) != 0 || effect->getParameter(effect, 4) != 0)
                    return 1;
            }
            master = effects[0];
            reloaded = true;
            next = Clock::now();
            std::puts("reloaded both tap roles and Master with lighting and Studio off");
        }
        if (web && elapsed >= 22.0 && !rearmed) {
            master->setParameter(master, 1, 0.5f);
            rearmed = true;
            std::puts("rearmed");
        }
        if (!web && phase != previousPhase) {
            std::printf("phase %d\n", phase);
            previousPhase = phase;
            master->setParameter(master, 3, phase == 0 ? 1.0f / 3.0f : (phase == 1 ? 2.0f / 3.0f : 0.0f));
            offline = phase == 6;
            if (phase == 1)
                effects[4]->setParameter(effects[4], 1, 0.5f);
        }
        for (std::size_t i = 0; i < effects.size(); ++i) {
            if (web ? i >= 3 : ((i == 2 && phase >= 3) || (i == 3 && phase != 4)))
                continue;
            const float value = std::array<float,5>{0,0.2f,0.6f,0.9f,0.0f}[i];
            for (auto& channel : input)
                for (auto& sample : channel)
                    sample = value;
            auto* effect = effects[i];
            effect->processReplacing(effect, inputs, outputs, 128);
            for (const auto& channel : output)
                for (const auto sample : channel)
                    mismatches += sample != value;
        }
        clockInfo.samplePos += 128;
        next += 2902us;
        std::this_thread::sleep_until(next);
    }
    for (auto* effect : effects)
        close(effect);
    dlclose(module);
    std::printf("Pass-through mismatches %u\n", mismatches);
    return mismatches != 0;
}
