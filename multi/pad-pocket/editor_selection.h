#pragma once
#include <array>
#include <cstddef>
#include <optional>

namespace pocket {
enum class Editor { Session, Audio, Recorder };
enum class SelectionKind : unsigned char {
    Block = 1, Fixture, Parameters, Leave, Bind, Hold, Release, Absolute, Relative, Pad, Present, Gone,
    RecorderCommand, RecorderReply
};
struct Selection {
    SelectionKind kind;
    unsigned char slot;
    int value = 0;

    std::array<unsigned char, 6> encode() const {
        return {'P', 'K', 'T', '1', static_cast<unsigned char>(kind), slot};
    }

    std::array<unsigned char, 8> encodeEdit() const {
        auto word = static_cast<unsigned>(value) & 65535;
        return {'P', 'K', 'T', '2', static_cast<unsigned char>(kind), slot,
                static_cast<unsigned char>(word), static_cast<unsigned char>(word >> 8)};
    }

    static std::optional<Selection> decode(const unsigned char* bytes, std::size_t size) {
        if ((size != 6 && size != 8) || bytes[0] != 'P' || bytes[1] != 'K' ||
            bytes[2] != 'T') return {};
        const auto kind = static_cast<SelectionKind>(bytes[4]);
        if (size == 6) {
            if (bytes[3] != '1' || bytes[5] >= 64 ||
                (kind != SelectionKind::Block && kind != SelectionKind::Fixture)) return {};
            return Selection{kind, bytes[5]};
        }
        if (bytes[3] != '2' || kind < SelectionKind::Parameters || kind > SelectionKind::RecorderReply) return {};
        const int word = bytes[6] | (bytes[7] << 8);
        const int value = word >= 32768 ? word - 65536 : word;
        if (kind == SelectionKind::Pad)
            return bytes[5] < 16 && (value == 0 || value == 1)
                ? std::optional{Selection{kind, bytes[5], value}} : std::nullopt;
        if (kind == SelectionKind::RecorderCommand || kind == SelectionKind::RecorderReply)
            return bytes[5] < 3 && (value == 0 || (kind == SelectionKind::RecorderReply && value == 1))
                ? std::optional{Selection{kind, bytes[5], value}} : std::nullopt;
        if (kind == SelectionKind::Present || kind == SelectionKind::Gone)
            return bytes[5] == 0 && (value == 0 || (kind == SelectionKind::Present && value == 1))
                ? std::optional{Selection{kind, 0, value}} : std::nullopt;
        if (bytes[5] >= 12) return {};
        if (kind == SelectionKind::Absolute ? value < 0 || value > 127 :
            kind == SelectionKind::Relative ? value < -8192 || value > 8191 : value != 0) return {};
        return Selection{kind, bytes[5], value};
    }
};

// The Session editor's existing ordered navigation clamps at the last card.
template<class Lookup>
int unclampedSelection(int slot, Lookup cardAt) {
    if (slot < 0) return -1;
    const int card = cardAt(slot);
    return slot > 0 && card == cardAt(slot - 1) ? -1 : card;
}
}
