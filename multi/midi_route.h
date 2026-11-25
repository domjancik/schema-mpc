#pragma once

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

    template<class Send>
    void receive(Message input, Send send)
    {
        if (input.kind == Kind::Stop) {
            panic(send);
            return;
        }
        if (input.channel != InputChannel || input.number > 127 || input.value > 127)
            return;
        if (input.kind == Kind::Control) {
            if (input.number == 120 || input.number == 123)
                panic(send);
            return;
        }
        if (input.number + Transpose > 127)
            return;

        const auto pitch = static_cast<uint8_t>(input.number + Transpose);
        auto& held = held_[pitch];
        if (input.kind == Kind::NoteOn && input.value != 0) {
            if (held == 255)
                return;
            send(Message{Kind::Control, OutputChannel, Cutoff, input.value});
            if (send(Message{Kind::NoteOn, OutputChannel, pitch, input.value})) {
                ++held;
                ++active_;
            }
        } else if (held != 0 && send(Message{Kind::NoteOff, OutputChannel, pitch, input.value})) {
            --held;
            --active_;
        }
    }

    template<class Send>
    void panic(Send send)
    {
        for (unsigned pitch = 0; pitch < held_.size(); ++pitch) {
            auto& held = held_[pitch];
            while (held != 0 && send(Message{Kind::NoteOff, OutputChannel, static_cast<uint8_t>(pitch), 0})) {
                --held;
                --active_;
            }
        }
        if (send(Message{Kind::Control, OutputChannel, 123, 0})) {
            held_.fill(0);
            active_ = 0;
        }
    }

    unsigned active() const { return active_; }

private:
    static constexpr uint8_t InputChannel = 0, OutputChannel = 1, Transpose = 12, Cutoff = 74;
    std::array<uint8_t, 128> held_{};
    unsigned active_ = 0;
};
