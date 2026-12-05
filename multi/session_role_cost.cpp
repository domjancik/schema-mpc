#include "../sdk/framework/mpc_vst2_abi.h"
#include "meter_sources.h"

constexpr unsigned LegacyTapCount = 8;
constexpr char LegacyMeterBusName[] = "\0schema-meter-session-v1";
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

// Linux VST host for measuring the cost of Session instances without changing
// the MPC project. Run with a renamed Pocket socket and meter bus.
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
static VstTimeInfo timeInfo{};
static constexpr char TestBus[] = "\0schema-meter-session-m7";

static VstIntPtr host(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    switch (opcode) {
    case audioMasterVersion: return 2400;
    case audioMasterGetTime: return reinterpret_cast<VstIntPtr>(&timeInfo);
    case audioMasterGetCurrentProcessLevel: return 2;
    default: return 0;
    }
}

struct Footprint {
    long rss = 0, pss = 0, privateKb = 0, voluntary = 0;
    unsigned threads = 0;
};

static Footprint footprint()
{
    Footprint value;
    auto* maps = std::fopen("/proc/self/smaps_rollup", "r");
    if (!maps) { std::perror("smaps_rollup"); std::exit(1); }
    char line[256]{};
    while (std::fgets(line, sizeof(line), maps)) {
        long measure = 0;
        if (std::sscanf(line, "Rss: %ld", &measure) == 1) value.rss = measure;
        if (std::sscanf(line, "Pss: %ld", &measure) == 1) value.pss = measure;
        if (std::sscanf(line, "Private_Clean: %ld", &measure) == 1 ||
            std::sscanf(line, "Private_Dirty: %ld", &measure) == 1) value.privateKb += measure;
    }
    std::fclose(maps);
    auto* tasks = opendir("/proc/self/task");
    if (!tasks) { std::perror("task"); std::exit(1); }
    while (auto* entry = readdir(tasks)) {
        if (entry->d_name[0] == '.') continue;
        ++value.threads;
        char filename[300]{};
        std::snprintf(filename, sizeof(filename), "/proc/self/task/%s/status", entry->d_name);
        if (auto* status = std::fopen(filename, "r")) {
            while (std::fgets(line, sizeof(line), status)) {
                long count = 0;
                if (std::sscanf(line, "voluntary_ctxt_switches: %ld", &count) == 1)
                    value.voluntary += count;
            }
            std::fclose(status);
        }
    }
    closedir(tasks);
    return value;
}

static double cpu()
{
    timespec now{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
    return now.tv_sec + now.tv_nsec * 1e-9;
}

int main(int argc, char** argv)
{
    if (argc != 4) return 2;
    const int taps = std::atoi(argv[2]);
    const bool master = std::strcmp(argv[3], "master") == 0;
    if (taps < 0 || taps > static_cast<int>(LegacyTapCount)) return 2;
    setenv("MPC_PLUGIN_FOLDER", "/tmp/schema-role-cost-no-content", 1);

    const auto unloaded = footprint();
    auto* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) { std::puts(dlerror()); return 1; }
    auto create = reinterpret_cast<AEffect* (*)(audioMasterCallback)>(dlsym(library, "VSTPluginMain"));
    if (!create) return 1;
    const auto loaded = footprint();

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, TestBus, sizeof(TestBus) - 1);
    const int sink = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (sink < 0 || bind(sink, reinterpret_cast<sockaddr*>(&address),
                        offsetof(sockaddr_un, sun_path) + sizeof(TestBus) - 1) != 0) {
        std::perror("meter sink");
        return 1;
    }
    std::vector<AEffect*> instances;
    const auto constructing = Clock::now();
    for (int role = master ? 0 : 1; role <= taps; ++role) {
        auto* effect = create(host);
        if (!effect) return 1;
        effect->dispatcher(effect, effOpen, 0, 0, nullptr, 0);
        effect->setParameter(effect, 0, static_cast<float>(role) / LegacyTapCount);
        effect->dispatcher(effect, effSetSampleRate, 0, 0, nullptr, 44100);
        effect->dispatcher(effect, effSetBlockSize, 0, 128, nullptr, 0);
        effect->dispatcher(effect, effMainsChanged, 0, 1, nullptr, 0);
        if (effect->getParameter(effect, 0) != static_cast<float>(role) / LegacyTapCount) return 1;
        instances.push_back(effect);
    }
    const double constructMs = std::chrono::duration<double, std::milli>(Clock::now() - constructing).count();
    if (std::strcmp(argv[3], "cycle") == 0) {
        if (instances.size() != 1) return 2;
        const auto expectThreads = [](unsigned expected) {
            const auto until = Clock::now() + 2s;
            do {
                if (footprint().threads == expected) return true;
                std::this_thread::sleep_for(25ms);
            } while (Clock::now() < until);
            std::fprintf(stderr, "Expected %u threads, observed %u\n", expected, footprint().threads);
            return false;
        };
        auto* effect = instances.front();
        const bool okay = expectThreads(2) &&
            (effect->setParameter(effect, 0, 0), expectThreads(4)) &&
            (effect->setParameter(effect, 0, 1.f / LegacyTapCount), expectThreads(2));
        effect->dispatcher(effect, effClose, 0, 0, nullptr, 0);
        close(sink);
        if (okay) std::puts("PASS Tap → Master → Tap worker lifecycle");
        return okay ? 0 : 1;
    }
    auto sample = [&](const char* phase, auto work) {
        std::this_thread::sleep_for(250ms);
        const auto startMemory = footprint();
        const auto start = Clock::now();
        const auto startCpu = cpu();
        const unsigned packets = work(start);
        const auto endCpu = cpu();
        const auto end = Clock::now();
        const auto endMemory = footprint();
        const double seconds = std::chrono::duration<double>(end - start).count();
        std::printf("%d,%d,%s,%ld,%ld,%ld,%ld,%ld,%u,%.2f,%.2f,%.2f,%u\n",
                    taps, master, phase, unloaded.pss, loaded.pss,
                    endMemory.rss, endMemory.pss, endMemory.privateKb, endMemory.threads,
                    100 * (endCpu - startCpu) / seconds,
                    (endMemory.voluntary - startMemory.voluntary) / seconds, constructMs, packets);
    };
    sample("idle", [](auto start) { std::this_thread::sleep_until(start + 3500ms); return 0u; });
    timeInfo.sampleRate = 44100;
    timeInfo.flags = kVstTransportPlaying;
    timeInfo.tempo = 120;
    float input[2][128]{}, output[2][128]{};
    for (auto& channel : input) for (auto& frame : channel) frame = .33f;
    float* inputs[]{input[0], input[1]};
    float* outputs[]{output[0], output[1]};
    sample("playing", [&](auto start) {
        auto next = start;
        unsigned packets = 0, roles = 0;
        const int limit = taps ? (1 << taps) - 1 : 0;
        do {
            for (auto* effect : instances)
                effect->processReplacing(effect, inputs, outputs, 128);
            timeInfo.samplePos += 128;
            MeterPacket packet{};
            for (int read = 0; read <= static_cast<int>(LegacyTapCount); ++read) {
                if (recv(sink, &packet, sizeof(packet), MSG_DONTWAIT) != sizeof(packet)) break;
                if (packet.slot >= 1 && packet.slot <= LegacyTapCount && packet.peak > .32f && packet.peak < .34f) {
                    ++packets;
                    roles |= 1 << (packet.slot - 1);
                }
            }
            next += 2902us;
            std::this_thread::sleep_until(next);
        } while (Clock::now() < start + 3500ms);
        if (roles != static_cast<unsigned>(limit)) { std::fputs("Missing live Tap packets\n", stderr); std::exit(1); }
        return packets;
    });
    for (auto* effect : instances) effect->dispatcher(effect, effClose, 0, 0, nullptr, 0);
    close(sink);
}
