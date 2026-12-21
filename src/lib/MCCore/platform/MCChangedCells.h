#pragma once
#include "vfx/MCVfx.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): where a window's pixels may have changed, kept a cell at a time. The
/// writer marks what it writes; a reader that keeps what it made of the pixels asks which cells were marked since it
/// last looked (<see cref="Look"/>), so any number of readers can follow one window. MCSavedUnder marks the world
/// surface's; the presenter's composite follows it (MCFrameComposer).
/// </summary>
class MCChangedCells
{
public:
    /// <summary>A cell's width and height, as shifts (32 x 32 pixels).</summary>
    static constexpr int32_t ShiftX = 5;
    static constexpr int32_t ShiftY = 5;

    /// <summary>What a reader last saw: of which window's cells (<see cref="Id"/>), and up to which mark.</summary>
    struct MCSeen
    {
        uint64_t Id = 0;
        uint32_t Mark = 0;
    };

    /// <summary>Sizes it for a window of <paramref name="width"/> x <paramref name="height"/>: to every reader, all of it changed.</summary>
    void Size(int32_t width, int32_t height);

    /// <summary>Marks the cells <paramref name="box"/> reaches (cut to the window).</summary>
    void Mark(const MCRect& box);

    /// <summary>Marks the cells from column <paramref name="first"/> to <paramref name="last"/> of a row of cells.</summary>
    void MarkCells(int32_t cellRow, int32_t first, int32_t last)
    {
        const auto at = _Marks.begin() + static_cast<ptrdiff_t>(cellRow) * _Across;
        std::fill(at + first, at + last + 1, _Now);
    }

    /// <summary>The pixels of the cells from column <paramref name="first"/> to <paramref name="last"/> of a row of cells.</summary>
    static MCRect BoxOf(int32_t cellRow, int32_t first, int32_t last)
    {
        return MCRect{first << ShiftX, cellRow << ShiftY, ((last + 1) << ShiftX) - 1, ((cellRow + 1) << ShiftY) - 1};
    }

    /// <summary>Marks the whole window.</summary>
    void MarkAll() { _All = _Now; }

    /// <summary>Whether the window is <paramref name="width"/> x <paramref name="height"/> as sized here.</summary>
    bool Is(int32_t width, int32_t height) const { return _Width == width && _Height == height; }

    /// <summary>Whether all of the window may have changed since <paramref name="seen"/>.</summary>
    bool AllSince(const MCSeen& seen) const { return seen.Id != _Id || _All > seen.Mark; }

    /// <summary>
    /// Calls <paramref name="each"/>(cell row, first column, last column) for each run of cells marked since
    /// <paramref name="seen"/> (when not <see cref="AllSince"/>).
    /// </summary>
    template <typename Each> void EachRunSince(const MCSeen& seen, Each&& each) const
    {
        for (int32_t cellRow = 0; cellRow < _Down; cellRow++)
        {
            const std::span<const uint32_t> marks = std::span(_Marks).subspan(
                static_cast<size_t>(cellRow) * static_cast<size_t>(_Across), static_cast<size_t>(_Across));

            for (int32_t col = 0; col < _Across;)
            {
                if (marks[static_cast<size_t>(col)] <= seen.Mark)
                {
                    col++;
                    continue;
                }

                const int32_t first = col;

                while (col < _Across && marks[static_cast<size_t>(col)] > seen.Mark)
                {
                    col++;
                }

                each(cellRow, first, col - 1);
            }
        }
    }

    /// <summary>What a reader has seen once it has read the window as it is now; marks made after are new to it.</summary>
    MCSeen Look() { return MCSeen{.Id = _Id, .Mark = _Now++}; }

private:
    /// <summary>The next window's number (a size's: a window sized again is another to its readers).</summary>
    static uint64_t NextId();

    int32_t _Width = 0;
    int32_t _Height = 0;
    int32_t _Across = 0;
    int32_t _Down = 0;
    uint64_t _Id = 0;
    /// <summary>The mark made now, one more after each look (a frame's: it lasts years).</summary>
    uint32_t _Now = 1;
    /// <summary>The last mark of the whole window, and each cell's last (0: none).</summary>
    uint32_t _All = 0;
    std::vector<uint32_t> _Marks;
};
