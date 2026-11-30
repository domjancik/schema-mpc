#include "mpc_plugin.h"
#include "RecorderWire.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>

#if defined(__linux__)
#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using recorder::Command;

enum Parameter {
    HostReserved, Start, Stop, Mark,
    Link, State, Take, Elapsed, Markers, Message, ZoomPeak,
    SourceFirst, SourceLast = SourceFirst + 5,
    PreviewSource, PreviewRate, PreviewAvailable, PreviewMessage, PreviewFirst,
    Armed = PreviewFirst + recorder::PreviewPixels,
};

const char* const SourceNames[]{"Camera", "Zoom audio", "MPC screen", "USB MIDI", "USB-DMX", "Art-Net"};

class Recorder final : public mpc::Plugin {
public:
    Recorder() : mpc::Plugin(info())
    {
        addControl(mpc::boolParam("host_reserved", "Reserved", false));
        addControl(mpc::boolParam("start_command", "Start recording", false));
        addControl(mpc::boolParam("stop_command", "Stop recording", false));
        addControl(mpc::boolParam("mark_command", "Add marker", false));
        addReadout("link", "Connection");
        addReadout("take_state", "Take state");
        addReadout("take_name", "Take");
        addReadout("elapsed", "Elapsed");
        addReadout("markers", "Markers");
        addReadout("message", "Recorder message");
        addControl(mpc::floatParam("remote_audio_peak", "Zoom peak", 0, 1, 0));
        for (unsigned i = 0; i < std::size(SourceNames); ++i) {
            const auto id = "source_" + std::to_string(i);
            addReadout(id.c_str(), SourceNames[i]);
        }
        addControl(mpc::choiceParam("preview_source", "Preview source", {"MPC screen", "Camera"}, 0));
        addControl(mpc::choiceParam("preview_rate", "Preview rate", {"Off", "1 fps", "2 fps"}, 0));
        addControl(mpc::boolParam("preview_available", "Preview available", false));
        addReadout("preview_status", "Preview status");
        for (unsigned i = 0; i < recorder::PreviewPixels; ++i) {
            const auto id = "preview_pixel_" + std::to_string(i);
            const auto label = "Preview pixel " + std::to_string(i);
            addControl(mpc::intParam(id.c_str(), label.c_str(), 0, 3, 0));
        }
        addControl(mpc::boolParam("commands_armed", "Enable actions", false));
    }

    ~Recorder() override
    {
#if defined(__linux__)
        stopping_.store(true, std::memory_order_relaxed);
        if (worker_.joinable()) worker_.join();
#endif
    }

    void launch()
    {
#if defined(__linux__)
        if (worker_.joinable() || !loadDestination())
            return;
        connection_ = "Waiting for desktop recorder";
        try {
            worker_ = std::thread([this] { run(); });
        } catch (const std::system_error&) {
            connection_ = "Cannot start control worker";
        }
#endif
    }

    void process(mpc::ProcessContext& ctx) override
    {
        // All inputs may alias the outputs. Each frame is read before either
        // output is written, so the insert never changes or consumes audio.
        for (int frame = 0; frame < ctx.numFrames; ++frame) {
            const float left = ctx.numInputs > 0 && ctx.inputs[0] ? ctx.inputs[0][frame] : 0.0f;
            const float right = ctx.numInputs > 1 && ctx.inputs[1] ? ctx.inputs[1][frame] : 0.0f;
            if (ctx.numOutputs > 0 && ctx.outputs[0]) ctx.outputs[0][frame] = left;
            if (ctx.numOutputs > 1 && ctx.outputs[1]) ctx.outputs[1][frame] = right;
        }
    }

    void parameterChanged(int index, float value) override
    {
        if (index < Start || index > Mark)
            return;
        if (value < 0.5f || loading_.load(std::memory_order_acquire)) return;
        const unsigned command = getBool(Armed) ? static_cast<unsigned>(index) : RejectedCommand;
        unsigned idle = 0;
        pending_.compare_exchange_strong(idle, command, std::memory_order_release, std::memory_order_relaxed);
    }

    bool formatValue(int index, float, std::string& out) override
    {
        const std::lock_guard<std::mutex> lock(display_);
        switch (index) {
        case Link: out = connection_; return true;
        case State: out = online_ ? StateNames[current_.state] : "Unavailable"; return true;
        case Take: out = online_ && !current_.take.empty() ? current_.take : "No take"; return true;
        case Elapsed: {
            const auto seconds = current_.elapsedSeconds;
            char time[32]{};
            std::snprintf(time, sizeof(time), "%02u:%02u:%02u", seconds / 3600, (seconds / 60) % 60, seconds % 60);
            out = online_ ? time : "--:--:--";
            return true;
        }
        case Markers: out = online_ ? std::to_string(current_.markers) : "--"; return true;
        case Message: out = message_; return true;
        case PreviewMessage: out = previewMessage_; return true;
        default:
            if (index < SourceFirst || index > SourceLast) return false;
            out = online_ ? std::string(current_.displaySource(1u << (index - SourceFirst))) : "Unavailable";
            return true;
        }
    }

    static VstIntPtr dispatch(AEffect* effect, VstInt32 opcode, VstInt32 index, VstIntPtr value,
                              void* pointer, float option)
    {
        if (opcode == effOpen) {
            const auto result = mpc::detail::dispatcher(effect, opcode, index, value, pointer, option);
            static_cast<Recorder*>(effect->object)->launch();
            return result;
        }
        if (opcode != effSetChunk && opcode != effSetProgram)
            return mpc::detail::dispatcher(effect, opcode, index, value, pointer, option);
        auto& self = *static_cast<Recorder*>(effect->object);
        self.loading_.store(true, std::memory_order_release);
        self.pending_.store(0, std::memory_order_release);
        self.set(Armed, 0);
        const auto result = mpc::detail::dispatcher(effect, opcode, index, value, pointer, option);
        self.set(Armed, 0);
        for (const int button : {Start, Stop, Mark})
            self.set(button, 0);
        // Preview is an explicit, per-live-session choice. Never turn on 96
        // image parameters via project recall or preset restore.
        self.set(PreviewRate, 0);
        self.set(PreviewAvailable, 0);
        self.loading_.store(false, std::memory_order_release);
        return result;
    }

private:
    static constexpr unsigned RejectedCommand = 255;

    static mpc::PluginInfo info()
    {
        mpc::PluginInfo result;
        result.name = "Schéma Recorder";
        result.vendor = "Schema Lab";
        result.uniqueId = MPC_FOURCC('S', 'c', 'R', 'c');
        result.version = 1;
        result.numInputs = 2;
        result.numOutputs = 2;
        result.tailSamples = 1;
        return result;
    }

    void addControl(mpc::Param parameter)
    {
        parameter.automatable = false;
        addParam(parameter);
    }

    void addReadout(const char* id, const char* name)
    {
        addControl(mpc::intParam(id, name, 0, 1, 0));
    }

    void update(int parameter, float value)
    {
        if (get(parameter) == value) return;
        set(parameter, value);
        notifyHostParameterChanged(parameter);
    }

    void changed(int parameter)
    {
        update(parameter, getBool(parameter) ? 0.0f : 1.0f);
    }

    void setLink(const char* label)
    {
        {
            const std::lock_guard<std::mutex> lock(display_);
            if (connection_ == label) return;
            connection_ = label;
        }
        changed(Link);
    }

    void setPreview(const char* label, bool available)
    {
        bool different = false;
        {
            const std::lock_guard<std::mutex> lock(display_);
            different = previewMessage_ != label;
            previewMessage_ = label;
        }
        if (different) changed(PreviewMessage);
        update(PreviewAvailable, available ? 1.0f : 0.0f);
    }

#if defined(__linux__)
    static uint16_t nextRequest()
    {
        // A distinct request ID lets us discard delayed replies. Commands are
        // never retried, so a lost Mark reply cannot duplicate the marker.
        static std::atomic<unsigned> sequence{
            static_cast<unsigned>(Clock::now().time_since_epoch().count()) ^ static_cast<unsigned>(getpid())};
        return static_cast<uint16_t>(sequence.fetch_add(1, std::memory_order_relaxed) % 65535 + 1);
    }

    bool loadDestination()
    {
        const auto path = mpc::contentPath("recorder-remote.txt");
        std::FILE* file = std::fopen(path.c_str(), "r");
        if (!file) return false;
        char address[16]{}, hex[33]{}, extra = 0;
        unsigned port = 0;
        const auto count = std::fscanf(file, "%15s %u %32s %c", address, &port, hex, &extra);
        std::fclose(file);
        if (count != 3 || !port || port > 65535 ||
            inet_pton(AF_INET, address, &destination_.sin_addr) != 1 || !recorder::parseToken(hex, token_)) {
            connection_ = "Invalid recorder config";
            return false;
        }
        const auto host = ntohl(destination_.sin_addr.s_addr);
        if (host == INADDR_ANY || host == INADDR_BROADCAST || IN_MULTICAST(host)) {
            connection_ = "Invalid recorder address";
            return false;
        }
        destination_.sin_family = AF_INET;
        destination_.sin_port = htons(static_cast<uint16_t>(port));
        return true;
    }

    bool exchange(int socket, Command command, recorder::Response& response)
    {
        const auto id = nextRequest();
        const auto request = recorder::makeRequest(command, id, token_);
        if (send(socket, request.data(), request.size(), MSG_DONTWAIT) != static_cast<ssize_t>(request.size()))
            return false;
        const auto deadline = Clock::now() + 165ms;
        pollfd fd{socket, POLLIN, 0};
        while (!stopping_.load(std::memory_order_relaxed)) {
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            if (remaining <= 0 || poll(&fd, 1, static_cast<int>(remaining)) <= 0 || !(fd.revents & POLLIN))
                return false;
            const auto received = recv(socket, packet_.data(), packet_.size(), MSG_DONTWAIT);
            if (received > 0 && recorder::decodeResponse(packet_.data(), static_cast<std::size_t>(received), command, id, response))
                return true;
        }
        return false;
    }

    void showStatus(const recorder::RecorderStatus& latest, const std::string& message)
    {
        std::array<bool, SourceLast - State + 1> repaint{};
        {
            const std::lock_guard<std::mutex> lock(display_);
            repaint[State - State] = !online_ || current_.state != latest.state;
            repaint[Take - State] = !online_ || current_.take != latest.take;
            repaint[Elapsed - State] = !online_ || current_.elapsedSeconds != latest.elapsedSeconds;
            repaint[Markers - State] = !online_ || current_.markers != latest.markers;
            repaint[Message - State] = message_ != message;
            for (int lane = SourceFirst; lane <= SourceLast; ++lane) {
                const auto bit = 1u << (lane - SourceFirst);
                repaint[lane - State] = !online_ || current_.displaySource(bit) != latest.displaySource(bit);
            }
            online_ = true;
            current_ = latest;
            message_ = message;
        }
        setLink("Connected");
        for (int index = State; index <= SourceLast; ++index)
            if (repaint[index - State]) changed(index);
        update(ZoomPeak, (latest.sources & 2) ? std::min(latest.peakMilli, 1000u) / 1000.0f : 0.0f);
    }

    void showOffline(const char* reason)
    {
        bool wasOnline, changedMessage;
        {
            const std::lock_guard<std::mutex> lock(display_);
            wasOnline = online_;
            changedMessage = message_ != reason;
            online_ = false;
            message_ = reason;
        }
        setLink("Desktop offline");
        if (changedMessage) changed(Message);
        if (wasOnline) {
            for (const int index : {State, Take, Elapsed, Markers}) changed(index);
            for (int index = SourceFirst; index <= SourceLast; ++index) changed(index);
            update(ZoomPeak, 0);
        }
        if (getInt(PreviewRate))
            setPreview("No desktop connection", false);
    }

    void run()
    {
        const int socket = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (socket < 0) {
            showOffline("Cannot open control socket");
            return;
        }
        if (connect(socket, reinterpret_cast<const sockaddr*>(&destination_), sizeof(destination_)) != 0) {
            showOffline("Cannot reach recorder address");
            ::close(socket);
            return;
        }

        Clock::time_point nextStatus{}, nextPreview{}, commandMessageUntil{};
        int previousSource = -1, previousRate = -1;
        auto lastStatus = Clock::time_point{};
        auto armedSince = Clock::time_point{};
        std::string commandMessage;
        while (!stopping_.load(std::memory_order_relaxed)) {
            const auto now = Clock::now();
            if (!getBool(Armed)) armedSince = {};
            else if (armedSince == Clock::time_point{}) armedSince = now;
            else if (now - armedSince >= 8s) update(Armed, 0);
            const auto command = pending_.exchange(0, std::memory_order_acq_rel);
            if (command) {
                const bool authorised = command != RejectedCommand && getBool(Armed) &&
                    !loading_.load(std::memory_order_acquire);
                update(Armed, 0);
                for (const int button : {Start, Stop, Mark}) update(button, 0);
                if (!authorised) continue;
                recorder::Response response{};
                recorder::RecorderStatus latest{};
                const bool replied = exchange(socket, static_cast<Command>(command), response);
                const bool withStatus = replied && recorder::parseStatus(response.payload, response.size, latest);
                commandMessage = !replied ? "No reply. Check desktop." :
                    withStatus && !latest.message.empty() ? latest.message :
                    response.code == 0 ? "Command accepted" :
                    response.code == 1 ? "Recorder unavailable" : "Recorder busy or invalid";
                commandMessageUntil = Clock::now() + 3s;
                if (withStatus) {
                    showStatus(latest, commandMessage);
                    lastStatus = Clock::now();
                } else if (!replied) {
                    showOffline(commandMessage.c_str());
                } else {
                    const std::lock_guard<std::mutex> lock(display_);
                    message_ = commandMessage;
                }
                if (replied && !withStatus) changed(Message);
            }

            if (now >= nextStatus) {
                recorder::Response response{};
                recorder::RecorderStatus latest{};
                if (exchange(socket, Command::Status, response) && response.code == 0 &&
                    recorder::parseStatus(response.payload, response.size, latest)) {
                    showStatus(latest, now < commandMessageUntil ? commandMessage : latest.message);
                    lastStatus = Clock::now();
                } else if (now - lastStatus > 1250ms) {
                    showOffline(now < commandMessageUntil ? commandMessage.c_str() : "No reply from desktop");
                }
                nextStatus = Clock::now() + 400ms;
            }

            const int source = getInt(PreviewSource), rate = getInt(PreviewRate);
            if (!rate) {
                setPreview("Preview off", false);
            } else if (source != previousSource || rate != previousRate) {
                setPreview("Waiting for preview", false);
                nextPreview = {};
            }
            previousSource = source;
            previousRate = rate;
            if (rate && now >= nextPreview && now - lastStatus <= 1250ms) {
                recorder::Response response{};
                if (exchange(socket, source ? Command::Camera : Command::Screen, response) && recorder::validPreview(response)) {
                    for (std::size_t cell = 0; cell < recorder::PreviewPixels; ++cell)
                        update(PreviewFirst + static_cast<int>(cell), response.payload[cell]);
                    setPreview("Live low-res preview", true);
                } else {
                    setPreview("Preview unavailable", false);
                }
                nextPreview = Clock::now() + (rate == 1 ? 1000ms : 500ms);
            }
            std::this_thread::sleep_for(30ms);
        }
        ::close(socket);
    }
#endif

    static constexpr const char* StateNames[]{"Ready", "Recording", "Saving", "Saved"};
    std::mutex display_;
    recorder::RecorderStatus current_{};
    std::string connection_{"Set recorder-remote.txt"};
    std::string message_;
    std::string previewMessage_{"Preview off"};
    bool online_ = false;
    std::atomic<bool> loading_{false};
    std::atomic<unsigned> pending_{0};
#if defined(__linux__)
    sockaddr_in destination_{};
    recorder::Token token_{};
    std::array<uint8_t, recorder::MaxResponse + 1> packet_{};
    std::atomic<bool> stopping_{false};
    std::thread worker_;
#endif
};

} // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    if (host && !host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f))
        return nullptr;
    auto* plugin = new Recorder;
    auto* effect = mpc::detail::createEffect(plugin, host);
    if (effect) effect->dispatcher = &Recorder::dispatch;
    return effect;
}
