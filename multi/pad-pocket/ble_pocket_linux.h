#pragma once
#include "ble_packet.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>

namespace pocket {
class PocketGatt {
    struct Bus;
    struct Message;
    using Clock = std::chrono::steady_clock;

    void* library_ = nullptr;
    Bus* bus_ = nullptr;
    int rx_ = -1;
    int tx_ = -1;
    uint16_t payload_ = 20;
    Bytes pending_;
    Bus* (*unrefBus_)(Bus*) = nullptr;
    Message* (*unrefMessage_)(Message*) = nullptr;
    int (*call_)(Bus*, const char*, const char*, const char*, const char*, void*, Message**, const char*, ...) = nullptr;
    int (*read_)(Message*, const char*, ...) = nullptr;

    template<class Function> Function symbol(const char* name)
    {
        auto function = reinterpret_cast<Function>(dlsym(library_, name));
        if (!function) throw std::runtime_error("BlueZ D-Bus API unavailable");
        return function;
    }

    int acquire(const char* path, const char* method, uint16_t& mtu)
    {
        Message* reply = nullptr;
        const auto result = call_(bus_, "org.bluez", path, "org.bluez.GattCharacteristic1",
                                  method, nullptr, &reply, "a{sv}", 0);
        int received = -1;
        const bool valid = result >= 0 && read_(reply, "hq", &received, &mtu) > 0;
        const int fd = valid ? fcntl(received, F_DUPFD_CLOEXEC, 3) : -1;
        if (reply) unrefMessage_(reply);
        if (fd < 0) throw std::runtime_error(method);
        return fd;
    }

    void close()
    {
        if (tx_ >= 0) ::close(tx_);
        if (rx_ >= 0) ::close(rx_);
        if (bus_) unrefBus_(bus_);
        if (library_) dlclose(library_);
    }

    Bytes request(uint8_t command, const Bytes& data, uint8_t expected, const Bytes& prefix = {})
    {
        const auto bytes = pocketPacket(command, data);
        for (size_t offset = 0; offset < bytes.size(); offset += payload_) {
            const auto count = std::min<size_t>(payload_, bytes.size() - offset);
            pollfd writable{tx_, POLLOUT, 0};
            if (poll(&writable, 1, 100) <= 0 ||
                send(tx_, bytes.data() + offset, count, MSG_NOSIGNAL | MSG_DONTWAIT) != ssize_t(count))
                throw std::runtime_error("Pocket GATT write failed");
        }
        const auto deadline = Clock::now() + std::chrono::milliseconds(600);
        while (Clock::now() < deadline) {
            while (auto packet = takePocketPacket(pending_)) {
                if ((*packet)[2] == expected && packet->size() >= 7 + prefix.size() &&
                    std::equal(prefix.begin(), prefix.end(), packet->begin() + 6))
                    return Bytes(packet->begin() + 6 + prefix.size(), packet->end() - 1);
            }
            const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            pollfd poller{rx_, POLLIN, 0};
            if (poll(&poller, 1, int(std::max<decltype(wait)>(wait, 1))) <= 0) break;
            std::array<uint8_t, 512> buffer{};
            const auto count = recv(rx_, buffer.data(), buffer.size(), MSG_DONTWAIT);
            if (count <= 0) break;
            pending_.insert(pending_.end(), buffer.begin(), buffer.begin() + count);
        }
        throw std::runtime_error("Pocket GATT reply timeout");
    }

public:
    PocketGatt(const char* writePath, const char* notifyPath)
    {
        try {
            library_ = dlopen("libsystemd.so.0", RTLD_NOW | RTLD_LOCAL);
            if (!library_) throw std::runtime_error("libsystemd unavailable");
            unrefBus_ = symbol<decltype(unrefBus_)>("sd_bus_unref");
            unrefMessage_ = symbol<decltype(unrefMessage_)>("sd_bus_message_unref");
            call_ = symbol<decltype(call_)>("sd_bus_call_method");
            read_ = symbol<decltype(read_)>("sd_bus_message_read");
            auto open = symbol<int (*)(Bus**)>("sd_bus_open_system");
            if (open(&bus_) < 0) throw std::runtime_error("Cannot open the system D-Bus");
            auto timeout = symbol<int (*)(Bus*, uint64_t)>("sd_bus_set_method_call_timeout");
            timeout(bus_, 2000000);
            uint16_t mtu = 0;
            rx_ = acquire(notifyPath, "AcquireNotify", mtu);
            tx_ = acquire(writePath, "AcquireWrite", mtu);
            if (mtu > 3) payload_ = mtu - 3;
        } catch (...) {
            close();
            throw;
        }
    }
    PocketGatt(const PocketGatt&) = delete;
    PocketGatt& operator=(const PocketGatt&) = delete;
    ~PocketGatt() { close(); }

    Bytes identity() { return request(0x11, {}, 0x11); }
    unsigned writePayloadSize() const { return payload_; }

    Bytes read(uint8_t region, uint32_t address, uint32_t length)
    {
        const auto header = pocketRegion(region, address, length);
        auto bytes = request(0x23, header, 0x23, header);
        if (bytes.size() != length) throw std::runtime_error("Pocket GATT read size mismatch");
        return bytes;
    }

    void writeSettings(uint32_t address, const uint8_t* settings, size_t count)
    {
        auto bytes = pocketRegion(5, address, count);
        bytes.insert(bytes.end(), settings, settings + count);
        if (request(0x22, bytes, 0) != Bytes{0}) throw std::runtime_error("Pocket rejected RGB");
    }

    void rgb(uint32_t address, const std::array<uint8_t,3>& color)
    {
        writeSettings(address, color.data(), color.size());
    }
};
}
