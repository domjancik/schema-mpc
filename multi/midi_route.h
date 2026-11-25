#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

class MidiRoute
{
public:
    enum class Kind { NoteOn, NoteOff, Control, Stop };

    struct Message {
        Kind kind;
        uint8_t channel, number, value;

        bool operator==(const Message& other) const
        {
            return kind == other.kind && channel == other.channel &&
                number == other.number && value == other.value;
        }
    };

    struct Settings {
        uint8_t inputChannel = 0, outputChannel = 1;
        int8_t transpose = 12;
        int16_t outputCC = 74, inputCC = -1;
        uint8_t low = 0, high = 127;

        bool operator==(const Settings& other) const
        {
            return inputChannel == other.inputChannel && outputChannel == other.outputChannel &&
                   transpose == other.transpose && outputCC == other.outputCC && inputCC == other.inputCC &&
                   low == other.low && high == other.high;
        }
    };

    template<class Send>
    void configure(Settings settings, Send send)
    {
        if (settings == settings_) return;
        if (active_) {
            panic(send);
            if (active_) return;
        }
        settings_ = settings;
        lastCC_ = -1;
    }

    template<class Send>
    void receive(Message input, Send send)
    {
        if (input.kind == Kind::Stop) {
            panic(send);
            return;
        }
        if (input.channel != settings_.inputChannel || input.number > 127 || input.value > 127)
            return;
        if (input.kind == Kind::Control) {
            if (input.number == 120 || input.number == 123) {
                panic(send);
            } else if (input.number == settings_.inputCC) {
                sendControl(input.value, send);
            }
            return;
        }
        const int transposed = input.number + settings_.transpose;
        if (transposed < 0 || transposed > 127) return;
        const auto pitch = static_cast<uint8_t>(transposed);
        auto& held = held_[pitch];
        if (input.kind == Kind::NoteOn && input.value != 0) {
            if (held == 255)
                return;
            sendControl(input.value, send);
            if (send(Message{Kind::NoteOn, settings_.outputChannel, pitch, input.value})) {
                ++held;
                ++active_;
            }
        } else if (held != 0 && send(Message{Kind::NoteOff, settings_.outputChannel, pitch, input.value})) {
            --held;
            --active_;
        }
    }

    template<class Send>
    void panic(Send send)
    {
        lastCC_ = -1;
        for (unsigned pitch = 0; pitch < held_.size(); ++pitch) {
            auto& held = held_[pitch];
            while (held != 0 && send(Message{Kind::NoteOff, settings_.outputChannel, static_cast<uint8_t>(pitch), 0})) {
                --held;
                --active_;
            }
        }
        if (send(Message{Kind::Control, settings_.outputChannel, 123, 0})) {
            held_.fill(0);
            active_ = 0;
        }
    }

    unsigned active() const { return active_; }

private:
    template<class Send>
    void sendControl(unsigned input, Send send)
    {
        if (settings_.outputCC < 0) return;
        const int value = (settings_.low * (127 - input) + settings_.high * input + 63) / 127;
        if (value != lastCC_ && send(Message{Kind::Control, settings_.outputChannel,
                static_cast<uint8_t>(settings_.outputCC), static_cast<uint8_t>(value)}))
            lastCC_ = value;
    }

    Settings settings_{};
    int lastCC_ = -1;
    std::array<uint8_t, 128> held_{};
    unsigned active_ = 0;
};
