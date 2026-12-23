#pragma once

#include "platform/MCCellGrid.h"
#include "vfx/MCVfx.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): the ground under what's drawn over it on the world surface, kept a cell
/// at a time. While <see cref="On"/>, the first draw to reach a cell saves its ground, and the cell knows what was drawn
/// on it (<see cref="Drawn"/>). The kept world (MCKeptWorld) puts the ground back and draws again only the cells whose
/// draws changed; the kept ground (terrain/MCKeptGround.h) puts back those it draws in. The cells move with the ground
/// (<see cref="Move"/>), so what stands on it stays saved as the view pans, and as it zooms (<see cref="Resize"/>).
/// </summary>
class MCSavedUnder
{
public:
    /// <summary>What's drawn on a cell: nothing, so its ground isn't saved and lies bare.</summary>
    static constexpr uint64_t Bare = 0;
    /// <summary>... or draws made as they came, not known (see <see cref="Save"/>). Anything else: a hash of its draws.</summary>
    static constexpr uint64_t Unknown = 1;

    /// <summary>A picture more than this share of which (a half) is to be drawn again is drawn whole instead.</summary>
    static constexpr int64_t WholeShareOf = 2;

    /// <summary>The picture the window's keeper left in it, and what the window's new sizes have done to it since.</summary>
    struct MCLeft
    {
        /// <summary>The window's first pixel (only compared, never read through).</summary>
        const uint8_t* Pixels = nullptr;
        /// <summary>The part of the window it fills: all of it, but for a new size's edges.</summary>
        MCRect Box{0, 0, -1, -1};
        /// <summary>Whether the window was made another size since (<see cref="Resize"/>), and how far that moved it.</summary>
        bool Resized = false;
        int32_t MovedX = 0;
        int32_t MovedY = 0;
    };

    /// <summary>Whether draws into the window save what they cover.</summary>
    bool On = false;

    /// <summary>
    /// Whether the window's keeper is drawing into it (the ground), marking what it draws in <see cref="Changes"/>
    /// itself: its draws save nothing.
    /// </summary>
    bool Keeping = false;

    /// <summary>
    /// Whether the window holds the last frame's picture where its keeper didn't draw: what's drawn over the ground is
    /// worth holding back (MCKeptWorld). Not where the whole ground was drawn.
    /// </summary>
    bool Kept = false;

    /// <summary>What the window's keeper left in it: set each time it has drawn (none until then).</summary>
    MCLeft Left;

    /// <summary>
    /// Where the window's pixels changed: where something is drawn as it comes and where ground is put back, what its
    /// keepers mark, and all of it while draws aren't seen (<see cref="DrawnUnseen"/>).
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

    /// <summary>Whether it's sized for <paramref name="window"/>, which has pixels.</summary>
    bool Fits(const MCWindow& window) const
    {
        return window.Pixels != nullptr && window.XMax + 1 == _Grid.Width && window.YMax + 1 == _Grid.Height;
    }

    /// <summary>
    /// A draw made as it comes reaches <paramref name="box"/> of <paramref name="window"/>: the bare cells there are
    /// saved, and what's drawn on all of them is <see cref="Unknown"/>. In a window this wasn't sized for it saves
    /// nothing, stops saving and is <see cref="Lost"/>: the window is to be drawn whole.
    /// </summary>
    void Save(const MCWindow& window, const MCRect& box) { Save(window, std::span<const MCRect>(&box, 1)); }

    /// <summary><see cref="Save"/> for each of <paramref name="boxes"/> (a line's pixels, an ellipse's runs).</summary>
    void Save(const MCWindow& window, std::span<const MCRect> boxes);

    /// <summary>
    /// The window's pixels were cleared to zeros or replaced outside the renderers (MCRenderer::Cleared): nothing saved
    /// is put back (<see cref="Lost"/>), and until something is drawn into it the window holds zeros
    /// (<see cref="Zeroed"/>).
    /// </summary>
    void Cleared();

    /// <summary>
    /// The window's picture moved by (<paramref name="dx"/>, <paramref name="dy"/>), what's saved with it. A cell the move
    /// brings further into view has saved only what was in view.
    /// </summary>
    void Move(int32_t dx, int32_t dy);

    /// <summary>
    /// Makes <paramref name="window"/>, this one's, <paramref name="width"/> x <paramref name="height"/> with its picture
    /// and what's saved under it kept, moved by (<paramref name="dx"/>, <paramref name="dy"/>); its new edges are zeros
    /// (MCSlidingPixels::Resize), <see cref="Left"/> says where. False, nothing done, when what it holds isn't its
    /// keeper's last picture, or that would fill less than half of it: it's to be made anew and drawn whole.
    /// </summary>
    bool Resize(MCWindow& window, int32_t width, int32_t height, int32_t dx, int32_t dy);

    /// <summary>Puts all of the saved ground back into <paramref name="window"/>: every cell is bare. Returns the pixels written.</summary>
    int64_t PutBack(MCWindow& window);

    /// <summary><see cref="PutBack"/> for the cells <paramref name="box"/> reaches.</summary>
    int64_t PutBack(MCWindow& window, const MCRect& box);

    /// <summary>
    /// The window as its ground alone: <paramref name="window"/> copied into <paramref name="ground"/> (of its size), the
    /// saved ground put back there; nothing changes here.
    /// </summary>
    void CopyGround(const MCWindow& window, MCWindow& ground) const;

    /// <summary>Forgets what was saved (the window is to be drawn whole), whether it was lost and whether it was cleared.</summary>
    void Drop();

    /// <summary>What the window holds isn't known: it's to be drawn whole.</summary>
    void Lose();

    /// <summary>
    /// Whether what the window holds isn't known: it was cleared (<see cref="Cleared"/>), drawn into as another size
    /// (<see cref="Save"/>), or blended through a table that changed (MCRenderer::AlphaTableChanged).
    /// </summary>
    bool Lost() const { return _Lost; }

    /// <summary>Whether the window holds only zeros: cleared, and nothing drawn into it since (see <see cref="Cleared"/>).</summary>
    bool Zeroed() const { return _Zeroed; }

    // For the window's kept draws (MCKeptWorld).

    const MCCellGrid& Grid() const { return _Grid; }

    /// <summary>What's drawn on a cell (<see cref="Bare"/>, <see cref="Unknown"/> or its draws' hash).</summary>
    uint64_t Drawn(size_t cell) const { return _Drawn[cell]; }

    /// <summary>
    /// Makes a cell of <paramref name="window"/> its ground, saved when <paramref name="draws"/> are to come
    /// (<see cref="Bare"/>: none).
    /// </summary>
    void Start(MCWindow& window, int32_t column, int32_t row, uint64_t draws);

private:
    /// <summary>A cell's pixels, saved (where it's cut by the window's edge, only those in it).</summary>
    static constexpr size_t CellPixels = size_t{1} << (MCCellGrid::ShiftX + MCCellGrid::ShiftY);

    /// <summary>
    /// The cells after they moved <paramref name="columns"/> and <paramref name="rows"/> further on from where they were in
    /// <paramref name="then"/>: each takes what's drawn on it and where its ground is saved with it; one that came in is
    /// bare, with a place no other has.
    /// </summary>
    void Follow(const MCCellGrid& then, int32_t columns, int32_t rows);

    /// <summary>Saves a cell's ground.</summary>
    void Take(const MCWindow& window, int32_t column, int32_t row);

    /// <summary>Writes a cell's saved ground into <paramref name="window"/>. Returns the pixels written.</summary>
    int64_t Lay(MCWindow& window, int32_t column, int32_t row) const;

    /// <summary>Calls <paramref name="each"/>(a row of the cell in the window, in what's saved, its pixels).</summary>
    template <typename Each> int64_t EachRow(int32_t column, int32_t row, Each&& each) const;

    MCCellGrid _Grid;
    /// <summary>Per cell, what's drawn on it, and where its saved ground lies in <c>_Pixels</c> (a cell's worth each).</summary>
    std::vector<uint64_t> _Drawn;
    std::vector<uint32_t> _Slots;
    std::vector<uint8_t> _Pixels;
    /// <summary>Room to move the cells' rows in, and which of the places in <c>_Pixels</c> are a cell's.</summary>
    std::vector<uint64_t> _DrawnThen;
    std::vector<uint32_t> _SlotsThen;
    std::vector<uint8_t> _SlotTaken;
    bool _Lost = false;
    bool _Zeroed = false;
};
