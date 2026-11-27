#pragma once

namespace pocket {
enum class PanelMode { Stack, Author, Fixtures, Looks, Parameters, Recorder, None };
enum class GridDirection { Left, Right, Up, Down, Center, None };
enum class PickerAction { Create, Modify, Combine, Other, Subcategories, Choose, Back, Page, None };

constexpr PanelMode modeForPad(int pad, bool shift)
{
    switch (pad) {
        case 3: return shift ? PanelMode::Author : PanelMode::Stack;
        case 7: return shift ? PanelMode::Looks : PanelMode::Fixtures;
        case 11: return shift ? PanelMode::Recorder : PanelMode::Parameters;
        default: return PanelMode::None;
    }
}

constexpr int directSlot(int pad)
{
    return pad >= 0 && pad < 12 && pad % 4 < 3 ? (pad / 4) * 3 + pad % 4 : -1;
}

constexpr PickerAction pickerPad(int pad)
{
    if (pad >= 0 && pad < 4) return static_cast<PickerAction>(pad);
    if (pad == 7) return PickerAction::Subcategories;
    if (pad == 14) return PickerAction::Back;
    if (pad == 15) return PickerAction::Page;
    return directSlot(pad) >= 0 ? PickerAction::Choose : PickerAction::None;
}

constexpr GridDirection directionForPad(int pad)
{
    switch (pad) {
        case 4: return GridDirection::Left;
        case 6: return GridDirection::Right;
        case 1: return GridDirection::Up;
        case 9: return GridDirection::Down;
        case 5: return GridDirection::Center;
        default: return GridDirection::None;
    }
}
}
