#include "../../sdk/framework/mpc_vst2_abi.h"
#include "editor_socket_linux.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <string>
#include <thread>
#include <vector>

// Run against an isolated ARM Session binary with its Pocket socket renamed to
// schema.pocket.session.t2, so test events never reach the running MPC project.
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using pocket::SelectionKind;
static constexpr int Block = 7, Title = 62, Arm = 1259, Connected = 1261;
static constexpr int Cursor = 1262, PickerTarget = 1323, PickerOpen = 1324;
static VstTimeInfo transport{};
static std::atomic<unsigned> notifications{}, redraws{};

VstIntPtr host(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    switch (op) {
    case audioMasterVersion: return 2400;
    case audioMasterGetTime: return reinterpret_cast<VstIntPtr>(&transport);
    case audioMasterGetCurrentProcessLevel: return 2;
    case audioMasterAutomate: ++notifications; break;
    case audioMasterUpdateDisplay: ++redraws; break;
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
    const bool profileStopped = argc == 3 && std::string(argv[2]) == "--stopped";
    if (argc != 2 && !profileStopped) return 2;
    setenv("MPC_PLUGIN_FOLDER", "/tmp/schema-session-live-test", 1);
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
    for (int move = 0; move < 8; ++move) {
        const float prior = get(Block);
        press(move % 2 == 0 ? 9 : 1);
        check(get(Block) != prior, "Cursor moves between parent and input");
    }
    std::printf("Eight block moves: %u parameter notifications, %u display updates\n",
                notifications.load(), redraws.load());

    const auto originalTitle = title();
    event(0, true);
    press(5);
    event(0, false);
    check(get(PickerOpen) > 0.9, "Live Exchange opens the picker");
    check(get(PickerTarget) > 0.59 && get(PickerTarget) < 0.61,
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
