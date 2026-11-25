#pragma once

#include "midi_modulation.h"

#include <cerrno>
#include <dlfcn.h>
#include <sound/asequencer.h>

class AlsaMidiIo
{
public:
    enum class Status { Off, Waiting, Ready, OutputReady, InUse, Unavailable };

    AlsaMidiIo() = default;
    AlsaMidiIo(const AlsaMidiIo&) = delete;
    AlsaMidiIo& operator=(const AlsaMidiIo&) = delete;
    ~AlsaMidiIo() { close(); }

    bool open()
    {
        if (seq_)
            return true;
        library_ = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!library_)
            return false;
        if (!symbols() || open_(&seq_, "default", 3, 1) < 0 ||
            name_(seq_, "Schema MIDI Spike") < 0) {
            close();
            return false;
        }
        constexpr unsigned type = SNDRV_SEQ_PORT_TYPE_MIDI_GENERIC | SNDRV_SEQ_PORT_TYPE_APPLICATION;
        for (unsigned lane = 0; lane < routes_.size(); ++lane) {
            input_[lane] = port_(seq_, lane == 0 ? "From MPC" : "Route 2 From MPC",
                SNDRV_SEQ_PORT_CAP_WRITE | SNDRV_SEQ_PORT_CAP_SUBS_WRITE, type);
            output_[lane] = port_(seq_, lane == 0 ? "To MPC" : "Route 2 To MPC",
                SNDRV_SEQ_PORT_CAP_READ | SNDRV_SEQ_PORT_CAP_SUBS_READ, type);
            if (input_[lane] < 0 || output_[lane] < 0) {
                close();
                return false;
            }
        }
        if (infoAlloc_(&info_) < 0) {
            close();
            return false;
        }
        return true;
    }

    void close()
    {
        if (seq_) {
            if (output_[0] >= 0) updateModulation({}, 0);
            for (unsigned lane = 0; lane < routes_.size(); ++lane)
                if (output_[lane] >= 0 && routes_[lane].active()) panic(lane);
            if (info_)
                infoFree_(info_);
            close_(seq_);
        }
        info_ = nullptr;
        seq_ = nullptr;
        input_.fill(-1);
        output_.fill(-1);
        routes_.fill(MidiRoute{});
        enabled_ = {true, false};
        modulation_ = MidiModulation{};
        if (library_)
            dlclose(library_);
        library_ = nullptr;
    }

    bool ready() const
    {
        for (unsigned lane = 0; lane < routes_.size(); ++lane)
            if (enabled_[lane] && portInfo_(seq_, input_[lane], info_) == 0 &&
                writers_(info_) > 0 && outputReady(lane)) return true;
        return false;
    }

    bool outputReady(unsigned lane = 0) const
    {
        return portInfo_(seq_, output_[lane], info_) == 0 && readers_(info_) > 0;
    }

    void configure(unsigned lane, MidiRoute::Settings settings, bool enabled)
    {
        if (enabled_[lane] && !enabled && routes_[lane].active()) panic(lane);
        enabled_[lane] = enabled;
        routes_[lane].configure(settings, [&](auto output) { return send(lane, output); });
    }

    void updateModulation(const MidiModulation::Targets& targets, int64_t now)
    {
        modulation_.update(targets, now, [this](auto output) { return send(0, output); });
    }

    template<class Consume>
    bool dispatch(Consume consume)
    {
        for (int count = 0; count < 64; ++count) {
            Event* event = nullptr;
            const int result = receive_(seq_, &event);
            if (result == -EAGAIN || result == -EINTR)
                return true;
            if (result < 0)
                return false;
            if (!event) continue;
            const auto found = std::find(input_.begin(), input_.end(), event->dest.port);
            if (found == input_.end()) continue;
            const auto lane = static_cast<unsigned>(found - input_.begin());
            MidiRoute::Message message{};
            switch (event->type) {
            case SNDRV_SEQ_EVENT_NOTEON:
            case SNDRV_SEQ_EVENT_NOTEOFF:
                message = {event->type == SNDRV_SEQ_EVENT_NOTEON ? Kind::NoteOn : Kind::NoteOff,
                           event->data.note.channel, event->data.note.note, event->data.note.velocity};
                break;
            case SNDRV_SEQ_EVENT_CONTROLLER:
                if (event->data.control.param > 127 || event->data.control.value < 0 ||
                    event->data.control.value > 127)
                    continue;
                message = {Kind::Control, event->data.control.channel,
                           static_cast<uint8_t>(event->data.control.param),
                           static_cast<uint8_t>(event->data.control.value)};
                break;
            case SNDRV_SEQ_EVENT_STOP:
            case SNDRV_SEQ_EVENT_RESET:
                message.kind = Kind::Stop;
                break;
            default:
                continue;
            }
            if (consume(lane, message) || !enabled_[lane]) continue;
            routes_[lane].receive(message, [&](auto output) { return send(lane, output); });
        }
        return true;
    }

    void panic()
    {
        for (unsigned lane = 0; lane < routes_.size(); ++lane)
            if (enabled_[lane]) panic(lane);
    }

    void panic(unsigned lane)
    {
        routes_[lane].panic([&](auto output) { return send(lane, output); });
    }

private:
    using Kind = MidiRoute::Kind;
    using Event = struct snd_seq_event;
    using Seq = struct snd_seq;
    using PortInfo = struct snd_seq_port_info;

    template<class Function>
    bool bind(Function& function, const char* name)
    {
        function = reinterpret_cast<Function>(dlsym(library_, name));
        return function != nullptr;
    }

    bool symbols()
    {
        return bind(open_, "snd_seq_open") && bind(close_, "snd_seq_close") &&
            bind(name_, "snd_seq_set_client_name") && bind(port_, "snd_seq_create_simple_port") &&
            bind(receive_, "snd_seq_event_input") && bind(send_, "snd_seq_event_output_direct") &&
            bind(infoAlloc_, "snd_seq_port_info_malloc") && bind(infoFree_, "snd_seq_port_info_free") &&
            bind(portInfo_, "snd_seq_get_port_info") && bind(readers_, "snd_seq_port_info_get_read_use") &&
            bind(writers_, "snd_seq_port_info_get_write_use");
    }

    bool send(unsigned lane, MidiRoute::Message message)
    {
        Event event{};
        event.queue = SNDRV_SEQ_QUEUE_DIRECT;
        event.source.port = static_cast<uint8_t>(output_[lane]);
        event.dest = {SNDRV_SEQ_ADDRESS_SUBSCRIBERS, SNDRV_SEQ_ADDRESS_UNKNOWN};
        if (message.kind == Kind::Control) {
            event.type = SNDRV_SEQ_EVENT_CONTROLLER;
            event.data.control.channel = message.channel;
            event.data.control.param = message.number;
            event.data.control.value = message.value;
        } else {
            event.type = message.kind == Kind::NoteOn ? SNDRV_SEQ_EVENT_NOTEON : SNDRV_SEQ_EVENT_NOTEOFF;
            event.data.note.channel = message.channel;
            event.data.note.note = message.number;
            event.data.note.velocity = message.value;
        }
        return send_(seq_, &event) >= 0;
    }

    void* library_ = nullptr;
    Seq* seq_ = nullptr;
    PortInfo* info_ = nullptr;
    std::array<int, 2> input_{-1, -1}, output_{-1, -1};
    std::array<MidiRoute, 2> routes_{};
    std::array<bool, 2> enabled_{true, false};
    MidiModulation modulation_;
    int (*open_)(Seq**, const char*, int, int) = nullptr;
    int (*close_)(Seq*) = nullptr;
    int (*name_)(Seq*, const char*) = nullptr;
    int (*port_)(Seq*, const char*, unsigned, unsigned) = nullptr;
    int (*receive_)(Seq*, Event**) = nullptr;
    int (*send_)(Seq*, Event*) = nullptr;
    int (*infoAlloc_)(PortInfo**) = nullptr;
    void (*infoFree_)(PortInfo*) = nullptr;
    int (*portInfo_)(Seq*, int, PortInfo*) = nullptr;
    int (*readers_)(const PortInfo*) = nullptr;
    int (*writers_)(const PortInfo*) = nullptr;
};
