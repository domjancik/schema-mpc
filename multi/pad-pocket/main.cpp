#include "alsa_input.h"
#include "editor_selection.h"
#include "map.h"
#include "../../live-recorder/mpc-plugin/src/RecorderWire.h"
#include <charconv>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#ifdef __linux__
#include "editor_socket_linux.h"
#include <arpa/inet.h>
#include <chrono>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace pocket {
constexpr const char* actions[]{"select", "alternate-select", "mode", "shift", "record", "stop", "mark", "page", "reset", "bind", "hold", "release", "absolute", "relative"};
constexpr const char* modes[]{"stack", "fixtures", "recorder", "parameters"};

int number(std::string_view text, int minimum, int maximum) {
    int result = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        result < minimum || result > maximum) throw std::runtime_error("Invalid numeric option");
    return result;
}

Notes profile(std::string_view text) {
    Notes notes{};
    std::array<bool, 128> used{};
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const auto delimiter = text.find(',');
        if ((i == notes.size() - 1) != (delimiter == std::string_view::npos))
            throw std::runtime_error("Supply exactly 16 pad notes");
        const int note = number(text.substr(0, delimiter), 0, 127);
        if (used[note]) throw std::runtime_error("Pad notes must be unique");
        used[note] = true;
        notes[i] = note;
        if (delimiter != std::string_view::npos) text.remove_prefix(delimiter + 1);
    }
    return notes;
}

struct Options {
    bool list = false;
    bool compact = false;
    bool feedback = false;
    bool nativePads = false;
    int channel = 10;
    int pages = 4;
    int client = -1;
    int port = -1;
    int miniClient = -1;
    int miniPort = -1;
    Mode mode = Mode::Stack;
    std::optional<Editor> editor;
    Notes notes = defaultNotes;
    std::string_view alsa = "default";
    std::string_view recorderIp, tokenFile;
};

Options options(int argc, char** argv) {
    Options result;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        if (flag == "--list") {
            result.list = true;
            continue;
        }
        if (flag == "--feedback-json") {
            result.feedback = true;
            continue;
        }
        if (flag == "--native-pads") {
            result.nativePads = true;
            continue;
        }
        if (++i == argc) throw std::runtime_error("Option requires an argument");
        const std::string_view arg = argv[i];
        if (flag == "--source" || flag == "--minilab") {
            const auto colon = arg.find(':');
            if (colon == arg.npos) throw std::runtime_error("Specify an ALSA CLIENT:PORT");
            const int client = number(arg.substr(0, colon), 1, 255);
            const int port = number(arg.substr(colon + 1), 0, 255);
            if (flag == "--source") {
                result.client = client;
                result.port = port;
            } else {
                result.miniClient = client;
                result.miniPort = port;
            }
        } else if (flag == "--alsa-device") {
            result.alsa = arg;
        } else if (flag == "--layout") {
            if (arg != "3x3" && arg != "3x4") throw std::runtime_error("Layout must be 3x3 or 3x4");
            result.compact = arg == "3x3";
        } else if (flag == "--channel") {
            result.channel = arg == "any" ? 0 : number(arg, 1, 16);
        } else if (flag == "--pages") {
            result.pages = number(arg, 1, 256);
        } else if (flag == "--mode") {
            int mode = 0;
            while (mode < 4 && arg != modes[mode]) ++mode;
            if (mode == 4) throw std::runtime_error("Mode must be stack, fixtures, recorder, or parameters");
            result.mode = static_cast<Mode>(mode);
        } else if (flag == "--notes") {
            result.notes = profile(arg);
        } else if (flag == "--editor") {
            if (arg != "session" && arg != "audio")
                throw std::runtime_error("Editor must be session or audio");
            result.editor = arg == "session" ? Editor::Session : Editor::Audio;
        } else if (flag == "--recorder-ip") {
            result.recorderIp = arg;
        } else if (flag == "--recorder-token-file") {
            result.tokenFile = arg;
        } else {
            throw std::runtime_error("Unknown option");
        }
    }
    if (result.recorderIp.empty() != result.tokenFile.empty())
        throw std::runtime_error("Provide both recorder IP and token file");
    if (result.list && (result.client >= 0 || !result.recorderIp.empty() || result.editor))
        throw std::runtime_error("--list only discovers ALSA sources");
    if (!result.recorderIp.empty() && result.client < 0)
        throw std::runtime_error("Recorder control requires a live ALSA source");
    if (result.editor && result.client < 0)
        throw std::runtime_error("Editor control requires a live ALSA source");
    if (result.nativePads && result.editor != Editor::Session)
        throw std::runtime_error("--native-pads requires --editor session");
    if (result.miniClient >= 0 && (result.client < 0 || result.editor != Editor::Session ||
        (result.client == result.miniClient && result.port == result.miniPort)))
        throw std::runtime_error("MiniLab requires a separate port and the Session editor");
    return result;
}

void write(const Event& e) {
    std::cout << "{\"action\":\"" << actions[static_cast<int>(e.action)]
              << "\",\"mode\":\"" << modes[static_cast<int>(e.mode)]
              << "\",\"page\":" << e.page << ",\"pad\":" << e.pad << ",\"slot\":" << e.slot
              << ",\"shifted\":" << (e.shifted ? "true" : "false") << "}\n" << std::flush;
}

void writeColors(const Mapping& map) {
    std::cout << "{\"feedback\":[";
    for (int pad = 0; pad < 16; ++pad) {
        if (pad) std::cout << ',';
        std::cout << "\"#" << feedback(map, pad) << '"';
    }
    std::cout << "]}\n" << std::flush;
}

#ifdef __linux__
class RecorderRemote {
    int socket_ = -1;
    recorder::Token token_{};
    uint16_t id_ = 0;
public:
    RecorderRemote(const RecorderRemote&) = delete;
    RecorderRemote& operator=(const RecorderRemote&) = delete;
    RecorderRemote(std::string_view ip, std::string_view path) {
        std::ifstream file(path.data());
        std::array<char, 36> hex{};
        file.read(hex.data(), hex.size());
        std::string_view value(hex.data(), file.gcount());
        while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) value.remove_suffix(1);
        if (!file.eof() || !recorder::parseToken(value, token_))
            throw std::runtime_error("Cannot read 32-hex-digit recorder token");
        sockaddr_in dest{};
        dest.sin_family = AF_INET;
        dest.sin_port = htons(19111);
        if (inet_pton(AF_INET, ip.data(), &dest.sin_addr) != 1)
            throw std::runtime_error("Recorder IP must be an IPv4 address");
        socket_ = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (socket_ < 0) throw std::runtime_error("Cannot open recorder socket");
        if (connect(socket_, reinterpret_cast<sockaddr*>(&dest), sizeof(dest)) != 0) {
            close(socket_);
            throw std::runtime_error("Cannot connect recorder socket");
        }
    }
    ~RecorderRemote() { close(socket_); }

    bool accept(Action action) {
        recorder::Command command;
        switch (action) {
            case Action::Record: command = recorder::Command::Start; break;
            case Action::Stop: command = recorder::Command::Stop; break;
            case Action::Mark: command = recorder::Command::Mark; break;
            default: return false;
        }
        if (++id_ == 0) ++id_;
        const auto request = recorder::makeRequest(command, id_, token_);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
        const char* status = "timeout";
        bool accepted = false;
        if (send(socket_, request.data(), request.size(), 0) != static_cast<ssize_t>(request.size())) {
            status = "unreachable";
        } else {
            pollfd fd{socket_, POLLIN, 0};
            while (std::chrono::steady_clock::now() < deadline) {
                const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(
                    deadline - std::chrono::steady_clock::now()).count();
                if (wait <= 0 || poll(&fd, 1, static_cast<int>(wait)) <= 0) break;
                std::array<uint8_t, recorder::MaxResponse + 1> buffer{};
                const auto count = recv(socket_, buffer.data(), buffer.size(), 0);
                if (count < 0 && errno != EAGAIN && errno != EINTR) {
                    status = "unreachable";
                    break;
                }
                recorder::Response response{};
                if (count > 0 && recorder::decodeResponse(buffer.data(), count, command, id_, response)) {
                    status = response.code == 0 ? "accepted" : response.code == 1 ? "unavailable" : "busy";
                    accepted = response.code == 0;
                    break;
                }
            }
        }
        std::cout << "{\"recorder\":\"" << actions[static_cast<int>(action)]
                  << "\",\"status\":\"" << status << "\"}\n" << std::flush;
        return accepted;
    }
};
#endif

template<class Write>
void replay(Mapping& map, Write emit) {
    std::string line;
    unsigned lineNumber = 0;
    while (std::getline(std::cin, line)) {
        ++lineNumber;
        std::istringstream input(line);
        std::string kind, extra;
        if (!(input >> kind) || kind.front() == '#') continue;
        if (kind == "reset" && !(input >> extra)) {
            emit(map.reset());
            continue;
        }
        int channel, note, velocity;
        if ((kind != "on" && kind != "off") || !(input >> channel >> note >> velocity) ||
            input >> extra || channel < 1 || channel > 16 || note < 0 || note > 127 ||
            velocity < 0 || velocity > 127)
            throw std::runtime_error("Invalid replay event on line " + std::to_string(lineNumber));
        if (const auto e = map.note(channel, note, kind == "on" && velocity != 0)) emit(*e);
    }
}
}

int main(int argc, char** argv) {
    using namespace pocket;
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "No source: replay on/off CHANNEL NOTE VELOCITY and reset from stdin\n"
                      << "--list | --source CLIENT:PORT [--alsa-device default]\n"
                      << "--layout 3x4|3x3 --mode stack|fixtures|recorder|parameters --pages COUNT\n"
                      << "--channel 1..16|any --notes TOP-TO-BOTTOM CSV --feedback-json\n"
                      << "Optional live editor: --editor session|audio [--minilab CLIENT:PORT] [--native-pads]\n"
                      << "Optional live recorder: --recorder-ip ADDRESS --recorder-token-file FILE\n";
            return 0;
        }
        const auto flags = options(argc, argv);
        Mapping map(flags.compact, flags.channel, flags.notes, flags.mode, flags.pages, flags.miniClient >= 0);
        if (flags.list || flags.client >= 0) {
#ifdef __linux__
            Alsa alsa(flags.alsa.data());
            if (flags.list) {
                alsa.list();
                return 0;
            }
            std::unique_ptr<RecorderRemote> remote;
            if (!flags.recorderIp.empty())
                remote = std::make_unique<RecorderRemote>(flags.recorderIp, flags.tokenFile);
            std::unique_ptr<EditorSender> editor;
            if (flags.editor)
                editor = std::make_unique<EditorSender>(*flags.editor);
            if (flags.feedback) writeColors(map);
            const auto emit = [&](const Event& event) {
                using Kind = SelectionKind;
                if (event.action != Action::Absolute && event.action != Action::Relative) {
                    write(event);
                    if (flags.feedback) writeColors(map);
                }
                if (editor) {
                    std::optional<Selection> packet;
                    if (event.action == Action::Select && event.slot >= 0 && event.slot < 64 &&
                        (event.mode == Mode::Stack || (event.mode == Mode::Fixtures && flags.editor == Editor::Session))) {
                        packet = Selection{event.mode == Mode::Stack ? Kind::Block : Kind::Fixture,
                                           static_cast<unsigned char>(event.slot)};
                    } else if (flags.editor == Editor::Session) {
                        const auto slot = static_cast<unsigned char>(event.slot < 0 ? 0 : event.slot);
                        switch (event.action) {
                        case Action::Mode:
                            packet = Selection{event.mode == Mode::Parameters ? Kind::Parameters : Kind::Leave,
                                               static_cast<unsigned char>(map.compact() ? 0 : 1)};
                            break;
                        case Action::Reset: packet = Selection{Kind::Leave, 0}; break;
                        case Action::Bind: packet = Selection{Kind::Bind, slot}; break;
                        case Action::Hold: packet = Selection{Kind::Hold, slot}; break;
                        case Action::Release: packet = Selection{Kind::Release, slot}; break;
                        case Action::Absolute: packet = Selection{Kind::Absolute, slot, event.value}; break;
                        case Action::Relative: packet = Selection{Kind::Relative, slot, event.value}; break;
                        default: break;
                        }
                    }
                    if (packet && !editor->send(*packet) &&
                        event.action != Action::Absolute && event.action != Action::Relative)
                        std::cerr << "Editor unavailable. Check the plug-in and Pocket control or Pads switch.\n";
                }
                if (remote) remote->accept(event.action);
            };
            if (!flags.nativePads && flags.mode == Mode::Parameters)
                emit({Action::Mode, Mode::Parameters, 0, -1, -1, false});
            std::chrono::steady_clock::time_point nextPulse{};
            EditorReceiver recorderCommands(Editor::Recorder);
            alsa.listen(flags.client, flags.port, flags.miniClient, flags.miniPort, [&](int channel, int note, bool pressed) {
                if (flags.nativePads) {
                    if (flags.channel && channel != flags.channel) return;
                    const auto pad = std::find(flags.notes.begin(), flags.notes.end(), note);
                    if (pad != flags.notes.end())
                        editor->send({SelectionKind::Pad, static_cast<unsigned char>(pad-flags.notes.begin()), pressed});
                } else if (const auto event = map.note(channel, note, pressed)) emit(*event);
            }, [&](int cc, int value) {
                if (flags.nativePads) {
                    if (cc < 0 && std::abs(value) >= 256) editor->send({SelectionKind::Relative, 0, value});
                    if (cc == 1 || cc == 11) editor->send({SelectionKind::Absolute, 0, value});
                } else if (const auto event = cc < 0 ? map.pitch(value) : map.expression(cc, value)) emit(*event);
            }, [&] {
                if (flags.nativePads) editor->send({SelectionKind::Gone, 0});
                else emit(map.reset());
            }, [&] {
                const auto now = std::chrono::steady_clock::now();
                recorderCommands.poll(flags.nativePads && bool(remote), now, [&](Selection event) {
                    if (event.kind != SelectionKind::RecorderCommand) return;
                    constexpr Action controls[] = {Action::Record, Action::Stop, Action::Mark};
                    const bool accepted = remote->accept(controls[event.slot]);
                    editor->send({SelectionKind::RecorderReply, event.slot, accepted});
                });
                if (flags.nativePads && now >= nextPulse) {
                    editor->send({SelectionKind::Present, 0, bool(remote)});
                    nextPulse = now + std::chrono::milliseconds(500);
                }
            });
#else
            throw std::runtime_error("Live MIDI requires a Linux ALSA sequencer");
#endif
        } else {
            if (flags.feedback) writeColors(map);
            replay(map, [&](const Event& event) {
                write(event);
                if (flags.feedback) writeColors(map);
            });
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
