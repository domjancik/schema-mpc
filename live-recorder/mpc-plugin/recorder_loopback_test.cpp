#include "mpc_vst2_abi.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <poll.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

void check(bool ok, const char* message)
{
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

VstIntPtr host(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    return opcode == audioMasterVersion ? 2400 : 0;
}

std::string display(AEffect* effect, int id, int opcode = effGetParamDisplay)
{
    char buffer[128]{};
    effect->dispatcher(effect, opcode, id, 0, buffer, 0);
    return buffer;
}

int parameter(AEffect* effect, const char* name)
{
    for (int i = 0; i < effect->numParams; ++i)
        if (display(effect, i, effGetParamName) == name)
            return i;
    check(false, name);
    return -1;
}

template<class Predicate>
bool eventually(Predicate predicate, std::chrono::seconds timeout = 3s)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do {
        if (predicate()) return true;
        std::this_thread::sleep_for(20ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

struct FakeDesktop {
    explicit FakeDesktop(int fd) : socket(fd) {}
    ~FakeDesktop()
    {
        exit = true;
        if (worker.joinable()) worker.join();
    }

    void listen()
    {
        worker = std::thread([this] {
            while (!exit) {
                pollfd input{socket, POLLIN, 0};
                if (poll(&input, 1, 25) <= 0) continue;
                sockaddr_in source{};
                socklen_t length = sizeof(source);
                std::array<uint8_t, 32> request{};
                if (recvfrom(socket, request.data(), request.size(), 0,
                             reinterpret_cast<sockaddr*>(&source), &length) != 24) continue;
                if (!online) continue;
                check(std::memcmp(request.data(), "SRQ1", 4) == 0 && request[5] == 0 && (request[6] || request[7]),
                      "request framing and nonzero ID");
                for (int i = 0; i < 16; ++i)
                    check(request[8 + i] == i, "request token");
                const int command = request[4];
                check(command <= 5, "supported request");
                ++counts[command];
                std::vector<uint8_t> response{'S', 'R', 'S', '1', request[4], 0, request[6], request[7]};
                if (command < 4) {
                    if (command == 1) state = 1;
                    if (command == 2) state = 3;
                    if (command == 3) ++markers;
                    const std::string status = std::to_string(state) + (state ? "|72|1500|3|" : "|72|600|3|") +
                        std::to_string(markers) + "|loopback_take|desktop fixture";
                    response.insert(response.end(), status.begin(), status.end());
                } else {
                    for (int i = 0; i < 96; ++i)
                        response.push_back(static_cast<uint8_t>((i + command - 4) % 4));
                }
                // A stray prior response is delivered first and must never be accepted.
                response[6] ^= 1;
                response[5] = 2;
                sendto(socket, response.data(), response.size(), 0, reinterpret_cast<sockaddr*>(&source), length);
                response[6] ^= 1;
                response[5] = 0;
                sendto(socket, response.data(), response.size(), 0, reinterpret_cast<sockaddr*>(&source), length);
            }
        });
    }

    int socket;
    std::array<std::atomic<unsigned>, 6> counts{};
    std::atomic<bool> online{true};
    std::atomic<bool> exit{false};
    std::thread worker;
    int state = 0;
    int markers = 0;
};

} // namespace

int main(int argc, char** argv)
{
    check(argc == 2, "supply a Linux VST shared library");
    const int sock = socket(AF_INET, SOCK_DGRAM, 0);
    check(sock >= 0, "open fake desktop socket");
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    check(bind(sock, reinterpret_cast<sockaddr*>(&local), sizeof local) == 0, "bind ephemeral loopback UDP");
    socklen_t length = sizeof local;
    check(getsockname(sock, reinterpret_cast<sockaddr*>(&local), &length) == 0, "read bound port");
    char path[] = "/tmp/schema-recorder-test.XXXXXX";
    check(mkdtemp(path) != nullptr, "temporary config directory");
    const auto content = std::filesystem::path(path) / "Content";
    std::filesystem::create_directory(content);
    {
        std::ofstream config(content / "recorder-remote.txt");
        config << "127.0.0.1 " << ntohs(local.sin_port) << " 000102030405060708090a0b0c0d0e0f\n";
    }
    setenv("MPC_PLUGIN_FOLDER", path, 1);

    {
        FakeDesktop desktop(sock);
        desktop.listen();
        void* module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        if (!module) std::fprintf(stderr, "%s\n", dlerror());
        check(module, "load Linux VST");
        auto create = reinterpret_cast<AEffect* (*)(audioMasterCallback)>(dlsym(module, "VSTPluginMain"));
        check(create, "resolve VST entry");
        AEffect* effect = create(host);
        check(effect && effect->magic == kEffectMagic, "instantiate VST");
        effect->dispatcher(effect, effOpen, 0, 0, nullptr, 0);
        effect->dispatcher(effect, effSetBlockSize, 0, 4, nullptr, 0);
        effect->dispatcher(effect, effSetSampleRate, 0, 0, nullptr, 48000);
        effect->dispatcher(effect, effMainsChanged, 0, 1, nullptr, 0);
        const auto read = [&](const char* name) { return display(effect, parameter(effect, name)); };
        const auto raw = [&](const char* name) { return effect->getParameter(effect, parameter(effect, name)); };
        const auto change = [&](const char* name, float value) {
            effect->setParameter(effect, parameter(effect, name), value);
        };
        const auto action = [&](const char* name) { change("Enable actions", 1); change(name, 1); };
        check(eventually([&] { return read("Connection") == "Connected"; }), "link and status");
        check(read("Take") == "loopback_take" && read("Elapsed") == "00:01:12", "take metadata");
        check(raw("Preview rate") == 0 && desktop.counts[4] == 0 && desktop.counts[5] == 0, "preview defaults off");
        check(raw("Zoom peak") == 0.6f, "remote Zoom meter");
        check(read("USB-DMX") == "Inactive", "source mask");

        change("Start recording", 1);
        check(eventually([&] { return raw("Start recording") == 0; }), "disarmed action resets");
        check(desktop.counts[1] == 0, "disarmed action never sent");
        action("Start recording");
        check(eventually([&] { return read("Take state") == "Recording"; }), "armed start");
        check(eventually([&] { return raw("Zoom peak") == 1; }), "over-range remote peak saturates without losing status");
        action("Add marker");
        check(eventually([&] { return read("Markers") == "1"; }), "armed mark");
        check(desktop.counts[1] == 1 && desktop.counts[3] == 1 && raw("Enable actions") == 0,
              "each action sent once and disarmed");

        change("Preview rate", 0.5f);
        check(eventually([&] { return raw("Preview available") == 1 && raw("Preview pixel 0") == 0; }),
              "MPC screen preview");
        change("Preview source", 1);
        check(eventually([&] { return raw("Preview available") == 1 && raw("Preview pixel 0") > 0.3f; }),
              "switch to camera preview");
        change("Preview rate", 0);
        check(eventually([&] { return raw("Preview available") == 0; }), "hide preview on disable");

        void* chunk = nullptr;
        const auto bytes = effect->dispatcher(effect, effGetChunk, 0, 0, &chunk, 0);
        check(bytes > 0 && chunk, "serialize VST state");
        std::vector<char> saved(static_cast<char*>(chunk), static_cast<char*>(chunk) + bytes);
        change("Enable actions", 1);
        change("Preview rate", 1);
        effect->dispatcher(effect, effSetChunk, 0, bytes, saved.data(), 0);
        check(raw("Enable actions") == 0 && raw("Preview rate") == 0, "recall disarms and keeps previews off");

        float left[]{0.1f, -0.2f, 0.3f, -0.4f}, right[]{-0.5f, 0.6f, -0.7f, 0.8f};
        float leftOut[4]{}, rightOut[4]{};
        float* input[]{left, right};
        float* output[]{leftOut, rightOut};
        effect->processReplacing(effect, input, output, 4);
        check(std::memcmp(left, leftOut, sizeof(left)) == 0 && std::memcmp(right, rightOut, sizeof(right)) == 0,
              "sample-identical stereo pass-through");

        desktop.online = false;
        check(eventually([&] { return read("Connection") == "Desktop offline"; }), "detect loss of replies");
        desktop.online = true;
        check(eventually([&] { return read("Connection") == "Connected"; }), "reconnect");
        action("Stop recording");
        check(eventually([&] { return read("Take state") == "Saved"; }), "armed stop");
        check(desktop.counts[2] == 1, "stop sent once");
        effect->dispatcher(effect, effClose, 0, 0, nullptr, 0);
        dlclose(module);
    }
    close(sock);
    std::filesystem::remove_all(path);
    std::puts("PASS: recorder VST loopback, control, status, preview, reconnect, and stereo pass-through");
}
