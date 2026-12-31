#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "DialogLayout.h"
#include "EventPartEdit.h"

// Port-only (Redux HD): where the box of a condition or an action has its kind's settings, apart from its window: Windows'
// box and the other systems' have them in the same places, in dialog units.

/// <summary>A setting's place, from the settings' top left corner.</summary>
struct EventSettingPlace
{
    int left = 0;
    int top = 0;
    /// <summary>Its caption's width, and its field's.</summary>
    int captionWidth = 0;
    int width = 0;
    /// <summary>Where its button is; none for no button.</summary>
    std::optional<int> button;
};

namespace EventSettings
{
    /// <summary>The columns, as the unit orders' are.</summary>
    inline constexpr int COLUMNS = 4;
    inline constexpr int COLUMN_WIDTH = 88;
    inline constexpr int COLUMN_STEP = COLUMN_WIDTH + DialogLayout::APART_GAP;
    /// <summary>The columns of a list, a text or a long name: its button is in the last.</summary>
    inline constexpr int WIDE_COLUMNS = COLUMNS - 1;
    inline constexpr int NAME_COLUMNS = 2;
    inline constexpr int LIST_HEIGHT = 60;
    /// <summary>A cell's column or row: half a column of the box.</summary>
    inline constexpr int CELL_WIDTH = (COLUMN_WIDTH - DialogLayout::APART_GAP) / 2;

    /// <summary>The most characters of a number, a cell's column and a time ("99:59").</summary>
    inline constexpr int NUMBER_CHARS = 7;
    inline constexpr int CELL_CHARS = 3;
    inline constexpr int CLOCK_CHARS = 5;

    /// <summary>The width of <paramref name="columns"/> of them.</summary>
    constexpr int widthOf(int columns)
    {
        return columns * COLUMN_STEP - DialogLayout::APART_GAP;
    }

    /// <summary>Whether a setting is a list of lines.</summary>
    inline bool isList(const EventSetting& setting)
    {
        return setting.kind == EventSettingKind::Names || setting.kind == EventSettingKind::Parts;
    }

    /// <summary>
    /// A number as its field shows it: one out of its range too, but nothing for what stands for none, which is less than
    /// <paramref name="least"/> where that is less than 0.
    /// </summary>
    CString numberText(const std::optional<int32_t>& number, int32_t least = 0);

    /// <summary>What a setting has besides its value: what its controls are made for.</summary>
    std::vector<EventSetting> shapesOf(std::vector<EventSetting> settings);

    /// <summary>The settings' places, and how high they are together.</summary>
    struct Layout
    {
        std::vector<EventSettingPlace> places;
        int height = 0;
    };

    /// <summary>
    /// The layout of <paramref name="settings"/>. <paramref name="hasRoom"/> says whether a drop-down list of the choices
    /// has room for the longest in a field so many units wide.
    /// </summary>
    Layout layoutOf(const std::vector<EventSetting>& settings,
                    const std::function<bool(const std::vector<std::string>& choices, int width)>& hasRoom);
}
