#include "editor_selection.h"
#include <cassert>

using namespace pocket;

int main() {
    const auto bytes = Selection{SelectionKind::Block, 19}.encode();
    assert((bytes == std::array<unsigned char, 6>{'P', 'K', 'T', '1', 1, 19}));
    assert(Selection::decode(bytes.data(), bytes.size())->slot == 19);
    assert(!Selection::decode(bytes.data(), bytes.size() - 1));
    auto invalid = bytes;
    invalid[0] = 0;
    assert(!Selection::decode(invalid.data(), invalid.size()));
    invalid = bytes;
    invalid[4] = 9;
    assert(!Selection::decode(invalid.data(), invalid.size()));
    invalid = bytes;
    invalid[5] = 64;
    assert(!Selection::decode(invalid.data(), invalid.size()));
    const auto fixture = Selection{SelectionKind::Fixture, 7}.encode();
    assert(Selection::decode(fixture.data(), fixture.size())->kind == SelectionKind::Fixture);

    const auto clamped = [](int slot) { return slot > 2 ? 12 : 8 + slot * 2; };
    assert(unclampedSelection(-1, clamped) == -1);
    assert(unclampedSelection(0, clamped) == 8);
    assert(unclampedSelection(2, clamped) == 12);
    assert(unclampedSelection(3, clamped) == -1);
}
