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

    const auto edit = Selection{SelectionKind::Relative, 8, -4096}.encodeEdit();
    assert(Selection::decode(edit.data(), edit.size())->value == -4096);
    assert(!Selection::decode(edit.data(), 6));
    auto badEdit = Selection{SelectionKind::Absolute, 8, 128}.encodeEdit();
    assert(!Selection::decode(badEdit.data(), badEdit.size()));
    badEdit = Selection{SelectionKind::Hold, 12}.encodeEdit();
    assert(!Selection::decode(badEdit.data(), badEdit.size()));
    const auto physicalPad = Selection{SelectionKind::Pad, 15, 1}.encodeEdit();
    assert(Selection::decode(physicalPad.data(), physicalPad.size())->value == 1);
    badEdit = Selection{SelectionKind::Pad, 16, 1}.encodeEdit();
    assert(!Selection::decode(badEdit.data(), badEdit.size()));
    const auto ready = Selection{SelectionKind::Present, 0, 1}.encodeEdit();
    assert(Selection::decode(ready.data(), ready.size())->value == 1);
    const auto recorder = Selection{SelectionKind::RecorderReply, 2, 1}.encodeEdit();
    assert(Selection::decode(recorder.data(), recorder.size())->value == 1);
    badEdit = Selection{SelectionKind::RecorderCommand, 3}.encodeEdit();
    assert(!Selection::decode(badEdit.data(), badEdit.size()));

    const auto clamped = [](int slot) { return slot > 2 ? 12 : 8 + slot * 2; };
    assert(unclampedSelection(-1, clamped) == -1);
    assert(unclampedSelection(0, clamped) == 8);
    assert(unclampedSelection(2, clamped) == 12);
    assert(unclampedSelection(3, clamped) == -1);
}
