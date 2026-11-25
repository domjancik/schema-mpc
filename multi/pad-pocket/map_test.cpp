#include "map.h"
#include <cassert>
using namespace pocket;
int main() {
    Mapping m;
    assert(!m.note(1, 48, true));
    auto e = m.note(10, 48, true);
    assert(e && e->action == Action::Select && e->slot == 0);
    assert(!m.note(10, 48, true));
    m.note(10, 48, false);
    assert(m.note(10, 48, true));
    assert(m.note(10, 39, true)->page == 1);
    assert(m.note(10, 51, true)->slot == 15);
    assert(m.note(10, 36, true)->action == Action::Shift);
    assert(m.note(10, 37, true)->action == Action::Mark);
    assert(m.note(10, 38, true)->action == Action::Stop);
    assert(m.note(10, 50, true)->action == Action::Alternate);
    m.note(10, 39, false);
    assert(m.note(10, 39, true)->page == 0);
    m.note(10, 39, false);
    assert(m.note(10, 39, true)->page == 3);
    m.reset();
    assert(m.note(10, 37, true)->action == Action::Record);
    Mapping compact(true);
    assert(compact.note(10, 47, true)->mode == Mode::Fixtures);
    assert(compact.note(10, 42, true)->slot == 8);
    assert(compact.note(10, 43, true)->mode == Mode::Recorder);
    assert(compact.note(10, 51, true)->mode == Mode::Stack);
    assert(compact.note(10, 40, true)->slot == 6);
    assert(feedback(compact, 8) == "72DEC2");
    Notes keys = defaultNotes;
    keys[0] = 61;
    Mapping custom(false, 0, keys);
    assert(custom.note(2, 61, true)->slot == 0);
    assert(!custom.note(3, 61, false));
    assert(!custom.note(2, 61, true));
    custom.note(2, 61, false);
    assert(custom.note(2, 61, true));
}
