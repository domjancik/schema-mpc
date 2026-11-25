#pragma once

#include "midi_route.h"

#include <cerrno>
#include <dlfcn.h>
#include <sound/asequencer.h>

class AlsaMidiIo
{
public:
    enum class Status { Off, Waiting, Ready, InUse, Unavailable };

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
        input_ = port_(seq_, "From MPC", SNDRV_SEQ_PORT_CAP_WRITE | SNDRV_SEQ_PORT_CAP_SUBS_WRITE, type);
        output_ = port_(seq_, "To MPC", SNDRV_SEQ_PORT_CAP_READ | SNDRV_SEQ_PORT_CAP_SUBS_READ, type);
        if (input_ < 0 || output_ < 0 || infoAlloc_(&info_) < 0) {
            close();
            return false;
        }
        return true;
    }

    void close()
    {
        if (seq_) {
            if (output_ >= 0 && route_.active())
                panic();
            if (info_)
                infoFree_(info_);
            close_(seq_);
        }
        info_ = nullptr;
        seq_ = nullptr;
        input_ = output_ = -1;
        route_ = MidiRoute{};
        if (library_)
            dlclose(library_);
        library_ = nullptr;
    }

    bool ready() const
    {
        return portInfo_(seq_, input_, info_) == 0 && writers_(info_) > 0 &&
               portInfo_(seq_, output_, info_) == 0 && readers_(info_) > 0;
    }

    bool dispatch()
    {
        for (int count = 0; count < 64; ++count) {
            Event* event = nullptr;
            const int result = receive_(seq_, &event);
            if (result == -EAGAIN || result == -EINTR)
                return true;
            if (result < 0)
                return false;
            if (!event || event->dest.port != input_)
                continue;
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
            route_.receive(message, [this](auto output) { return send(output); });
        }
        return true;
    }

    void panic() { route_.panic([this](auto output) { return send(output); }); }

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

    bool send(MidiRoute::Message message)
    {
        Event event{};
        event.queue = SNDRV_SEQ_QUEUE_DIRECT;
        event.source.port = static_cast<uint8_t>(output_);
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
    int input_ = -1, output_ = -1;
    MidiRoute route_;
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
