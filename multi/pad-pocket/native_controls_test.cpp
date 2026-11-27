#include <cassert>
#include "native_controls.h"

using namespace pocket;

int main()
{
    assert(pageCount(0, 9) == 0);
    assert(pageCount(9, 9) == 1);
    assert(pageCount(10, 9) == 2);
    assert(pageCount(6, 6) == 1);
    assert(pageCount(7, 6) == 2);
    assert(pageCount(64, 9) == 8);
    assert(!canTurnPage(0, 0, false));
    assert(!canTurnPage(0, 1, false));
    assert(!canTurnPage(0, 2, true));
    assert(canTurnPage(0, 2, false));
    assert(!canTurnPage(1, 2, false));
    assert(canTurnPage(1, 2, true));
    assert(clampPage(7, 1) == 0);
    assert(clampPage(7, 0) == 0);
    assert(pocket::navigationSlot(pocket::PanelMode::Stack, 3, 2, 0) == 29);
    assert(pocket::navigationSlot(pocket::PanelMode::Fixtures, 3, 2, 4) == 2);
    assert(pocket::navigationSlot(pocket::PanelMode::Fixtures, 0, 4, 4) == -1);
    assert(pocket::navigationSlot(pocket::PanelMode::Stack, 7, 2, 0) == -1);
    assert(modeForPad(3, false) == PanelMode::Stack);
    assert(modeForPad(3, true) == PanelMode::Author);
    assert(modeForPad(7, true) == PanelMode::Looks);
    assert(modeForPad(11, true) == PanelMode::Recorder);
    assert(pickerPad(3) == PickerAction::Other);
    assert(pickerPad(7) == PickerAction::Subcategories);
    assert(pickerPad(11) == PickerAction::None);
    assert(directionForPad(1) == GridDirection::Up);
    assert(directionForPad(6) == GridDirection::Right);
    assert(directSlot(10) == 8);
    assert(directSlot(11) == -1);
}
