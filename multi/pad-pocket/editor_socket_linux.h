#pragma once
#include "editor_selection.h"

#include <chrono>
#include <cstring>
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
        const auto size = std::strlen(name);
        value.sun_family = AF_UNIX;
        std::memcpy(value.sun_path + 1, name, size);
        length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + size);
    }

    const sockaddr* get() const { return reinterpret_cast<const sockaddr*>(&value); }
};

class EditorSender {
    EditorAddress address_;
    int socket_;
public:
    explicit EditorSender(Editor editor)
        : address_(editor), socket_(socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)) {}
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
    EditorReceiver(const EditorReceiver&) = delete;
    EditorReceiver& operator=(const EditorReceiver&) = delete;
    ~EditorReceiver() { if (socket_ >= 0) close(socket_); }

    template<class Select>
    void poll(bool active, Clock::time_point now, Select select) {
        setActive(active, now);
        if (socket_ < 0) return;
        constexpr int WorkPerTick = 4;
        for (int i = 0; i < WorkPerTick; ++i) {
            std::array<unsigned char, 8> bytes{};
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
            if (const auto event = Selection::decode(bytes.data(), static_cast<std::size_t>(size)))
                select(*event);
        }
    }
};
}
