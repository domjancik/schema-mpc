#pragma once
#ifdef __linux__
#include <poll.h>
#include <sound/asequencer.h>
#include <dlfcn.h>
#include <cerrno>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace pocket {
struct Seq;
struct PortInfo;
struct ClientInfo;

class Alsa {
    void* library_ = nullptr;
    Seq* seq_ = nullptr;
    template<class F> void load(F& pointer, const char* name) {
        pointer = reinterpret_cast<F>(dlsym(library_, name));
        if (!pointer) throw std::runtime_error(std::string("Missing ALSA function ") + name);
    }

    int (*close_)(Seq*) = nullptr;
    int (*port_)(Seq*, const char*, unsigned, unsigned);
    int (*connect_)(Seq*, int, int, int);
    int (*read_)(Seq*, snd_seq_event**);
    int (*free_)(snd_seq_event*);
    int (*poll_)(Seq*, pollfd*, unsigned, short);
    int (*pollCount_)(Seq*, short);

public:
    Alsa(const Alsa&) = delete;
    Alsa& operator=(const Alsa&) = delete;
    explicit Alsa(const char* device) {
        library_ = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!library_) throw std::runtime_error(dlerror());
        try {
            int (*open)(Seq**, const char*, int, int);
            load(open, "snd_seq_open");
            load(close_, "snd_seq_close");
            load(port_, "snd_seq_create_simple_port");
            load(connect_, "snd_seq_connect_from");
            load(read_, "snd_seq_event_input");
            load(free_, "snd_seq_free_event");
            load(poll_, "snd_seq_poll_descriptors");
            load(pollCount_, "snd_seq_poll_descriptors_count");
            if (open(&seq_, device, 2, 1) < 0) {
                seq_ = nullptr;
                throw std::runtime_error(std::string("Cannot open ALSA sequencer ") + device);
            }
        } catch (...) {
            dlclose(library_);
            throw;
        }
    }
    ~Alsa() {
        close_(seq_);
        dlclose(library_);
    }

    void list() {
        int (*allocateClient)(ClientInfo**);
        void (*freeClient)(ClientInfo*);
        void (*setClient)(ClientInfo*, int);
        int (*getClient)(const ClientInfo*);
        const char* (*getClientName)(const ClientInfo*);
        int (*nextClient)(Seq*, ClientInfo*);
        int (*allocatePort)(PortInfo**);
        void (*freePort)(PortInfo*);
        void (*setPortClient)(PortInfo*, int);
        void (*setPort)(PortInfo*, int);
        int (*getPort)(const PortInfo*);
        const char* (*getPortName)(const PortInfo*);
        unsigned (*caps)(const PortInfo*);
        int (*nextPort)(Seq*, PortInfo*);
#define POCKET_ALSA_LOAD(var, sym) load(var, "snd_seq_" sym)
        POCKET_ALSA_LOAD(allocateClient, "client_info_malloc");
        POCKET_ALSA_LOAD(freeClient, "client_info_free");
        POCKET_ALSA_LOAD(setClient, "client_info_set_client");
        POCKET_ALSA_LOAD(getClient, "client_info_get_client");
        POCKET_ALSA_LOAD(getClientName, "client_info_get_name");
        POCKET_ALSA_LOAD(nextClient, "query_next_client");
        POCKET_ALSA_LOAD(allocatePort, "port_info_malloc");
        POCKET_ALSA_LOAD(freePort, "port_info_free");
        POCKET_ALSA_LOAD(setPortClient, "port_info_set_client");
        POCKET_ALSA_LOAD(setPort, "port_info_set_port");
        POCKET_ALSA_LOAD(getPort, "port_info_get_port");
        POCKET_ALSA_LOAD(getPortName, "port_info_get_name");
        POCKET_ALSA_LOAD(caps, "port_info_get_capability");
        POCKET_ALSA_LOAD(nextPort, "query_next_port");
#undef POCKET_ALSA_LOAD
        ClientInfo* client;
        PortInfo* port;
        if (allocateClient(&client) < 0) throw std::runtime_error("Cannot allocate ALSA client info");
        if (allocatePort(&port) < 0) {
            freeClient(client);
            throw std::runtime_error("Cannot allocate ALSA port info");
        }
        const unsigned readable = SNDRV_SEQ_PORT_CAP_READ | SNDRV_SEQ_PORT_CAP_SUBS_READ;
        setClient(client, -1);
        while (nextClient(seq_, client) >= 0) {
            const int id = getClient(client);
            setPortClient(port, id);
            setPort(port, -1);
            while (nextPort(seq_, port) >= 0) {
                if ((caps(port) & readable) == readable) {
                    std::printf("%d:%d %s / %s\n", id, getPort(port), getClientName(client), getPortName(port));
                }
            }
        }
        freePort(port);
        freeClient(client);
    }

    template<class Note, class Control, class Reset, class Pulse>
    void listen(int client, int sourcePort, int miniClient, int miniPort, Note note, Control control, Reset reset, Pulse pulse) {
        const int local = port_(seq_, "Schema Pocket listener",
            SNDRV_SEQ_PORT_CAP_WRITE | SNDRV_SEQ_PORT_CAP_SUBS_WRITE,
            SNDRV_SEQ_PORT_TYPE_MIDI_GENERIC | SNDRV_SEQ_PORT_TYPE_APPLICATION);
        if (local < 0)
            throw std::runtime_error("Cannot create ALSA listener port");
        if (connect_(seq_, local, 0, 1) < 0)
            throw std::runtime_error("Cannot subscribe to ALSA device changes");
        if (connect_(seq_, local, client, sourcePort) < 0)
            throw std::runtime_error("Cannot subscribe to selected ALSA source");
        if (miniClient >= 0 && connect_(seq_, local, miniClient, miniPort) < 0)
            throw std::runtime_error("Cannot subscribe to MiniLab MIDI");
        pollfd descriptor{};
        if (pollCount_(seq_, POLLIN) != 1 || poll_(seq_, &descriptor, 1, POLLIN) != 1)
            throw std::runtime_error("Cannot poll ALSA input");
        for (;;) {
            pulse();
            snd_seq_event* event = nullptr;
            const int result = read_(seq_, &event);
            if (result == -EAGAIN) {
                const int ready = ::poll(&descriptor, 1, 250);
                if ((ready < 0 && errno != EINTR) ||
                    (ready > 0 && (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))))
                    throw std::runtime_error("ALSA poll failed");
                continue;
            }
            if (result < 0) throw std::runtime_error("ALSA read failed");
            if (!event) continue;
            const snd_seq_event value = *event;
            free_(event);
            if (value.source.client == client && value.source.port == sourcePort) {
                if (value.type == SNDRV_SEQ_EVENT_NOTEON || value.type == SNDRV_SEQ_EVENT_NOTEOFF) {
                    note(1 + value.data.note.channel, value.data.note.note,
                        value.type == SNDRV_SEQ_EVENT_NOTEON && value.data.note.velocity);
                }
            } else if (value.source.client == miniClient && value.source.port == miniPort) {
                if (value.type == SNDRV_SEQ_EVENT_CONTROLLER)
                    control(static_cast<int>(value.data.control.param), value.data.control.value);
                if (value.type == SNDRV_SEQ_EVENT_PITCHBEND)
                    control(-1, value.data.control.value);
            } else if (value.source.client == 0 && value.source.port == 1 &&
                       (value.type == SNDRV_SEQ_EVENT_CLIENT_EXIT || value.type == SNDRV_SEQ_EVENT_PORT_EXIT) &&
                       ((value.data.addr.client == client &&
                         (value.type == SNDRV_SEQ_EVENT_CLIENT_EXIT || value.data.addr.port == sourcePort)) ||
                        (value.data.addr.client == miniClient &&
                         (value.type == SNDRV_SEQ_EVENT_CLIENT_EXIT || value.data.addr.port == miniPort)))) {
                reset();
                return;
            }
        }
    }
};
}
#endif
