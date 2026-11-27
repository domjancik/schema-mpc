#pragma once
#include "editor_selection.h"

#include <chrono>
#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace pocket {
struct EditorAddress {
    sockaddr_un value{};
    socklen_t length = 0;

    explicit EditorAddress(Editor editor) {
        const char* name = editor == Editor::Session ? "schema.pocket.session.v1" :
            editor == Editor::Audio ? "schema.pocket.audio.v1" : "schema.pocket.recorder.v1";
        assign(name);
    }
    explicit EditorAddress(const char* name) { assign(name); }
    void assign(const char* name) {
        const auto size = std::strlen(name);
        value.sun_family = AF_UNIX;
        std::memcpy(value.sun_path + 1, name, size);
        length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + size);
    }

    const sockaddr* get() const { return reinterpret_cast<const sockaddr*>(&value); }
};

using LightFrame = std::array<unsigned char, 16>;
inline constexpr char LightSocket[] = "schema.pocket.lights.v1";

class EditorSender {
    EditorAddress address_;
    int socket_;
public:
    explicit EditorSender(Editor editor)
        : address_(editor), socket_(socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)) {}
    explicit EditorSender(const char* name)
        : address_(name), socket_(socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)) {}
    EditorSender(const EditorSender&) = delete;
    EditorSender& operator=(const EditorSender&) = delete;
    ~EditorSender() { if (socket_ >= 0) close(socket_); }

    bool send(Selection event) const {
        if (socket_ < 0) return false;
        if (event.kind >= SelectionKind::Parameters) {
            const auto bytes = event.encodeEdit();
            return sendto(socket_, bytes.data(), bytes.size(), MSG_DONTWAIT,
                          address_.get(), address_.length) == static_cast<ssize_t>(bytes.size());
        }
        const auto bytes = event.encode();
        return sendto(socket_, bytes.data(), bytes.size(), MSG_DONTWAIT,
                      address_.get(), address_.length) == static_cast<ssize_t>(bytes.size());
    }
    bool sendLights(const LightFrame& frame) const {
        if (socket_ < 0) return false;
        std::array<unsigned char, 20> bytes{'P', 'L', 'E', 'D'};
        std::memcpy(bytes.data() + 4, frame.data(), frame.size());
        return sendto(socket_, bytes.data(), bytes.size(), MSG_DONTWAIT,
                      address_.get(), address_.length) == static_cast<ssize_t>(bytes.size());
    }
};

class EditorReceiver {
    using Clock = std::chrono::steady_clock;
    EditorAddress address_;
    int socket_ = -1;
    Clock::time_point retryAt_{};

    void setActive(bool active, Clock::time_point now) {
        if (!active) {
            if (socket_ >= 0) {
                close(socket_);
                socket_ = -1;
            }
            retryAt_ = {};
            return;
        }
        if (socket_ >= 0 || now < retryAt_) return;
        retryAt_ = now + std::chrono::seconds(1);
        const int candidate = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (candidate < 0) return;
        const int enabled = 1;
        if (setsockopt(candidate, SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) != 0 ||
            bind(candidate, address_.get(), address_.length) != 0) {
            close(candidate);
            return;
        }
        socket_ = candidate;
    }

public:
    explicit EditorReceiver(Editor editor) : address_(editor) {}
    explicit EditorReceiver(const char* name) : address_(name) {}
    EditorReceiver(const EditorReceiver&) = delete;
    EditorReceiver& operator=(const EditorReceiver&) = delete;
    ~EditorReceiver() { if (socket_ >= 0) close(socket_); }
    bool bound() const { return socket_ >= 0; }

    bool waitUntil(Clock::time_point deadline) const {
        if (socket_ < 0) return false;
        pollfd ready{socket_, POLLIN, 0};
        for (;;) {
            const auto remaining = deadline - Clock::now();
            if (remaining <= Clock::duration::zero()) return false;
            const auto timeout = std::chrono::ceil<std::chrono::milliseconds>(remaining).count();
            const int result = ::poll(&ready, 1, static_cast<int>(timeout));
            if (result < 0 && errno == EINTR) continue;
            return result > 0 && (ready.revents & POLLIN);
        }
    }

    template<class Select>
    void poll(bool active, Clock::time_point now, Select select) {
        pollBytes<8>(active, now, [&](const auto& bytes, auto size) {
            if (const auto event = Selection::decode(bytes.data(), size)) select(*event);
        });
    }

    template<class Receive>
    void pollLights(Clock::time_point now, Receive receive) {
        pollBytes<20>(true, now, [&](const auto& bytes, auto size) {
            if (size != 20 || std::memcmp(bytes.data(), "PLED", 4) != 0) return;
            LightFrame frame{};
            std::memcpy(frame.data(), bytes.data() + 4, frame.size());
            for (auto color : frame) if (color > 9) return;
            receive(frame);
        });
    }

private:
    template<std::size_t Size, class Receive>
    void pollBytes(bool active, Clock::time_point now, Receive receive) {
        setActive(active, now);
        if (socket_ < 0) return;
        constexpr int WorkPerTick = 4;
        for (int i = 0; i < WorkPerTick; ++i) {
            std::array<unsigned char, Size> bytes{};
            alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(ucred))> control{};
            iovec buffer{bytes.data(), bytes.size()};
            msghdr message{};
            message.msg_iov = &buffer;
            message.msg_iovlen = 1;
            message.msg_control = control.data();
            message.msg_controllen = control.size();
            const auto size = recvmsg(socket_, &message, MSG_DONTWAIT);
            if (size < 0) return;
            if (message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) continue;
            const auto* header = CMSG_FIRSTHDR(&message);
            if (!header || header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_CREDENTIALS ||
                header->cmsg_len != CMSG_LEN(sizeof(ucred))) continue;
            ucred sender{};
            std::memcpy(&sender, CMSG_DATA(header), sizeof(sender));
            if (sender.uid != geteuid()) continue;
            receive(bytes, static_cast<std::size_t>(size));
        }
    }
};
}
