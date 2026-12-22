#pragma once

#include "platform/MCChangedCells.h"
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
    static constexpr int32_t CellShiftX = MCChangedCells::ShiftX;
    static constexpr int32_t CellShiftY = MCChangedCells::ShiftY;

    /// <summary>Whether draws into the window save what they cover.</summary>
    bool On = false;

    /// <summary>
    /// Whether the window's keeper is drawing into it (the ground), marking what it draws in <see cref="Changes"/>
    /// itself: its draws save nothing.
    /// </summary>
    bool Keeping = false;

    /// <summary>
    /// Where the window's pixels changed: the cells saved (something is drawn there) and put back, what its keeper marks,
    /// and all of it while draws aren't seen (<see cref="DrawnUnseen"/>).
    /// </summary>
    MCChangedCells Changes;

    /// <summary>A draw into the window while this is off: where isn't known, unless its keeper draws and marks it.</summary>
    void DrawnUnseen()
    {
        if (!Keeping)
        {
            Changes.MarkAll();
        }
    }

    /// <summary>Sizes it for a window of <paramref name="width"/> x <paramref name="height"/>, nothing saved.</summary>
    void Size(int32_t width, int32_t height);

    /// <summary>
    /// Saves the cells of <paramref name="window"/> that <paramref name="box"/> reaches (cut to the window) and that
    /// haven't been saved since the last put-back. When they would take the cells saved past half the window's, or the
    /// window isn't the size this was made for, it saves nothing, stops saving and is <see cref="Lost"/>: the window is
    /// to be drawn whole.
    /// </summary>
    void Save(const MCWindow& window, const MCRect& box) { Save(window, std::span<const MCRect>(&box, 1)); }

    /// <summary>
    /// <see cref="Save"/> for all of <paramref name="boxes"/> together (a line's pixels, an ellipse's runs): their cells
    /// are all saved, or, past the limit, none.
    /// </summary>
    void Save(const MCWindow& window, std::span<const MCRect> boxes);

    /// <summary>
    /// The window's pixels were cleared to zeros or replaced outside the renderers (MCRenderer::Cleared): nothing saved
    /// is put back (<see cref="Lost"/>), and until something is drawn into it the window holds zeros
    /// (<see cref="Zeroed"/>).
    /// </summary>
    void Cleared();

    /// <summary>Writes the saved cells back into <paramref name="window"/>; then nothing is saved. Returns the pixels written.</summary>
    int64_t PutBack(MCWindow& window);

    /// <summary>Forgets what was saved (the window is to be drawn whole), whether it was lost and whether it was cleared.</summary>
    void Drop();

    /// <summary>
    /// Whether a draw reached more than it could save since the last put-back (see <see cref="Save"/>), or the window
    /// was cleared (<see cref="Cleared"/>).
    /// </summary>
    bool Lost() const { return _Lost; }

    /// <summary>Whether the window holds only zeros: cleared, and nothing drawn into it since (see <see cref="Cleared"/>).</summary>
    bool Zeroed() const { return _Zeroed; }

private:
    /// <summary>Copies the rows of <paramref name="box"/> (in the window) from one picture of the window's size to another.</summary>
    void CopyBox(const uint8_t* from, uint8_t* to, const MCRect& box) const;

    /// <summary>
    /// Calls <paramref name="each"/>(cell row, its flags, first column, last column) for each row of cells each of
    /// <paramref name="boxes"/> reaches (cut to the window).
    /// </summary>
    template <typename Each> void EachCellRow(std::span<const MCRect> boxes, Each&& each);

    int32_t _Width = 0;
    int32_t _Height = 0;
    int32_t _Across = 0;
    int32_t _Down = 0;
    /// <summary>Per cell, whether it's saved (or, within a Save, being taken).</summary>
    std::vector<uint8_t> _Saved;
    size_t _SavedCount = 0;
    /// <summary>The saved cells' pixels, where they lie in the window (the rest unused).</summary>
    std::vector<uint8_t> _Pixels;
    bool _Lost = false;
    bool _Zeroed = false;
};
