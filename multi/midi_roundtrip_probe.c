#include <dlfcn.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <time.h>
#include <signal.h>
#include <sound/asequencer.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct snd_seq snd_seq_t;
typedef struct snd_seq_event Event;

enum { SourceChannel = 0, DestinationChannel = 1, Transpose = 12, FilterCC = 74 };

static Event outgoing(unsigned port, unsigned type)
{
    return (Event){
        .type = type, .queue = SNDRV_SEQ_QUEUE_DIRECT, .source.port = port,
        .dest = {SNDRV_SEQ_ADDRESS_SUBSCRIBERS, SNDRV_SEQ_ADDRESS_UNKNOWN},
    };
}

static int transform(const Event *input, unsigned output, Event events[2])
{
    if (input->type != SNDRV_SEQ_EVENT_NOTEON && input->type != SNDRV_SEQ_EVENT_NOTEOFF) return 0;
    const struct snd_seq_ev_note *note = &input->data.note;
    if (note->channel != SourceChannel || note->note + Transpose > 127) return 0;
    const bool on = input->type == SNDRV_SEQ_EVENT_NOTEON && note->velocity != 0;
    int count = 0;
    if (on) {
        Event cc = outgoing(output, SNDRV_SEQ_EVENT_CONTROLLER);
        cc.data.control = (struct snd_seq_ev_ctrl){
            .channel = DestinationChannel, .param = FilterCC, .value = note->velocity,
        };
        events[count++] = cc;
    }
    Event transposed = outgoing(output, on ? SNDRV_SEQ_EVENT_NOTEON : SNDRV_SEQ_EVENT_NOTEOFF);
    transposed.data.note = (struct snd_seq_ev_note){
        .channel = DestinationChannel, .note = note->note + Transpose, .velocity = on ? note->velocity : 0,
    };
    events[count++] = transposed;
    return count;
}

static int self_test(void)
{
    Event input = {.type = SNDRV_SEQ_EVENT_NOTEON, .data.note = {.note = 48, .velocity = 90}};
    Event output[2];
    int count = transform(&input, 1, output);
    if (count != 2 || output[0].type != SNDRV_SEQ_EVENT_CONTROLLER ||
        output[0].data.control.channel != 1 || output[0].data.control.param != 74 ||
        output[0].data.control.value != 90 || output[1].type != SNDRV_SEQ_EVENT_NOTEON ||
        output[1].data.note.channel != 1 || output[1].data.note.note != 60) {
        fputs("Expected channel 2 CC 74 and a note transposed up one octave\n", stderr);
        return 1;
    }
    input.type = SNDRV_SEQ_EVENT_NOTEON;
    input.data.note.velocity = 0;
    if (transform(&input, 1, output) != 1 || output[0].type != SNDRV_SEQ_EVENT_NOTEOFF ||
        output[0].data.note.note != 60) return 1;
    input.data.note.channel = 1;
    if (transform(&input, 1, output) != 0) return 1;
    input.data.note.channel = 0;
    input.data.note.note = 120;
    if (transform(&input, 1, output) != 0) return 1;
    return 0;
}

static volatile sig_atomic_t running = 1;

static void stop(int signal_number)
{
    (void)signal_number;
    running = 0;
}

typedef int (*Send)(snd_seq_t *, Event *);

static bool emit(snd_seq_t *seq, Send send, Event *event)
{
    int rc = send(seq, event);
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    const struct snd_seq_ev_note *note = &event->data.note;
    const struct snd_seq_ev_ctrl *cc = &event->data.control;
    if (event->type == SNDRV_SEQ_EVENT_CONTROLLER)
        printf("%ld.%03ld OUT CC ch=%u cc=%u value=%d rc=%d\n", (long)time.tv_sec, time.tv_nsec / 1000000,
               cc->channel + 1, cc->param, cc->value, rc);
    else
        printf("%ld.%03ld OUT %s ch=%u note=%u velocity=%u rc=%d\n", (long)time.tv_sec, time.tv_nsec / 1000000,
               event->type == SNDRV_SEQ_EVENT_NOTEON ? "ON" : "OFF", note->channel + 1, note->note, note->velocity, rc);
    return rc >= 0;
}

static unsigned panic_notes(snd_seq_t *seq, Send send, unsigned port, bool held[128], const char *reason)
{
    unsigned count = 0, remaining = 0;
    for (unsigned pitch = 0; pitch < 128; ++pitch) {
        if (!held[pitch]) continue;
        Event off = outgoing(port, SNDRV_SEQ_EVENT_NOTEOFF);
        off.data.note = (struct snd_seq_ev_note){.channel = DestinationChannel, .note = pitch};
        if (emit(seq, send, &off)) {
            held[pitch] = false;
            ++count;
        } else {
            ++remaining;
        }
    }
    Event cc = outgoing(port, SNDRV_SEQ_EVENT_CONTROLLER);
    cc.data.control = (struct snd_seq_ev_ctrl){.channel = DestinationChannel, .param = 123};
    emit(seq, send, &cc);
    printf("PANIC reason=%s released=%u remaining=%u\n", reason, count, remaining);
    return remaining;
}

static int address_byte(const char *text)
{
    char *end;
    const long value = strtol(text, &end, 10);
    return *text && !*end && value >= 0 && value < SNDRV_SEQ_ADDRESS_UNKNOWN ? (int)value : -1;
}

static int send_mmc(snd_seq_t *seq, Send send, unsigned source, unsigned client, unsigned port,
                    const char *command)
{
    unsigned char locate[] = {0xf0, 0x7f, 0x7f, 0x06, 0x44, 0x06, 0x01, 0, 0, 0, 0, 0, 0xf7};
    unsigned char transport[] = {0xf0, 0x7f, 0x7f, 0x06, 0x01, 0xf7};
    Event event = outgoing(source, SNDRV_SEQ_EVENT_SYSEX);
    event.flags = SNDRV_SEQ_EVENT_LENGTH_VARIABLE;
    event.dest = (struct snd_seq_addr){client, port};
    if (!strcmp(command, "play-start")) {
        event.data.ext.len = sizeof locate;
        event.data.ext.ptr = locate;
        if (send(seq, &event) < 0) return 1;
        usleep(100000);
        transport[4] = 0x03; // Deferred Play, as used by MPC.
    }
    event.data.ext.len = sizeof transport;
    event.data.ext.ptr = transport;
    if (send(seq, &event) < 0) return 1;
    printf("Sent MMC %s to %u:%u\n", command, client, port);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--self-test")) return self_test();
    const bool mmc = argc == 5 && !strcmp(argv[1], "--mmc") &&
        (!strcmp(argv[4], "stop") || !strcmp(argv[4], "play-start"));
    const int client = mmc ? address_byte(argv[2]) : -1;
    const int port = mmc ? address_byte(argv[3]) : -1;
    if (argc != 1 && (!mmc || client < 0 || port < 0)) {
        fprintf(stderr, "Usage: %s [--self-test | --mmc CLIENT PORT stop|play-start]\n", argv[0]);
        return 2;
    }
    void *library = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    int (*open_seq)(snd_seq_t **, const char *, int, int) = dlsym(library, "snd_seq_open");
    int (*name_seq)(snd_seq_t *, const char *) = dlsym(library, "snd_seq_set_client_name");
    int (*make_port)(snd_seq_t *, const char *, unsigned, unsigned) = dlsym(library, "snd_seq_create_simple_port");
    int (*receive)(snd_seq_t *, Event **) = dlsym(library, "snd_seq_event_input");
    int (*close_seq)(snd_seq_t *) = dlsym(library, "snd_seq_close");
    int (*client_id)(snd_seq_t *) = dlsym(library, "snd_seq_client_id");
    Send send = dlsym(library, "snd_seq_event_output_direct");
    if (!open_seq || !name_seq || !make_port || !receive || !close_seq || !client_id || !send) return 1;
    snd_seq_t *seq = NULL;
    if (open_seq(&seq, "default", 3, 1) < 0) return 1;
    const unsigned type = SNDRV_SEQ_PORT_TYPE_MIDI_GENERIC | SNDRV_SEQ_PORT_TYPE_APPLICATION;
    if (mmc) {
        const int source = make_port(seq, "Schéma transport", SNDRV_SEQ_PORT_CAP_READ, type);
        const int result = source < 0 ? 1 : send_mmc(seq, send, source, client, port, argv[4]);
        close_seq(seq);
        return result;
    }
    if (name_seq(seq, "Schema MIDI Spike") < 0) {
        close_seq(seq);
        return 1;
    }
    const int input = make_port(seq, "From MPC", SNDRV_SEQ_PORT_CAP_WRITE | SNDRV_SEQ_PORT_CAP_SUBS_WRITE, type);
    const int output = make_port(seq, "To MPC", SNDRV_SEQ_PORT_CAP_READ | SNDRV_SEQ_PORT_CAP_SUBS_READ, type);
    if (input < 0 || output < 0) {
        close_seq(seq);
        return 1;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    bool held[128] = {0};
    unsigned active = 0;
    printf("READY client=%d input=%d output=%d\n", client_id(seq), input, output);
    while (running) {
        Event *event;
        const int rc = receive(seq, &event);
        if (rc == -EAGAIN || rc == -EINTR) {
            usleep(2000);
            continue;
        }
        if (rc < 0) {
            fprintf(stderr, "ALSA input failed: %d\n", rc);
            break;
        }
        if (event->dest.port != input) continue;
        const unsigned type = event->type;
        if (type == SNDRV_SEQ_EVENT_STOP || type == SNDRV_SEQ_EVENT_RESET ||
            (type == SNDRV_SEQ_EVENT_CONTROLLER && event->data.control.channel == SourceChannel &&
             (event->data.control.param == 120 || event->data.control.param == 123))) {
            active = panic_notes(seq, send, output, held,
                type == SNDRV_SEQ_EVENT_STOP ? "midi-stop" : "incoming-reset");
            continue;
        }
        if (type != SNDRV_SEQ_EVENT_NOTEON && type != SNDRV_SEQ_EVENT_NOTEOFF) continue;
        printf("IN type=%u source=%u:%u ch=%u note=%u velocity=%u\n", type, event->source.client,
               event->source.port, event->data.note.channel + 1, event->data.note.note, event->data.note.velocity);
        Event processed[2];
        const int count = transform(event, output, processed);
        for (int i = 0; i < count; ++i) {
            Event *out = &processed[i];
            if (!emit(seq, send, out) || out->type == SNDRV_SEQ_EVENT_CONTROLLER) continue;
            const unsigned pitch = out->data.note.note;
            const bool on = out->type == SNDRV_SEQ_EVENT_NOTEON;
            if (held[pitch] != on) {
                held[pitch] = on;
                if (on) ++active;
                else --active;
            }
        }
        printf("HELD count=%u\n", active);
    }
    panic_notes(seq, send, output, held, "probe-exit");
    close_seq(seq);
    return 0;
}
