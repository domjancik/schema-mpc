#pragma once

#include "udp_export_linux.h"

#include <chrono>
#include <fcntl.h>
#include <sys/file.h>
#include <thread>
#include <unistd.h>

namespace schema::pcm {

class SessionSender {
public:
    ~SessionSender() { stop(); }

    SessionSender() = default;
    SessionSender(const SessionSender&) = delete;
    SessionSender& operator=(const SessionSender&) = delete;

    // Existing Session control worker only. The exclusive lock prevents a duplicate
    // copy of the Tap insert from taking over the receiver's stream.
    bool start(const sockaddr_in& destination) noexcept {
        if (worker_.joinable())
            return true;
        owner_ = open("/tmp/schema-session-pcm-owner", O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (owner_ < 0 || flock(owner_, LOCK_EX | LOCK_NB) < 0)
            return closeOwner();
        const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0)
            return closeOwner();

        running_.store(true, std::memory_order_relaxed);
        try {
            worker_ = std::thread([this, fd, destination] { run(fd, destination); });
        } catch (...) {
            running_.store(false, std::memory_order_relaxed);
            close(fd);
            return closeOwner();
        }
        return true;
    }

    void stop() noexcept {
        setLive(false);
        running_.store(false, std::memory_order_relaxed);
        if (worker_.joinable())
            worker_.join();
        closeOwner();
    }

    void setLive(bool live) noexcept {
        const auto current = admission_.load(std::memory_order_relaxed);
        if (live != bool(current & 1u)) {
            admission_.store(current + 1u, std::memory_order_release);
            if (!live)
                activeEpoch_.store(0, std::memory_order_release);
        }
    }

    // Audio callback only. An even admission counter is inactive. Changes in
    // admission, sample rate or transport rebuild the producer's local block
    // without writing the consumer's indices.
    void capture(const float* left, const float* right, std::size_t frames, uint32_t rate, bool playing) noexcept {
        const auto admission = admission_.load(std::memory_order_acquire);
        if (!(admission & 1u) || !playing || !rate || (!left && !right)) {
            if (producerLive_) {
                producerLive_ = false;
                activeEpoch_.store(0, std::memory_order_release);
            }
            return;
        }
        if (!producerLive_ || admission != producerAdmission_ || rate != producerRate_) {
            if (++epoch_ == 0)
                ++epoch_;
            tap_.begin(epoch_, rate, admission);
            producerAdmission_ = admission;
            producerRate_ = rate;
            producerLive_ = true;
            activeEpoch_.store(epoch_, std::memory_order_release);
        }
        tap_.push(left, right, frames);
    }

private:
    // Instance and process entropy is prepared in the constructor, never the callback.
    static uint32_t initialEpoch() noexcept {
        static std::atomic<uint32_t> instance{0};
        const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        return static_cast<uint32_t>(ticks) ^ static_cast<uint32_t>(getpid()) ^ (++instance * 0x9e3779b9u);
    }

    bool closeOwner() noexcept {
        if (owner_ >= 0)
            close(owner_);
        owner_ = -1;
        return false;
    }

    void run(int fd, const sockaddr_in& destination) noexcept {
        const auto activeDelay = std::chrono::milliseconds(2);
        const auto idleDelay = std::chrono::milliseconds(10);
        DatagramCounts counts;
        while (running_.load(std::memory_order_relaxed)) {
            if (admission_.load(std::memory_order_acquire) & 1u) {
                sendPending(tap_, fd, destination, activeEpoch_, admission_, counts);
                std::this_thread::sleep_for(activeDelay);
            } else {
                std::this_thread::sleep_for(idleDelay);
            }
        }
        close(fd);
    }

    Tap tap_;
    std::atomic<uint32_t> admission_{0}, activeEpoch_{0};
    uint32_t producerAdmission_ = 0, producerRate_ = 0, epoch_ = initialEpoch();
    bool producerLive_ = false;
    std::atomic<bool> running_{false};
    int owner_ = -1;
    std::thread worker_;
};

}  // namespace schema::pcm
