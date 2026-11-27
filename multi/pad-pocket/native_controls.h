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

constexpr int pageCount(int items, int perPage)
{
    return items > 0 ? 1 + (items - 1) / perPage : 0;
}

constexpr int clampPage(int page, int pages)
{
    return pages <= 1 || page < 0 ? 0 : page >= pages ? pages - 1 : page;
}

constexpr bool canTurnPage(int page, int pages, bool previous)
{
    return page >= 0 && page < pages && (previous ? page > 0 : page + 1 < pages);
}

constexpr int navigationSlot(PanelMode mode, int page, int slot, int fixtureCount)
{
    if (slot < 0 || slot >= 9 || page < 0 || page > 7) return -1;
    if (mode == PanelMode::Fixtures) return slot < fixtureCount ? slot : -1;
    const auto block = page * 9 + slot;
    return mode == PanelMode::Stack && block < 64 ? block : -1;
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
