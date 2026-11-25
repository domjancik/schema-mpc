#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <ctime>
#include <string_view>

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <sound/asequencer.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {
struct UsbPacket {
    uint64_t id;
    uint8_t type, transfer, endpoint, device;
    uint16_t bus;
    uint8_t noSetup, noData;
    int64_t seconds;
    int32_t micros, status;
    uint32_t length, captured;
    uint8_t setup[8], reserved[16];
};
static_assert(sizeof(UsbPacket) == 64);
struct UsbRead { UsbPacket* packet; void* data; size_t capacity; };

bool writePacket(char direction, uint64_t micros, const uint8_t* bytes, size_t length) {
    static constexpr char digits[] = "0123456789abcdef";
    if (std::printf("%c\t%llu\t", direction, static_cast<unsigned long long>(micros)) < 0) return false;
    for (size_t i = 0; i < length; ++i) {
        if (std::putchar(digits[bytes[i] >> 4]) == EOF ||
            std::putchar(digits[bytes[i] & 15]) == EOF) return false;
    }
    return std::putchar('\n') != EOF && std::fflush(stdout) == 0;
}

uint64_t microsNow() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * uint64_t{1000000} + now.tv_nsec / 1000;
}

bool sameDevice(const char* port, unsigned device) {
    char path[100];
    std::snprintf(path, sizeof(path), "/sys/bus/usb/devices/%s/devnum", port);
    FILE* file = std::fopen(path, "r");
    if (!file) return false;
    unsigned current = 0;
    bool ok = std::fscanf(file, "%u", &current) == 1 && current == device;
    std::fclose(file);
    return ok;
}

int usb(unsigned bus, unsigned device, unsigned in, unsigned out, const char* port) {
    if (!bus || bus > 255 || !device || device > 127 || in < 0x81 || in > 0x8f ||
        !out || out > 15 || !sameDevice(port, device)) return 2;
    char name[32];
    std::snprintf(name, sizeof(name), "/dev/usbmon%u", bus);
    const int fd = open(name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { std::perror("usbmon open"); return 2; }
    pollfd ready[]{{fd, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
    uint8_t payload[4096]{};
    UsbPacket packet{};
    UsbRead request{&packet, payload, sizeof(payload)};
    auto checkAt = microsNow();
    std::puts("READY");
    std::fflush(stdout);
    for (;;) {
        const int count = poll(ready, 2, 500);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 || ready[1].revents || (ready[0].revents & (POLLERR | POLLHUP | POLLNVAL))) break;
        const auto now = microsNow();
        if (now >= checkAt) {
            if (!sameDevice(port, device)) break;
            checkAt = now + 500000;
        }
        if (!(ready[0].revents & POLLIN)) continue;
        if (ioctl(fd, _IOW(0x92, 10, UsbRead), &request) < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            break;
        }
        if (packet.bus != bus || packet.device != device || packet.transfer != 3 ||
            packet.noData || !packet.length || packet.length > sizeof(payload) ||
            packet.captured != packet.length || packet.length % 4) continue;
        const bool incoming = packet.endpoint == in && packet.type == 'C' && packet.status == 0;
        const bool outgoing = packet.endpoint == out && packet.type == 'S';
        if ((incoming || outgoing) && !writePacket(incoming ? 'U' : 'D',
                packet.seconds * uint64_t{1000000} + packet.micros, payload, packet.length)) break;
    }
    close(fd);
    return 0;
}

struct Seq;
struct MidiDecoder;
template<class F> bool load(void* library, F& function, const char* symbol) {
    function = reinterpret_cast<F>(dlsym(library, symbol));
    return function != nullptr;
}

struct Source { char direction; unsigned client, port; };

int alsa(const Source* sources, size_t count) {
    void* library = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!library) return 2;
    int (*openSeq)(Seq**, const char*, int, int), (*closeSeq)(Seq*);
    int (*port)(Seq*, const char*, unsigned, unsigned);
    int (*connectFrom)(Seq*, int, int, int);
    int (*read)(Seq*, snd_seq_event**), (*freeEvent)(snd_seq_event*);
    int (*descriptor)(Seq*, pollfd*, unsigned, short);
    int (*newMidi)(size_t, MidiDecoder**);
    void (*freeMidi)(MidiDecoder*), (*noStatus)(MidiDecoder*, int);
    long (*decode)(MidiDecoder*, unsigned char*, long, const snd_seq_event*);
    if (!load(library, openSeq, "snd_seq_open") || !load(library, closeSeq, "snd_seq_close") ||
        !load(library, port, "snd_seq_create_simple_port") || !load(library, connectFrom, "snd_seq_connect_from") ||
        !load(library, read, "snd_seq_event_input") || !load(library, freeEvent, "snd_seq_free_event") ||
        !load(library, descriptor, "snd_seq_poll_descriptors") || !load(library, newMidi, "snd_midi_event_new") ||
        !load(library, freeMidi, "snd_midi_event_free") || !load(library, noStatus, "snd_midi_event_no_status") ||
        !load(library, decode, "snd_midi_event_decode")) return 2;
    Seq* seq = nullptr;
    if (openSeq(&seq, "default", 2, 1) < 0) return 2;
    const int local = port(seq, "Schema Recorder MIDI mirror",
        SNDRV_SEQ_PORT_CAP_WRITE | SNDRV_SEQ_PORT_CAP_SUBS_WRITE, SNDRV_SEQ_PORT_TYPE_APPLICATION);
    if (local < 0 || connectFrom(seq, local, 0, 1) < 0) return 2;
    for (size_t i = 0; i < count; ++i) {
        if (connectFrom(seq, local, sources[i].client, sources[i].port) < 0) {
            std::fprintf(stderr, "ALSA refused source %u:%u\n", sources[i].client, sources[i].port);
            return 2;
        }
    }
    MidiDecoder* midi = nullptr;
    static uint8_t data[65536];
    if (newMidi(sizeof(data), &midi) < 0) return 2;
    noStatus(midi, 1);
    pollfd ready[2]{};
    if (descriptor(seq, ready, 1, POLLIN) != 1) return 2;
    ready[1] = {STDIN_FILENO, POLLIN, 0};
    bool running = true;
    std::puts("READY");
    std::fflush(stdout);
    while (running) {
        const int found = poll(ready, 2, 500);
        if (found < 0 && errno == EINTR) continue;
        if (found < 0 || ready[1].revents || (ready[0].revents & (POLLERR | POLLHUP | POLLNVAL))) break;
        if (!(ready[0].revents & POLLIN)) continue;
        for (unsigned work = 0; work < 64 && running; ++work) {
            snd_seq_event* event = nullptr;
            if (read(seq, &event) < 0 || !event) break;
            for (size_t i = 0; i < count; ++i) {
                const auto& source = sources[i];
                if (event->source.client == source.client && event->source.port == source.port) {
                    const auto size = decode(midi, data, sizeof(data), event);
                    if (size > 0) running = writePacket(source.direction, microsNow(), data, size);
                } else if (event->source.client == 0 && event->source.port == 1 &&
                           event->data.addr.client == source.client &&
                           (event->type == SNDRV_SEQ_EVENT_CLIENT_EXIT ||
                            (event->type == SNDRV_SEQ_EVENT_PORT_EXIT && event->data.addr.port == source.port))) {
                    running = false;
                }
            }
            freeEvent(event);
        }
    }
    freeMidi(midi);
    closeSeq(seq);
    dlclose(library);
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc == 7 && std::string_view(argv[1]) == "usb")
        return usb(std::strtoul(argv[2], nullptr, 10), std::strtoul(argv[3], nullptr, 10),
                   std::strtoul(argv[4], nullptr, 16), std::strtoul(argv[5], nullptr, 16), argv[6]);
    if ((argc == 3 || argc == 4) && std::string_view(argv[1]) == "alsa") {
        Source sources[2]{};
        for (int i = 2; i < argc; ++i) {
            auto& source = sources[i-2];
            char extra = 0;
            if (std::sscanf(argv[i], "%c%u:%u%c", &source.direction, &source.client, &source.port, &extra) != 3 ||
                (source.direction != 'U' && source.direction != 'D') || !source.client ||
                source.client > 255 || source.port > 255) return 2;
        }
        return alsa(sources, argc-2);
    }
    return 2;
}
