#pragma once
#include <cerrno>
#include <chrono>
#include <csignal>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace pocket {
class Autostart {
    using Clock = std::chrono::steady_clock;
    std::string script_;
    std::string binary_;
    pid_t child_ = -1;
    Clock::time_point next_ = Clock::now() + std::chrono::milliseconds(1200);

    void reap()
    {
        if (child_ <= 0) return;
        const auto result = waitpid(child_, nullptr, WNOHANG);
        if (result == child_ || (result < 0 && errno == ECHILD)) child_ = -1;
    }

public:
    Autostart(std::string script, std::string binary) : script_(std::move(script)), binary_(std::move(binary)) {}
    Autostart(const Autostart&) = delete;
    Autostart& operator=(const Autostart&) = delete;
    ~Autostart() {
        if (child_ <= 0) return;
        kill(-child_, SIGTERM);
        for (int tick = 0; tick < 10 && child_ > 0; ++tick) {
            reap();
            if (child_ > 0) std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        if (child_ > 0) {
            kill(-child_, SIGKILL);
            while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR) {}
        }
    }

    void tick(bool ownsEditor, bool connected, Clock::time_point now)
    {
        if (now < next_) return;
        next_ = now + std::chrono::seconds(3);
        reap();
        if (!ownsEditor || connected || child_ > 0 || access(binary_.c_str(), X_OK) != 0 ||
            access(script_.c_str(), R_OK) != 0) return;
        posix_spawnattr_t attributes;
        if (posix_spawnattr_init(&attributes) != 0) return;
        if (posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP) == 0 &&
            posix_spawnattr_setpgroup(&attributes, 0) == 0) {
            char shell[] = "/bin/sh";
            char autodiscover[] = "--plugin";
            char* argv[] = {shell, script_.data(), binary_.data(), autodiscover, nullptr};
            pid_t child = -1;
            if (posix_spawn(&child, shell, nullptr, &attributes, argv, environ) == 0) child_ = child;
        }
        posix_spawnattr_destroy(&attributes);
    }
};
}
