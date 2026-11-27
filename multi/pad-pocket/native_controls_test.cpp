#include <cassert>
#include "native_controls.h"

using namespace pocket;

int main()
{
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
