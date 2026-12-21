#pragma once

#include "vfx/MCVfx.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): what a window held under the draws made into it since it was last put
/// back, kept a cell at a time. While <see cref="On"/>, each software draw into the window first saves the cells it
/// reaches that it hasn't saved yet (MCRenderer::SaveUnder); <see cref="PutBack"/> writes them back. The kept ground
/// uses it: the world surface keeps the ground between frames, and only where the units and effects were drawn over it
/// is it put back.
/// </summary>
class MCSavedUnder
{
public:
    /// <summary>A cell's width and height, as shifts (32 x 32 pixels).</summary>
    static constexpr int32_t CellShiftX = 5;
    static constexpr int32_t CellShiftY = 5;

    /// <summary>Whether draws into the window save what they cover.</summary>
    bool On = false;

    /// <summary>Sizes it for a window of <paramref name="width"/> x <paramref name="height"/>, nothing saved.</summary>
    void Size(int32_t width, int32_t height);

    /// <summary>
    /// Saves the cells of <paramref name="window"/> that <paramref name="box"/> reaches (cut to the window) and that
    /// haven't been saved since the last put-back. Once half the cells are saved, or the window isn't the size this
    /// was made for, it stops saving and is <see cref="Lost"/>: the window is to be drawn whole.
    /// </summary>
    void Save(const MCWindow& window, const MCRect& box);

    /// <summary>Writes the saved cells back into <paramref name="window"/>; then nothing is saved. Returns the pixels written.</summary>
    int64_t PutBack(MCWindow& window);

    /// <summary>Forgets what was saved (the window is to be drawn whole), and whether it was lost.</summary>
    void Drop();

    /// <summary>Whether a draw reached more than it could save since the last put-back (see <see cref="Save"/>).</summary>
    bool Lost() const { return _Lost; }

private:
    /// <summary>Copies the rows of <paramref name="box"/> (in the window) from one picture of the window's size to another.</summary>
    void CopyBox(const uint8_t* from, uint8_t* to, const MCRect& box) const;

    int32_t _Width = 0;
    int32_t _Height = 0;
    int32_t _Across = 0;
    int32_t _Down = 0;
    /// <summary>Per cell, whether it's saved.</summary>
    std::vector<uint8_t> _Saved;
    size_t _SavedCount = 0;
    /// <summary>The saved cells' pixels, where they lie in the window (the rest unused).</summary>
    std::vector<uint8_t> _Pixels;
    bool _Lost = false;
};
