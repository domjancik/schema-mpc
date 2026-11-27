#include "ble_pocket_linux.h"
#include "editor_socket_linux.h"
#include "light_bank.h"
#include "map.h"
#include <csignal>
#include <iostream>
#include <memory>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using pocket::Rgb;
constexpr Rgb Palette[] = {
    {5, 7, 6}, {24, 108, 68}, {94, 51, 138}, {24, 67, 121}, {130, 71, 21},
    {116, 37, 108}, {138, 24, 45}, {83, 74, 46}, {44, 152, 120}, {12, 18, 15}
};

volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

class Lights {
    pocket::PocketGatt link_;
    pocket::Bytes globals_;
    pocket::Bytes baseline_;
    uint32_t bankAddress_ = 0;
    pocket::PadRgb original_{}, current_{};
    Clock::time_point nextKeepalive_{};
    bool batching_ = true;
    bool batchVerified_ = false;

    void writeColors(const pocket::PadRgb& target)
    {
        const auto capacity = link_.writePayloadSize() - 15; // framing plus settings address and length
        const auto plan = pocket::lightSpans(current_, target, capacity);
        if (!plan.count) return;
        const auto bank = pocket::rgbBank(baseline_, target);
        for (unsigned index = 0; index < plan.count; ++index) {
            const auto span = plan.spans[index];
            const auto address = bankAddress_ + span.offset();
            const auto* data = bank.data() + span.offset();
            if (batching_ && span.first != span.last) {
                try {
                    link_.writeSettings(address, data, span.size());
                    if (!batchVerified_) {
                        if (link_.read(5, address, span.size()) != pocket::Bytes(data, data + span.size()))
                            throw std::runtime_error("Pocket write span did not match");
                        batchVerified_ = true;
                    }
                    for (int physical = span.first; physical <= span.last; ++physical) {
                        const auto pad = pocket::flipPadRow(physical);
                        current_[pad] = target[pad];
                    }
                    continue;
                } catch (const std::exception& error) {
                    batching_ = false;
                    std::cerr << "Pocket RGB using individual writes: " << error.what() << '\n';
                }
            }
            for (int physical = span.first; physical <= span.last; ++physical) {
                const auto pad = pocket::flipPadRow(physical);
                if (target[pad] == current_[pad]) continue;
                link_.rgb(bankAddress_ + pocket::lightOffset(pad), target[pad]);
                current_[pad] = target[pad];
            }
        }
    }

public:
    Lights(const char* writePath, const char* notifyPath) : link_(writePath, notifyPath)
    {
        const auto model = link_.identity();
        if (std::string(model.begin(), model.end()).rfind("SMC-PAD Pocket", 0) != 0)
            throw std::runtime_error("Unsupported Pocket hardware");
        globals_ = link_.read(4, 0, 12);
        if (globals_[10] >= 4) throw std::runtime_error("Invalid Pocket preset");
        pocket::Bytes config;
        constexpr unsigned size = 0x2e24;
        for (unsigned offset = 0; offset < size; offset += 512) {
            const auto chunk = link_.read(5, offset, std::min(512u, size - offset));
            config.insert(config.end(), chunk.begin(), chunk.end());
        }
        const unsigned base = globals_[10] * 2931;
        int bank = -1;
        for (int candidate = 0; candidate < 7; ++candidate) {
            bool matching = true;
            for (int index = 0; index < 16; ++index) {
                const int physical = pocket::flipPadRow(index);
                const unsigned off = base + candidate * pocket::LightBankSize + physical * pocket::LightRecordSize;
                matching &= config[off] == 0 && (config[off + 1] & 15) == 9 &&
                    config[off + 2] == pocket::defaultNotes[index] && config[off + 8] == 255;
            }
            if (matching) {
                if (bank >= 0) throw std::runtime_error("Pocket lighting bank is ambiguous");
                bank = candidate;
            }
        }
        if (bank < 0) throw std::runtime_error("No Pocket bank matches the Session note layout");
        bankAddress_ = base + bank * pocket::LightBankSize;
        const auto start = config.begin() + bankAddress_;
        baseline_.assign(start, start + pocket::LightBankSize);
        for (int index = 0; index < 16; ++index) {
            std::copy_n(baseline_.begin() + pocket::lightOffset(index), 3, original_[index].begin());
        }
        current_ = original_;
        std::cerr << "Pocket RGB ready, bank " << bank + 1 << '\n';
    }

    ~Lights() {
        try { writeColors(original_); }
        catch (const std::exception&) {}
    }

    void apply(const pocket::LightFrame& frame, Clock::time_point now)
    {
        if (now >= nextKeepalive_) {
            if (link_.read(4, 0, 12) != globals_) throw std::runtime_error("Pocket settings changed");
            nextKeepalive_ = now + 300ms;
        }
        pocket::PadRgb target{};
        for (size_t pad = 0; pad < target.size(); ++pad) target[pad] = Palette[frame[pad]];
        writeColors(target);
    }
};
}

int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    pocket::EditorReceiver receiver(pocket::LightSocket);
    pocket::LightFrame frame{};
    auto seen = Clock::time_point{};
    auto retry = seen;
    std::unique_ptr<Lights> lights;
    while (!stopping) {
        const auto now = Clock::now();
        receiver.pollLights(now, [&](auto incoming) { frame = incoming; seen = now; });
        if (seen == Clock::time_point{} || now - seen >= 1500ms) {
            lights.reset();
        } else if (now >= retry) {
            try {
                if (!lights) lights = std::make_unique<Lights>(argv[1], argv[2]);
                lights->apply(frame, now);
            } catch (const std::exception& error) {
                std::cerr << "Pocket RGB: " << error.what() << '\n';
                lights.reset();
                retry = now + 2s;
            }
        }
        std::this_thread::sleep_for(25ms);
    }
}
