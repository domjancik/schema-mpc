#pragma once
#include <array>
#include <optional>
#include <string_view>

namespace pocket {
using Notes = std::array<int, 16>;
inline constexpr Notes defaultNotes{48,49,50,51,44,45,46,47,40,41,42,43,36,37,38,39};
enum class Action { Select, Alternate, Mode, Shift, Record, Stop, Mark, Page, Reset, Bind, Hold, Release, Absolute, Relative };
enum class Mode { Stack, Fixtures, Recorder, Parameters };
struct Event {
    Action action;
    Mode mode;
    unsigned page;
    int pad;
    int slot;
    bool shifted;
    int value = 0;
};

class Mapping {
public:
    Mapping(bool compact = false, int channel = 10, Notes notes = defaultNotes,
            Mode initial = Mode::Stack, unsigned pages = 4, bool miniLab = false)
        : compact_(compact), channel_(channel), notes_(notes), mode_(initial), pages_(pages), miniLab_(miniLab) {}

    std::optional<Event> note(int channel, int number, bool pressed) {
        if (channel < 1 || channel > 16 || (channel_ && channel != channel_)) return {};
        int pad = 0;
        while (pad < 16 && notes_[pad] != number) ++pad;
        if (pad == 16) return {};
        if (pressed == held_[channel - 1][pad]) return {};
        held_[channel - 1][pad] = pressed;
        if (pad == 12) return event(Action::Shift, pad);
        if (!pressed) {
            if (pad != heldPad_ || channel != heldChannel_) return {};
            heldPad_ = -1;
            return event(Action::Release, pad, parameterSlot(pad));
        }
        if (pad == 13) return event(shifted() ? Action::Mark : Action::Record, pad);
        if (pad == 14) return event(Action::Stop, pad);
        if (pad == 15) {
            if (mode_ == Mode::Parameters) return {};
            page_ = shifted() ? (page_ + pages_ - 1) % pages_ : (page_ + 1) % pages_;
            return event(Action::Page, pad);
        }
        const int width = compact_ ? 3 : 4;
        if (pad % 4 == width) {
            heldPad_ = -1;
            mode_ = pad == 11 && shifted() != miniLab_ ? Mode::Parameters : static_cast<Mode>(pad / 4);
            page_ = 0;
            selected_ = -1;
            return event(Action::Mode, pad);
        }
        const int slot = static_cast<int>(page_) * 3 * width + parameterSlot(pad);
        if (mode_ == Mode::Parameters) {
            if (shifted()) return event(Action::Bind, pad, slot);
            heldPad_ = pad;
            heldChannel_ = channel;
            return event(Action::Hold, pad, slot);
        }
        selected_ = slot;
        return event(shifted() ? Action::Alternate : Action::Select, pad, slot);
    }

    std::optional<Event> expression(int cc, int value) const {
        if (heldPad_ < 0 || (cc != 1 && cc != 11) || value < 0 || value > 127) return {};
        return event(Action::Absolute, heldPad_, parameterSlot(heldPad_), value);
    }

    std::optional<Event> pitch(int value) const {
        if (heldPad_ < 0 || value < -8192 || value > 8191 || (value > -256 && value < 256)) return {};
        return event(Action::Relative, heldPad_, parameterSlot(heldPad_), value);
    }

    Event reset() {
        held_ = {};
        heldPad_ = -1;
        return event(Action::Reset, -1);
    }

    Mode mode() const { return mode_; }
    unsigned page() const { return page_; }
    bool compact() const { return compact_; }
    int selected() const { return selected_; }
    bool shifted() const {
        for (const auto& channel : held_) if (channel[12]) return true;
        return false;
    }

private:
    int parameterSlot(int pad) const {
        const int width = compact_ ? 3 : 4;
        return (pad / 4) * width + pad % 4;
    }

    Event event(Action action, int pad, int slot = -1, int value = 0) const {
        return {action, mode_, page_, pad, slot, shifted(), value};
    }
    bool compact_;
    int channel_;
    Notes notes_;
    Mode mode_;
    unsigned pages_;
    bool miniLab_;
    std::array<std::array<bool, 16>, 16> held_{};
    unsigned page_ = 0;
    int selected_ = -1;
    int heldPad_ = -1;
    int heldChannel_ = 0;
};

inline std::string_view feedback(const Mapping& map, int pad) {
    if (pad == 12) return map.shifted() ? "FFD48A" : "786849";
    if (pad == 13) return map.shifted() ? "FFB85C" : "E36162";
    if (pad == 14) return "E8EEF3";
    if (pad == 15) return "B79EF3";
    const int width = map.compact() ? 3 : 4;
    if (pad % 4 == width) {
        if (pad == 11 && map.mode() == Mode::Parameters) return "B79EF3";
        return pad / 4 == static_cast<int>(map.mode()) ? "72DEC2" : "35463D";
    }
    const int slot = static_cast<int>(map.page()) * 3 * width + (pad / 4) * width + pad % 4;
    if (slot == map.selected()) return "72DEC2";
    return map.shifted() ? "6D513C" : "263F37";
}
}
