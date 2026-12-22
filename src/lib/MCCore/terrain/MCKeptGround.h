#pragma once

#include "terrain/MCTerrainWindow.h"
#include "terrain/MCVertex.h"

class MCMapBlockManager;

/// <summary>Port-only (Redux HD): what the software renderer's kept grounds have done, for the tests and the frame log.</summary>
struct MCKeptGroundCounts
{
    /// <summary>Frames laid from the kept ground where it stood (the view didn't move), only what changed drawn.</summary>
    int64_t Still = 0;
    /// <summary>Frames laid from the kept ground moved by the pan, the strips it uncovered and what changed drawn.</summary>
    int64_t Shifted = 0;
    /// <summary>
    /// Frames of a zoom laid from the kept ground: moved and cut to the world surface's new size
    /// (<see cref="MCSavedUnder::Resize"/>), its new edges and what changed drawn.
    /// </summary>
    int64_t Zoomed = 0;
    /// <summary>Frames that drew the whole ground (the first, a jump, the haze, too much changed).</summary>
    int64_t Whole = 0;
    /// <summary>
    /// Why they did: nothing kept (the first frame, a world surface made anew, the haze or the block cache changed); the
    /// quads not all moved alike, or none drawn both frames (a jump); too much changed (half the pane or more); the
    /// surface cleared since, or drawn into as another size (<see cref="MCSavedUnder::Lost"/>).
    /// </summary>
    int64_t WholeNew = 0;
    int64_t WholeUnalike = 0;
    int64_t WholeBusy = 0;
    int64_t WholeLost = 0;
    /// <summary>The quads' tiles and overlays drawn, on every kind of frame.</summary>
    int64_t Quads = 0;
    /// <summary>The boxes drawn into the kept ground (every frame but the Whole), and their pixels.</summary>
    int64_t Boxes = 0;
    int64_t BoxPixels = 0;
    /// <summary>The pixels of ground put back under the boxes, where something stood on it.</summary>
    int64_t UnderPixels = 0;
    /// <summary>The frames whose pixels a pan had to move, the world surface out of room (MCSlidingPixels).</summary>
    int64_t OutOfRoom = 0;
    /// <summary>
    /// The terrain windows' grounds drawn on the software renderer, kept or not (counted by the terrain window, apart from
    /// the keeper: <see cref="MCKeptGround::Rendered"/>).
    /// </summary>
    int64_t Renders = 0;
    /// <summary>Frames compared with the ground drawn whole (<see cref="MCKeptGround::CheckEveryFrame"/>), and how many differed.</summary>
    int64_t Checked = 0;
    int64_t Different = 0;
    /// <summary>The first difference found: the frame's kind, the pixel and its two values, and the quads drawing it.</summary>
    std::string First;
};

/// <summary>
/// Port-only (Redux HD; the software renderer): a terrain window's ground (its tiles and overlays) kept between frames on
/// the world surface itself, where the units and effects are drawn over it. The 1998 game kept the ground on the screen,
/// redrawing what a scroll uncovered (MCVertex's Redraw and EdgeRedraw, MCTerrainBlock's LastVisibleCount); the port
/// drew every tile every frame instead. Here what the units and effects draw over the ground is saved first, a cell at
/// a time (MCSavedUnder, MCRenderer::SaveUnder), and the next frame draws only what differs from the last: when the
/// view pans, the ground moves by the whole pixels every vertex moved, what stands on it and what's saved with it
/// (MCKeptWorld), and the strips it uncovered are drawn; when it zooms, the world surface shows more or less of the map at
/// the same scale, so the ground moves with the view's middle and is cut to the new size (MCSavedUnder::Resize), and its
/// new edges are drawn; a quad whose look changed (the fog of war, a mine, a bridge's
/// overlay), or that came onto or left the pane, is drawn again within its box. The ground is put back under each box,
/// the box cleared and every quad reaching into it drawn, tiles then overlays in the grid's order, cut to the box, so
/// the ground is the one drawn whole, pixel for pixel. A frame the view jumped or changed its haze on, or where most of the
/// ground changed, draws it whole. MCTerrain::ForceRedraw, the original's call for the whole ground, isn't
/// read: what it was set for (a new target, a zoom, a new world surface, a destroyed bridge's, forest's or wall's
/// overlay, a load) moves the grid, changes the surface, or changes a quad's look.
/// </summary>
class MCKeptGround
{
public:
    /// <summary>What a frame's ground is drawn from: a terrain window's projected grid, as MCTerrainWindow::Render has it.</summary>
    struct MCGround
    {
        /// <summary>The grid's vertices, projected this frame.</summary>
        std::span<MCVertex> Grid;
        /// <summary>The grid's quads, row by row, <see cref="QuadsSide"/> a row.</summary>
        std::span<MCTerrainBlock> Blocks;
        int32_t QuadsSide = 0;
        /// <summary>The quads with a corner on the pane (none: every vertex clipped).</summary>
        std::optional<MCGridQuads> OnPane;
        /// <summary>The block cache the vertices index.</summary>
        const MCMapBlockManager& Cache;
        /// <summary>The camera's haze factor.</summary>
        int32_t HazeFactor = 0;
    };

    MCKeptGround();
    ~MCKeptGround();
    MCKeptGround(const MCKeptGround&) = delete;
    MCKeptGround& operator=(const MCKeptGround&) = delete;

    /// <summary>
    /// Draws the ground onto <paramref name="pane"/> (a world surface: a pane over all of its window), from the ground
    /// kept there where it can; then saves what draws into the surface cover until the next frame. False, drawing
    /// nothing, when the pane isn't one: the caller draws the ground itself.
    /// </summary>
    bool Draw(const MCGround& ground, const std::shared_ptr<MCPane>& pane);

    /// <summary>Drops the kept ground and stops saving what draws cover: the next frame draws it whole.</summary>
    void Forget();

    /// <summary>What every kept ground has done since the program started.</summary>
    static const MCKeptGroundCounts& Counts();

    /// <summary>A terrain window drew its ground on the software renderer, kept or not (<see cref="MCKeptGroundCounts::Renders"/>).</summary>
    static void Rendered();

    /// <summary>
    /// Tests only: while on, every frame also draws the ground whole into a picture of its own and compares the world
    /// surface's ground with it, pixel for pixel, before anything else is drawn on it (<see
    /// cref="MCKeptGroundCounts::Checked"/>, <see cref="MCKeptGroundCounts::Different"/>): a draw whose cover wasn't
    /// saved shows as a difference the next frame.
    /// </summary>
    static void CheckEveryFrame(bool on);

private:
    struct MCState;
    std::unique_ptr<MCState> _State;
};
