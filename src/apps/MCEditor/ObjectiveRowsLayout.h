#pragma once

#include "DialogLayout.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Port-only (Redux HD): where the rows of Windows' Objectives box are and how high it is, apart from its windows: a row is
// as high as its targets need, a line each. The other systems' window has the same from its document (objectives.rml).

namespace ObjectiveRowsLayout
{
    // A row, in dialog units.

    /// <summary>The first target's line, under its caption and beside the kind's list.</summary>
    inline constexpr int FIRST_LINE = 12;
    /// <summary>A row's least height, its template's: its three check boxes are one above another.</summary>
    inline constexpr int LEAST_HEIGHT = 38;

    /// <summary>The top of the line of target <paramref name="target"/>, from 0.</summary>
    constexpr int lineTop(size_t target)
    {
        return FIRST_LINE + static_cast<int>(target) * (DialogLayout::FIELD_HEIGHT + DialogLayout::CLOSE_GAP);
    }

    /// <summary>The top of the line with the other settings, under <paramref name="lines"/> targets.</summary>
    constexpr int settingsTop(size_t lines)
    {
        return lineTop(lines);
    }

    /// <summary>The height of a row with <paramref name="lines"/> targets, with or without that line.</summary>
    constexpr int rowHeight(size_t lines, bool hasSettings)
    {
        const int bottom =
            hasSettings ? settingsTop(lines) + DialogLayout::TEXT_HEIGHT : settingsTop(lines) - DialogLayout::CLOSE_GAP;
        return (std::max)(LEAST_HEIGHT, bottom);
    }

    // The box, in pixels.

    /// <summary>The rows, one under another.</summary>
    struct Rows
    {
        /// <summary>Each row's top, from the first's.</summary>
        std::vector<int32_t> tops;
        /// <summary>How high they are together, and how much of that the box shows.</summary>
        int32_t height = 0;
        int32_t shown = 0;

        bool scrolls() const { return shown < height; }
        /// <summary><paramref name="scroll"/>, or the nearest they can be scrolled by.</summary>
        int32_t scrolledBy(int32_t scroll) const { return (std::clamp)(scroll, 0, height - shown); }
    };

    /// <summary>
    /// Places rows of <paramref name="heights"/>, <paramref name="gap"/> apart, in a box with room for
    /// <paramref name="most"/> of them.
    /// </summary>
    inline Rows placeRows(std::span<const int32_t> heights, int32_t gap, int32_t most)
    {
        Rows rows;

        for (const int32_t height : heights)
        {
            rows.tops.push_back(rows.height + (rows.tops.empty() ? 0 : gap));
            rows.height = rows.tops.back() + height;
        }

        rows.shown = (std::clamp)(most, 0, rows.height);
        return rows;
    }

    /// <summary>
    /// How far the rows are scrolled once what is from <paramref name="top"/> to <paramref name="bottom"/> of them is in
    /// view, <paramref name="scroll"/> before: no further than it takes.
    /// </summary>
    inline int32_t scrollToShow(const Rows& rows, int32_t scroll, int32_t top, int32_t bottom)
    {
        return rows.scrolledBy((std::min)(top, (std::max)(scroll, bottom - rows.shown)));
    }

    /// <summary>
    /// The top of the box once it's <paramref name="height"/> high: where it stands, <paramref name="top"/>, or as far up as
    /// it takes to end on the screen, which is from <paramref name="screenTop"/> to <paramref name="screenBottom"/>.
    /// </summary>
    constexpr int32_t boxTop(int32_t top, int32_t height, int32_t screenTop, int32_t screenBottom)
    {
        const int32_t past = (std::max)(top + height - screenBottom, 0);
        // One the maker put above the screen's top stays there.
        return top - (std::min)(past, (std::max)(top - screenTop, 0));
    }
}
