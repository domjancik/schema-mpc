#pragma once
#include <array>
#include <cstddef>
#include <optional>

namespace pocket {
enum class Editor { Session, Audio };
enum class SelectionKind : unsigned char { Block = 1, Fixture = 2 };
struct Selection {
    SelectionKind kind;
    unsigned char slot;

    std::array<unsigned char, 6> encode() const {
        return {'P', 'K', 'T', '1', static_cast<unsigned char>(kind), slot};
    }

    static std::optional<Selection> decode(const unsigned char* bytes, std::size_t size) {
        if (size != 6 || bytes[0] != 'P' || bytes[1] != 'K' || bytes[2] != 'T' ||
            bytes[3] != '1' || bytes[5] >= 64) return {};
        const auto kind = static_cast<SelectionKind>(bytes[4]);
        if (kind != SelectionKind::Block && kind != SelectionKind::Fixture) return {};
        return Selection{kind, bytes[5]};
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
