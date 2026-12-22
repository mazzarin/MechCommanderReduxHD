#pragma once
#include "vfx/MCVfx.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): what a window shown under the screen's key (MCUnderlay: the world) is
/// darkened through as the picture is made of it, its own pixels staying as drawn: the palette's night
/// (sprite/MCPaletteNight.h). Every pixel takes one colour table, the rest's, but for the cells that name their own (the
/// ground the headlights light). The picture shows the pixel mapped through its table, then through its screen pixel's op,
/// as if the window had been darkened before the screen was drawn over it; so what the window keeps from frame to frame
/// (terrain/MCKeptGround.h, platform/MCKeptWorld.h) is kept by night as by day.
/// </summary>
struct MCWindowShade
{
    /// <summary>A cell's width and height, as a shift (2 x 2 pixels).</summary>
    static constexpr int32_t CellShift = 1;
    static constexpr int32_t CellSize = 1 << CellShift;
    static constexpr size_t TableSize = 256;

    /// <summary>A row of cells: the <c>Count</c> from column <c>First</c> on that name a table each, from <c>Own[At]</c>.</summary>
    struct MCRow
    {
        int32_t First = 0;
        int32_t Count = 0;
        size_t At = 0;

        /// <summary>The columns of cells that name a table: from First up to this.</summary>
        int32_t End() const { return First + Count; }
    };

    /// <summary>The window's size.</summary>
    int32_t Width = 0;
    int32_t Height = 0;
    /// <summary>The table of every pixel but those in the rows' own cells.</summary>
    uint8_t Rest = 0;
    std::vector<MCRow> Rows;
    std::vector<uint8_t> Own;
    /// <summary>The tables named, 256 bytes each.</summary>
    std::vector<uint8_t> Tables;

    /// <summary>One <paramref name="width"/> x <paramref name="height"/>, every pixel taking <paramref name="rest"/>; no tables yet.</summary>
    static MCWindowShade Even(int32_t width, int32_t height, uint8_t rest);

    /// <summary>The shade <paramref name="window"/> is shown through; none when it has none, or one of another size.</summary>
    static std::shared_ptr<const MCWindowShade> Of(const MCWindow& window);

    /// <summary>The window's pixels as they're shown: a copy, mapped through its shade.</summary>
    static std::vector<uint8_t> Shown(const MCWindow& window);

    /// <summary>The table of the cell at <paramref name="column"/> of <paramref name="row"/>.</summary>
    uint8_t TableOf(const MCRow& row, int32_t column) const
    {
        return column >= row.First && column < row.End() ? Own[row.At + static_cast<size_t>(column - row.First)] : Rest;
    }

    /// <summary>
    /// Pixels of row <paramref name="y"/>, as they're shown: <paramref name="out"/> gets pixel <paramref name="columns"/>
    /// [i] (never stepping back) of <paramref name="pixels"/>, the row's, mapped through its table.
    /// </summary>
    void Map(std::span<uint8_t> out, std::span<const uint8_t> pixels, std::span<const int32_t> columns,
             int32_t y) const;

    /// <summary>Whether it's the same shade: every pixel through the same table.</summary>
    bool Same(const MCWindowShade& other) const;

    /// <summary>
    /// Calls <paramref name="each"/>(the pixels, inclusive) for boxes covering every pixel whose table isn't the one it had
    /// in <paramref name="last"/>; all of the window when the two aren't alike (<see cref="Alike"/>).
    /// </summary>
    void EachChange(const MCWindowShade& last, const std::function<void(const MCRect&)>& each) const;

private:
    /// <summary>Whether they differ in their cells' tables at most: one size, one table for the rest, the same tables.</summary>
    bool Alike(const MCWindowShade& other) const;

    /// <summary>Whether a row of each names the same tables for the same cells.</summary>
    static bool SameRow(const MCWindowShade& a, const MCWindowShade& b, size_t row);
};
