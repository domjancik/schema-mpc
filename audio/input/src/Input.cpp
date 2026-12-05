#include "mpc_plugin.h"
#include "../../../multi/meter_sources.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>

#ifdef __linux__
#include "../../transport/session_sender_linux.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

class Input final : public mpc::Plugin {
public:
    Input() : Plugin(infoForInput()) {
        auto bus = mpc::choiceParam("send_bus", "Send to", {"Off", "Bus 1", "Bus 2", "Bus 3", "Bus 4",
                                                           "Bus 5", "Bus 6", "Bus 7", "Bus 8"}, 1);
        bus.automatable = false;
        addParam(bus);
        for (auto param : {mpc::floatParam("peak", "Peak", 0, 1, 0, "", 2),
                           mpc::floatParam("rms", "RMS", 0, 1, 0, "", 2),
                           mpc::choiceParam("status", "Bus status",
                                            {"Waiting for audio", "Sending", "Bus in use", "Light offline", "Off", "Unavailable"}, Waiting)}) {
            param.automatable = false;
            addParam(param);
        }
#ifdef __linux__
        try {
            readPcmConfig();
            worker_ = std::thread([this] { run(); });
        } catch (...) {
            set(Status, WorkerUnavailable);
        }
#endif
    }

    ~Input() override {
        stop_.store(true, std::memory_order_relaxed);
        if (worker_.joinable()) worker_.join();
    }

    Meter lastMeter() const {
        return {peak_.load(std::memory_order_relaxed), rms_.load(std::memory_order_relaxed)};
    }

    void parameterChanged(int index, float value) override {
        if (index == Bus) bus_.store(static_cast<unsigned>(value), std::memory_order_relaxed);
    }

    void process(mpc::ProcessContext& ctx) override {
        if (ctx.numFrames <= 0) return;
        const bool offline = host_ && host_(effect_, audioMasterGetCurrentProcessLevel, 0, 0, nullptr, 0) == 4;
#ifdef __linux__
        if (pcm_) {
            const auto* left = ctx.inputs && ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const auto* right = ctx.inputs && ctx.numInputs > 1 ? ctx.inputs[1] : nullptr;
            const auto rate = ctx.sampleRate >= 8000 && ctx.sampleRate <= 192000
                ? static_cast<uint32_t>(ctx.sampleRate) : 0;
            pcm_->capture(left, right, static_cast<std::size_t>(ctx.numFrames), rate,
                          !offline && ctx.transport.valid && ctx.transport.playing &&
                          bus_.load(std::memory_order_relaxed) == pcmBus_);
        }
#endif
        float peak = 0, squares = 0;
        unsigned count = 0;
        for (int i = 0; i < ctx.numFrames; ++i) {
            const float left = ctx.inputs && ctx.numInputs > 0 && ctx.inputs[0] ? ctx.inputs[0][i] : 0;
            const float right = ctx.inputs && ctx.numInputs > 1 && ctx.inputs[1] ? ctx.inputs[1][i] : 0;
            if (ctx.outputs && ctx.numOutputs > 0 && ctx.outputs[0]) ctx.outputs[0][i] = left;
            if (ctx.outputs && ctx.numOutputs > 1 && ctx.outputs[1]) ctx.outputs[1][i] = right;
            for (float sample : {left, right}) {
                if (!std::isfinite(sample)) continue;
                const auto magnitude = std::min(std::abs(sample), 1.f);
                peak = std::max(peak, magnitude);
                squares += magnitude * magnitude;
                ++count;
            }
        }
        if (offline) return;
        retainMaximum(rms_, count ? std::sqrt(squares / count) : 0);
        retainMaximum(peak_, peak);
        frames_.fetch_add(static_cast<unsigned>(ctx.numFrames), std::memory_order_release);
    }

private:
    enum { Bus, Peak, Rms, Status };
    enum BusStatus { Waiting, Sending, InUse, Offline, Off, WorkerUnavailable };
    static void retainMaximum(std::atomic<float>& target, float value) {
        float previous = target.load(std::memory_order_relaxed);
        while (value > previous && !target.compare_exchange_weak(previous, value, std::memory_order_relaxed)) {}
    }

    static mpc::PluginInfo infoForInput() {
        mpc::PluginInfo info;
        info.name = u8"Schéma Input";
        info.vendor = "Schema Lab";
        info.uniqueId = MPC_FOURCC('S','c','I','n');
        info.version = 100;
        return info;
    }

#ifdef __linux__
    static socklen_t address(sockaddr_un& out, const char* name, size_t size) {
        out.sun_family = AF_UNIX;
        std::memcpy(out.sun_path, name, size);
        return static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + size);
    }

    void readPcmConfig() {
        const auto path = mpc::contentPath("pcm-spike.txt");
        if (auto* config = std::fopen(path.c_str(), "r")) {
            char ip[32]{};
            unsigned port = 0, bus = 0;
            const bool valid = std::fscanf(config, "%31s %u %u", ip, &port, &bus) == 3 &&
                port > 0 && port <= 65535 && bus > 0 && bus <= AnalysisBusCount &&
                inet_pton(AF_INET, ip, &pcmDestination_.sin_addr) == 1;
            std::fclose(config);
            if (valid) {
                pcmDestination_.sin_family = AF_INET;
                pcmDestination_.sin_port = htons(static_cast<uint16_t>(port));
                pcmBus_ = bus;
                pcm_ = std::make_unique<schema::pcm::SessionSender>();
            }
        }
    }

    void updateReadout(int param, float value, float threshold) {
        const auto previous = get(param);
        if (value != previous && (value == 0 || std::abs(previous - value) >= threshold)) {
            set(param, value);
            notifyHostParameterChanged(param);
        }
    }

    void run() {
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        static std::atomic<unsigned> next{0};
        const uint64_t owner = (uint64_t(getpid()) << 32) | (++next);
        sockaddr_un destination{};
        const auto length = address(destination, MeterBusName, sizeof(MeterBusName) - 1);
        int socketFd = -1;
        unsigned claimed = 0, previous = 0;
        auto activeUntil = Clock::time_point{};
        auto reclaimAt = Clock::time_point{};
        auto pcmRetryAt = Clock::time_point{};
        bool pcmStarted = false;
        while (!stop_.load(std::memory_order_relaxed)) {
            const auto now = Clock::now();
            const auto frames = frames_.load(std::memory_order_acquire);
            if (frames != previous) activeUntil = now + 120ms;
            previous = frames;
            const auto bus = bus_.load(std::memory_order_relaxed);
            const bool active = now < activeUntil;
            const Meter measured{peak_.exchange(0, std::memory_order_relaxed),
                                 rms_.exchange(0, std::memory_order_relaxed)};
            const auto meter = active ? measured : Meter{};
            if ((!active || claimed != bus) && socketFd >= 0) {
                close(socketFd);
                socketFd = -1;
                reclaimAt = {};
            }
            auto status = bus == 0 ? Off : Waiting;
            if (bus && active) {
                status = InUse;
                if (socketFd < 0 && now >= reclaimAt) {
                    auto fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
                    if (fd >= 0) {
                        char lease[48]{};
                        const auto size = std::snprintf(lease + 1, sizeof(lease) - 1,
                                                        "schema-analysis-input-v1-%u", bus);
                        sockaddr_un local{};
                        const auto localSize = address(local, lease, size + 1);
                        if (bind(fd, reinterpret_cast<const sockaddr*>(&local), localSize) == 0) {
                            socketFd = fd;
                            claimed = bus;
                        } else close(fd);
                    }
                    reclaimAt = now + 120ms;
                }
                if (socketFd >= 0) {
                    const auto packet = analysisBusPacket(bus, owner, meter);
                    status = sendto(socketFd, &packet, sizeof(packet), MSG_DONTWAIT,
                                    reinterpret_cast<const sockaddr*>(&destination), length) == sizeof(packet) ? Sending : Offline;
                }
            }
            if (pcm_) {
                const bool stream = socketFd >= 0 && active && bus == pcmBus_;
                if (stream && !pcmStarted && now >= pcmRetryAt) {
                    pcmStarted = pcm_->start(pcmDestination_);
                    pcmRetryAt = now + 1s;
                }
                if (pcmStarted) pcm_->setLive(stream);
            }
            updateReadout(Peak, meter.peak, 0.005f);
            updateReadout(Rms, meter.rms, 0.005f);
            updateReadout(Status, static_cast<float>(status), 0);
            std::this_thread::sleep_until(now + 33ms);
        }
        if (socketFd >= 0) close(socketFd);
        if (pcmStarted) pcm_->stop();
    }

    std::unique_ptr<schema::pcm::SessionSender> pcm_;
    sockaddr_in pcmDestination_{};
    unsigned pcmBus_ = 0;
#endif

    std::atomic<unsigned> bus_{1}, frames_{0};
    std::atomic<float> peak_{0}, rms_{0};
    std::atomic<bool> stop_{false};
    std::thread worker_;
};

MPC_PLUGIN_ENTRY(Input)
