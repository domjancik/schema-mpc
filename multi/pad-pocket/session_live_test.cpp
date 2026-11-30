#include "../../sdk/framework/mpc_vst2_abi.h"
#include "editor_socket_linux.h"
#include "../meter_sources.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dlfcn.h>
#include <string>
#include <thread>
#include <vector>
#include <arpa/inet.h>

// Run against an isolated ARM Session binary with its Pocket socket renamed to
// schema.pocket.session.t2, so test events never reach the running MPC project.
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using pocket::SelectionKind;
static constexpr int Block = 7, Title = 62, Arm = 1259, Connected = 1261;
static constexpr int Cursor = 1262, PickerTarget = 1323, PickerOpen = 1324;
static VstTimeInfo transport{};
static std::atomic<unsigned> notifications{}, redraws{};
static std::atomic<bool> stallNextPaint{false};

VstIntPtr host(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    switch (op) {
    case audioMasterVersion: return 2400;
    case audioMasterGetTime: return reinterpret_cast<VstIntPtr>(&transport);
    case audioMasterGetCurrentProcessLevel: return 2;
    case audioMasterAutomate: ++notifications; break;
    case audioMasterUpdateDisplay:
        ++redraws;
        if (stallNextPaint.exchange(false)) std::this_thread::sleep_for(180ms);
        break;
    }
    return 0;
}

void check(bool ok, const char* description)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", description);
    if (!ok) std::exit(1);
}

int main(int argc, char** argv)
{
    const std::string option = argc == 3 ? argv[2] : "";
    const bool artnet = option == "--artnet" || option == "--artnet-baseline";
    const bool baseline = option == "--baseline" || option == "--artnet-baseline";
    const bool profileValues = option == "--profile-values";
    const bool drivers = option == "--drivers";
    const bool addFixture = option == "--add-fixture";
    const bool profileStopped = argc == 3 && std::string(argv[2]) == "--stopped";
    if (argc != 2 && !profileStopped && !baseline && !artnet && !profileValues && !drivers && !addFixture) return 2;
    if (artnet && !std::getenv("MPC_PLUGIN_FOLDER")) return 2;
    setenv("MPC_PLUGIN_FOLDER", "/tmp/schema-session-live-test", 0);
    auto* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) { std::puts(dlerror()); return 1; }
    using Entry = AEffect* (*)(audioMasterCallback);
    auto entry = reinterpret_cast<Entry>(dlsym(library, "VSTPluginMain"));
    auto* plugin = entry ? entry(host) : nullptr;
    check(plugin && plugin->numParams > PickerOpen, "Session loaded");
    plugin->dispatcher(plugin, effOpen, 0, 0, nullptr, 0);
    plugin->dispatcher(plugin, effSetSampleRate, 0, 0, nullptr, 44100);
    plugin->dispatcher(plugin, effSetBlockSize, 0, 128, nullptr, 0);
    plugin->dispatcher(plugin, effMainsChanged, 0, 1, nullptr, 0);
    const auto get = [&](int index) { return plugin->getParameter(plugin, index); };
    const auto display = [&](int parameter) {
        char text[128]{};
        plugin->dispatcher(plugin, effGetParamDisplay, parameter, 0, text, 0);
        return std::string(text);
    };
    const auto title = [&] { return display(Title); };
    if (addFixture) {
        constexpr int Value = 82, PatchStatus = 320, FixtureCount = 899, AddFixture = 908;
        const auto awaitLabel = [&](int parameter, const char* expected) {
            for (int tries = 0; tries < 80; ++tries) {
                if (display(parameter) == expected) return true;
                std::this_thread::sleep_for(10ms);
            }
            std::printf("Unexpected display: %s\n", display(parameter).c_str());
            return false;
        };
        check(awaitLabel(FixtureCount, "1"), "Fresh Session has one fixture");
        plugin->setParameter(plugin, Value, .25f);
        check(awaitLabel(Value, "2"), "Peak Power slot edit commits before opening Patch");
        plugin->setParameter(plugin, AddFixture, 1);
        check(awaitLabel(PatchStatus, "Fixture added"), "Add fixture works after a stack edit");
        check(awaitLabel(FixtureCount, "2"), "Second fixture appears");
        check(awaitLabel(Value, "0"), "New fixture defaults to its own audio");
        plugin->dispatcher(plugin, effMainsChanged, 0, 0, nullptr, 0);
        plugin->dispatcher(plugin, effClose, 0, 0, nullptr, 0);
        return 0;
    }
    pocket::EditorSender pads("schema.pocket.session.t2");
    for (int attempt = 0; attempt < 30 && !pads.send({SelectionKind::Present, 0}); ++attempt)
        std::this_thread::sleep_for(20ms);
    std::this_thread::sleep_for(80ms);
    check(get(Connected) == 1.0f, "Isolated Pocket connected");
    plugin->setParameter(plugin, Arm, 1);
    auto event = [&](int pad, bool down) {
        if (!pads.send({SelectionKind::Pad, static_cast<unsigned char>(pad), down}))
            check(false, "Pocket event sent");
    };
    auto press = [&](int pad) {
        if (!pads.send({SelectionKind::Present, 0}))
            check(false, "Pocket heartbeat sent");
        event(pad, true);
        event(pad, false);
        std::this_thread::sleep_for(80ms);
    };
    auto author = [&] {
        event(12, true);
        press(3);
        event(12, false);
    };

    author();
    check(get(Cursor) > 0, "Author can start with transport stopped");
    notifications = 0;
    redraws = 0;
    for (int i = 0; i < 6; ++i) press(5);
    std::printf("Stopped boundary moves: %u parameter notifications, %u display updates\n",
                notifications.load(), redraws.load());

    transport.flags = kVstTempoValid | (profileStopped ? 0 : kVstTransportPlaying);
    transport.tempo = 120;
    transport.sampleRate = 44100;
    std::atomic<bool> done{false}, audioChanged{false};
    std::vector<double> callbackUs;
    callbackUs.reserve(4096);
    std::thread audio([&] {
        std::array<float, 128> left{}, right{}, outLeft{}, outRight{};
        left[30] = 0.5f;
        right[60] = -0.25f;
        float* inputs[]{left.data(), right.data()};
        float* outputs[]{outLeft.data(), outRight.data()};
        auto deadline = Clock::now();
        do {
            const auto start = Clock::now();
            plugin->processReplacing(plugin, inputs, outputs, left.size());
            callbackUs.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
            if (left != outLeft || right != outRight) audioChanged = true;
            deadline += 2902us;
            std::this_thread::sleep_until(deadline);
        } while (!done);
    });
    std::this_thread::sleep_for(100ms);
    check(get(Cursor) > 0, "Author stays active with audio processing");
    press(2);
    check(get(Cursor) == 0, "Back exits Author during playback");
    author();
    check(get(Cursor) > 0, "Author can start during playback");
    const float previousBlock = get(Block);
    event(0, true);
    press(1);
    event(0, false);
    check(get(PickerOpen) > 0.9 && get(PickerTarget) > 0, "Live Add opens the input picker");
    press(4);
    check(get(PickerOpen) == 0 && get(Block) != previousBlock && !title().empty(),
          "Live Add selects the inserted block");
    const auto value = [&] { return std::stod(display(82)); };
    const double before = value();
    press(10);
    press(before < 0.9 ? 1 : 9);
    check(value() != before, "Author can change the selected parameter during playback");
    press(10);
    notifications = 0;
    redraws = 0;
    std::array<double, 20> selectionMs{};
    for (int move = 0; move < static_cast<int>(selectionMs.size()); ++move) {
        const float prior = get(Block);
        const int pad = move % 2 == 0 ? 9 : 1;
        const auto start = Clock::now();
        event(pad, true);
        event(pad, false);
        while (get(Block) == prior && Clock::now() - start < 180ms)
            std::this_thread::sleep_for(1ms);
        selectionMs[move] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        check(get(Block) != prior, "Cursor moves between parent and input");
        if (move % 10 == 0)
            check(pads.send({SelectionKind::Present, 0}), "Pocket heartbeat sent");
        std::this_thread::sleep_for(47ms);
    }
    std::sort(selectionMs.begin(), selectionMs.end());
    std::printf("Twenty block moves: %u parameter notifications, %u display updates\n",
                notifications.load(), redraws.load());
    std::printf("Pad-to-selection median %.2f ms, p95 %.2f ms, max %.2f ms\n",
                selectionMs[10], selectionMs[18], selectionMs.back());
    if (!baseline) {
        check(notifications < 1250, "Cursor moves avoid invalidating unchanged cards");
        check(selectionMs[18] < 16, "Pocket input wakes the editor between lighting ticks");
    }
    if (artnet) {
        // The isolated binary uses a distinct local meter bus and ownership
        // file. Its target.txt must point to 127.0.0.2 on test universe 99.
        const int receiver = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        sockaddr_in endpoint{};
        endpoint.sin_family = AF_INET;
        endpoint.sin_addr.s_addr = htonl(0x7f000002);
        endpoint.sin_port = htons(6454);
        check(receiver >= 0 && bind(receiver, reinterpret_cast<sockaddr*>(&endpoint), sizeof(endpoint)) == 0,
              "Isolated Art-Net receiver bound");
        plugin->setParameter(plugin, 3, 1.f / 3.f); // Tap 1
        plugin->setParameter(plugin, 1, .5f); // On
        sockaddr_un meter{};
        meter.sun_family = AF_UNIX;
        constexpr char bus[] = "\0schema-meter-session-t9";
        std::memcpy(meter.sun_path, bus, sizeof(bus) - 1);
        const int sender = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        check(sender >= 0, "Isolated meter sender opened");
        const MeterPacket fixture{1, 10, .5f, .25f};
        std::vector<Clock::time_point> packets;
        bool allLit = true;
        const auto start = Clock::now();
        auto nextMeter = start;
        bool stallSent = false;
        while (Clock::now() - start < 1060ms) {
            const auto now = Clock::now();
            if (now >= nextMeter) {
                sendto(sender, &fixture, sizeof(fixture), MSG_DONTWAIT,
                       reinterpret_cast<const sockaddr*>(&meter),
                       offsetof(sockaddr_un, sun_path) + sizeof(bus) - 1);
                nextMeter = now + 20ms;
            }
            if (!stallSent && now - start >= 590ms && packets.size() >= 3) {
                stallNextPaint = true;
                event(9, true);
                event(9, false);
                stallSent = true;
            }
            unsigned char packet[530]{};
            if (recv(receiver, packet, sizeof(packet), MSG_DONTWAIT) >= 20 &&
                std::memcmp(packet, "Art-Net\0", 8) == 0 && packet[14] == 99 && packet[15] == 0 &&
                now - start >= 460ms) {
                packets.push_back(now);
                if (packet[18] != 128) allLit = false;
            }
            std::this_thread::sleep_for(1ms);
        }
        plugin->setParameter(plugin, 1, 0);
        close(sender);
        close(receiver);
        check(stallSent && !stallNextPaint && packets.size() > 5, "Art-Net sampled across an editor stall");
        double worstGap = 0;
        for (size_t index = 1; index < packets.size(); ++index)
            worstGap = std::max(worstGap, std::chrono::duration<double, std::milli>(
                packets[index] - packets[index - 1]).count());
        std::printf("Art-Net: %zu packets during forced editor stall, worst gap %.2f ms\n",
                    packets.size(), worstGap);
        check(allLit, "Art-Net holds the previous channel value throughout the stall");
        if (!baseline)
            check(worstGap < 80, "Art-Net still transmits while the editor is blocked");
        press(1);
    }

    const auto originalTitle = title();
    event(0, true);
    press(5);
    event(0, false);
    check(get(PickerOpen) > 0.9, "Live Exchange opens the picker");
    check(std::abs(get(PickerTarget) - (baseline ? 0.6f : 0.5f)) < 0.01f,
          "Picker shows an exchange target");
    press(2);
    const auto candidate = display(1267 + 3 * 4);
    press(4);
    std::printf("Exchange: %s -> %s (picked %s, picker %.2f, block %.3f)\n",
                originalTitle.c_str(), title().c_str(), candidate.c_str(), get(PickerOpen), get(Block));
    check(get(PickerOpen) == 0 && get(Cursor) > 0 && title() != originalTitle,
          "Live Exchange changes the block and returns to Author");
    event(8, true);
    press(5);
    event(8, false);
    check(get(Block) == previousBlock, "Live Delete returns to the remaining block");
    if (!baseline) {
        const auto edit = [&](int pad) {
            event(0, true);
            press(pad);
            event(0, false);
        };
        const auto parent = title();
        edit(1);
        press(4);
        check(title() == "Constant", "Edit Up on a leaf adds its first input above");
        press(9);
        check(title() == parent, "Down returns from the input to its parent");
        edit(1);
        check(get(PickerOpen) > 0.9 && get(PickerTarget) == 1 && get(Block) == previousBlock &&
              display(Title) == "Constant" && get(1325) > 0,
              "Edit Up keeps the cursor on the parent and names and marks the input to lift");
        press(4);
        check(get(PickerOpen) == 0 && title() != parent && title() != "Constant", "Lift selects its new wrapper");
        press(1);
        check(title() == "Constant", "The lifted input is above the new wrapper");
        press(9);
        press(9);
        check(title() == parent, "The lifted branch still leads to its parent");
        edit(9);
        check(get(PickerOpen) > 0.9 && std::abs(get(PickerTarget) - 2.f / 6) < 0.01f &&
              get(Block) == previousBlock && title() == parent,
              "Edit Down targets the block under the cursor");
        press(4);
        check(get(PickerOpen) == 0 && get(Block) == previousBlock && title() != parent,
              "Insert below selects the new root");
        press(1);
        check(title() == parent, "The original root and its branch sit above the new block");

        // These are the VST parameters bound to the first hardware column in
        // both Q-Link maps. Exercise them after editing with the Pocket.
        const auto knob = [&](int parameter, float level) {
            plugin->setParameter(plugin, parameter, level);
            std::this_thread::sleep_for(90ms);
        };
        knob(174, 0);
        check(get(Block) == previousBlock && title() != parent && get(Cursor) == 0,
              "Q1 moves the selection and hands editing back from the Pocket");
        const auto field = display(81);
        knob(134, .85f);
        check(display(81) != field, "Q2 selects another property");
        const auto previous = value();
        knob(82, previous > .5 ? .25f : .75f);
        check(std::abs(value() - previous) > .1, "Q3 changes the selected property");
        check(get(84) > 0, "Q4 starts after the input");
        knob(176, 0);
        check(get(84) == 0, "Q4 moves to the first input slot");
        if (drivers) {
            constexpr int Drive = 543, Mapping = 542, End = 546, Panel = 1327, Scope = 1328;
            constexpr int Crumb = 1330, Range = 1332, Audio = 1335, Tap1 = 1340, Done = 547;
            const auto owner = title();
            knob(Drive, 1);
            check(get(Panel) > 0, "Drive opens source chooser");
            knob(Audio, 1);
            knob(Tap1, 1);
            check(get(Scope) == 1 && title() == "AttackDecay", "Audio Tap opens a driver grid");
            check(get(Mapping) == 1, "Audio Tap opens quick output range");
            check(display(1350).find(owner) != std::string::npos, "Range labels the driven owner");
            knob(1348, 1);
            check(get(182) > 0, "Range start opens exact numeric entry");
            for (const int key : {184, 195, 186, 189, 197}) knob(key, 1);
            check(get(182) == 0 && display(545) == "0.250", "Exact entry changes the start endpoint");
            const float initialEnd = get(End);
            knob(176, .1f);
            check(get(End) != initialEnd, "Q4 edits the range end while transport runs");
            knob(Done, 1);
            check(get(Mapping) == 0 && get(Scope) == 1, "Done retains the current driver scope");
            knob(Range, 1);
            check(get(Mapping) == 1 && get(End) != initialEnd, "Range reopens with the edited endpoint");
            knob(Done, 1);
            knob(Crumb, 1);
            check(get(Scope) == 0 && title() == owner, "Breadcrumb returns to the owning block");
            author();
            press(10);
            event(12, true);
            press(5);
            event(12, false);
            check(get(Mapping) == 1, "Pocket Shift + center opens quick output range");
            press(6);
            press(5);
            press(0);
            press(14);
            press(11);
            event(0, true);
            std::this_thread::sleep_for(80ms);
            check(pads.send({SelectionKind::Absolute, 0, 64}), "Pocket sends MiniLab value");
            std::this_thread::sleep_for(100ms);
            event(0, false);
            knob(Drive, 1);
            check(get(Mapping) == 1 && std::abs(get(End) - 64.f / 127) < .02f,
                  "Pocket and MiniLab adjust the mapped range endpoint");
            knob(Done, 1);
        }
        if (profileValues) {
            const auto processCpu = [] {
                timespec now{};
                clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
                return now.tv_sec + now.tv_nsec * 1e-9;
            };
            std::array<double, 40> latency{};
            notifications = 0;
            const auto started = Clock::now();
            const double cpuStarted = processCpu();
            for (size_t i = 0; i < latency.size(); ++i) {
                const double previous = value();
                const float position = get(82) > .5f ? .15f : .85f;
                const auto pressed = Clock::now();
                plugin->setParameter(plugin, 82, position);
                while (std::abs(value() - previous) < .1 && Clock::now() - pressed < 160ms)
                    std::this_thread::sleep_for(1ms);
                latency[i] = std::chrono::duration<double, std::milli>(Clock::now() - pressed).count();
                if (std::abs(value() - previous) < .1)
                    std::printf("Value sweep sample %zu: %s, %.3f to %.3f (dial %.2f)\n",
                                i, display(81).c_str(), previous, value(), position);
                check(std::abs(value() - previous) >= .1, "Value committed");
                std::this_thread::sleep_until(pressed + 61ms);
            }
            std::sort(latency.begin(), latency.end());
            const auto seconds = std::chrono::duration<double>(Clock::now() - started).count();
            const double cpu = 100. * (processCpu() - cpuStarted) / seconds;
            std::printf("Value sweep: p50 %.2f ms, p95 %.2f ms, max %.2f ms; %.2f%% of one core; %u notifications\n",
                        latency[20], latency[37], latency.back(), cpu, notifications.load());
        }
    }
    done = true;
    audio.join();
    check(!audioChanged, "Audio pass-through is sample-identical during editing");
    std::sort(callbackUs.begin(), callbackUs.end());
    std::printf("Audio callback (%zu blocks): median %.2f us, p95 %.2f us, max %.2f us\n",
                callbackUs.size(), callbackUs[callbackUs.size() / 2],
                callbackUs[callbackUs.size() * 95 / 100], callbackUs.back());
    plugin->dispatcher(plugin, effMainsChanged, 0, 0, nullptr, 0);
    plugin->dispatcher(plugin, effClose, 0, 0, nullptr, 0);
}
