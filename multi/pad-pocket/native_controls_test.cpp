#include <cassert>
#include "native_controls.h"

using namespace pocket;

int main()
{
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
