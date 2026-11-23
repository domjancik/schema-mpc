#include "mpc_vst2_abi.h"
#include "meter_sources.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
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

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 5)
        return 2;
    const bool web = argc == 3 && std::strcmp(argv[2], "web") == 0;
    const bool bench = argc >= 4 && std::strcmp(argv[2], "bench") == 0;
    const auto taps = bench ? std::atoi(argv[3]) : 0;
    const bool benchStudio = bench && argc == 5 && std::strcmp(argv[4], "studio") == 0;
    if (bench && (taps < 0 || taps > static_cast<int>(TapCount)))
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
    if (bench) {
        const long initialRss = residentKb();
        std::vector<AEffect*> running(taps + 1);
        for (int index = 0; index <= taps; ++index) {
            auto*& effect = running[index];
            effect = create();
            if (!effect)
                return 1;
            effect->setParameter(effect, 0, static_cast<float>(index) / TapCount);
        }
        auto* master = running.front();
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
    effects[1]->setParameter(effects[1], 0, 1.0f / TapCount);
    effects[2]->setParameter(effects[2], 0, 2.0f / TapCount);
    effects[3]->setParameter(effects[3], 0, 1.0f / TapCount);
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
                    || effect->getParameter(effect, 0) != static_cast<float>(index) / TapCount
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
