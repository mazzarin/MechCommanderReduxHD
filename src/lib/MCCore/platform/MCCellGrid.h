#pragma once
#include "platform/MCChangedCells.h"
#include "platform/MCDrawReach.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): a window's pixels in cells (<see cref="MCChangedCells"/>' size) that lie
/// with what's drawn in it: the screen's stay where they are, the world surface's move with the map as the view pans
/// (<see cref="Move"/>) and zooms (<see cref="Resize"/>), so a cell holds the same ground and the same standing trees
/// however the view scrolls. The first column and row start at the window's edge or up to a cell before it; the last may
/// lie past the other.
/// </summary>
struct MCCellGrid
{
    static constexpr int32_t ShiftX = MCChangedCells::ShiftX;
    static constexpr int32_t ShiftY = MCChangedCells::ShiftY;

    /// <summary>The window's size.</summary>
    int32_t Width = 0;
    int32_t Height = 0;
    /// <summary>The cells across and down.</summary>
    int32_t Across = 0;
    int32_t Down = 0;
    /// <summary>Where in the window the point the cells move with lies (the window's corner as it was made).</summary>
    int32_t OriginX = 0;
    int32_t OriginY = 0;

    /// <summary>The cells of a window whose picture stays where it is.</summary>
    static MCCellGrid Still(int32_t width, int32_t height) { return MCCellGrid(width, height, 0); }

    /// <summary>The cells of a window whose picture moves (<see cref="Move"/>): one more each way, for those cut at both edges.</summary>
    static MCCellGrid Moving(int32_t width, int32_t height) { return MCCellGrid(width, height, 1); }

    MCCellGrid() = default;

    size_t Count() const { return static_cast<size_t>(Across) * static_cast<size_t>(Down); }

    size_t At(int32_t column, int32_t row) const
    {
        return static_cast<size_t>(row) * static_cast<size_t>(Across) + static_cast<size_t>(column);
    }

    /// <summary>The window's pixels.</summary>
    MCRect Window() const { return MCRect{0, 0, Width - 1, Height - 1}; }

    /// <summary>The window column and row the first cells start at (0 or less).</summary>
    int32_t FirstX() const { return OriginX + (Column(OriginX) << ShiftX); }
    int32_t FirstY() const { return OriginY + (Row(OriginY) << ShiftY); }

    /// <summary>The cells <paramref name="box"/> reaches (columns and rows, inclusive), cut to the window; empty for none.</summary>
    MCRect CellsOf(const MCRect& box) const
    {
        const MCRect cut = MCCommonBox(box, Window());
        return MCIsEmpty(cut) ? MCRect{0, 0, -1, -1}
                              : MCRect{(cut.X0 - FirstX()) >> ShiftX, (cut.Y0 - FirstY()) >> ShiftY,
                                       (cut.X1 - FirstX()) >> ShiftX, (cut.Y1 - FirstY()) >> ShiftY};
    }

    /// <summary>
    /// The pixels of the cells from column <paramref name="first"/> to <paramref name="last"/> of a row of cells, cut to
    /// the window (empty for cells past it).
    /// </summary>
    MCRect BoxOf(int32_t row, int32_t first, int32_t last) const
    {
        const int32_t left = FirstX();
        const int32_t top = FirstY();
        return MCCommonBox(MCRect{left + (first << ShiftX), top + (row << ShiftY), left + ((last + 1) << ShiftX) - 1,
                                  top + ((row + 1) << ShiftY) - 1},
                           Window());
    }

    /// <summary>
    /// The picture moves by (<paramref name="dx"/>, <paramref name="dy"/>), its cells with it. Returns how many columns
    /// and rows further on each cell that's still there is now.
    /// </summary>
    std::pair<int32_t, int32_t> Move(int32_t dx, int32_t dy)
    {
        const int32_t column = Column(OriginX);
        const int32_t row = Row(OriginY);
        OriginX += dx;
        OriginY += dy;
        return {column - Column(OriginX), row - Row(OriginY)};
    }

    /// <summary>
    /// A moving grid's window is made <paramref name="width"/> x <paramref name="height"/>, its picture (and its cells
    /// with it) moved by (<paramref name="dx"/>, <paramref name="dy"/>). Returns what <see cref="Move"/> does.
    /// </summary>
    std::pair<int32_t, int32_t> Resize(int32_t width, int32_t height, int32_t dx, int32_t dy)
    {
        const MCCellGrid sized = Moving(width, height);
        Width = sized.Width;
        Height = sized.Height;
        Across = sized.Across;
        Down = sized.Down;
        return Move(dx, dy);
    }

private:
    MCCellGrid(int32_t width, int32_t height, int32_t more)
        : Width(std::max(width, 0))
        , Height(std::max(height, 0))
        , Across(((Width + (1 << ShiftX) - 1) >> ShiftX) + more)
        , Down(((Height + (1 << ShiftY) - 1) >> ShiftY) + more)
    {
    }

    /// <summary>The cell (counted from the origin's) the window's first column or row lies in.</summary>
    static int32_t Column(int32_t originX) { return -originX >> ShiftX; }
    static int32_t Row(int32_t originY) { return -originY >> ShiftY; }
};
