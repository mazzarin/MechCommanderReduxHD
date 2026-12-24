#pragma once

// Port-only (Redux HD): the jump ring. While the player aims a jump, the edge of the ground every selected unit can jump
// to is drawn on the ground in dashes (iface/MCRangeRings.h draws it, and the range rings). It says what the click will
// accept, distance alone: the reach a click is checked against (MCTacticalInterface::CanSelectionJumpTo), at the point the
// click gives, the notches between one tile of a slope and the next eased into bends. Ground inside it that nobody can
// stand on is still refused.

#include "lib/MCVector2D.h"
#include "lib/MCVector3D.h"

/// <summary>
/// Port-only: PREFS "JumpRing": 1 shows the ring while a jump is aimed, 0 doesn't (the original's default; the personal
/// build's is 1, with HD or without).
/// </summary>
extern int GJumpRing;

/// <summary>A unit's jump as the player's click is checked against it: from where, and how far (world units).</summary>
struct MCJumpReach
{
    MCVector3D From;
    float Range = 0.0f;

    /// <summary>
    /// How much further than <paramref name="position"/> it reaches, height counted: below 0, <paramref name="position"/>
    /// is refused.
    /// </summary>
    float Spare(const MCVector3D& position) const;

    bool operator==(const MCJumpReach& other) const
    {
        return From.X == other.From.X && From.Y == other.From.Y && From.Z == other.From.Z && Range == other.Range;
    }
};

namespace MCJumpRing
{
    /// <summary>A line between two points on the terrain's projection (MCTerrain::ProjectTerrain).</summary>
    struct MCLine
    {
        MCVector2D From;
        MCVector2D To;
    };

    /// <summary>A closed edge on the terrain's projection: its points in order, the last joined to the first.</summary>
    using MCEdge = std::vector<MCVector2D>;

    /// <summary>A tile of the map as it's drawn, and what a click on it gives.</summary>
    struct MCTile
    {
        /// <summary>Its corners on the terrain's projection, clockwise from the top.</summary>
        std::array<MCVector2D, 4> Corners;
        /// <summary>Its top corner in the world: a click anywhere on the tile is at its height.</summary>
        MCVector3D Top;
    };

    /// <summary>Working space for the outline and its dashes, kept from one to the next.</summary>
    struct MCWork
    {
        std::vector<MCTile> Tiles;
        /// <summary>At each point of a grid on the terrain's projection, the least any unit has to spare.</summary>
        std::vector<float> Spare;
        /// <summary>The tile each of them is on (an index into Tiles), or NoTile.</summary>
        std::vector<int32_t> TileAt;
        /// <summary>The points told to be in some piece of the ground (1), and those of the last piece followed.</summary>
        std::vector<uint8_t> Followed;
        std::vector<size_t> Piece;
        /// <summary>For each side of the grid's squares, the one the edge runs on to from it, or NoSide.</summary>
        std::vector<size_t> Next;
        /// <summary>
        /// For each point of an edge, whose reach it's the end of (an index into the jumps, or one past them where the map
        /// ends first), and the first point of each run of them that are one's.
        /// </summary>
        std::vector<size_t> Whose;
        std::vector<size_t> Runs;
        /// <summary>The corners of the outline's edges, where one unit's reach gives way to another's.</summary>
        std::vector<MCVector2D> Corners;
        /// <summary>How far round an edge each of its points is, then the length all round.</summary>
        std::vector<float> Along;
        /// <summary>An edge as points evenly along it, and how much each of its neighbours counts as it's eased.</summary>
        MCEdge Even;
        std::vector<float> Weights;
    };

    /// <summary>
    /// Into <paramref name="edges"/>, the edge of the ground on the loaded map that every one of <paramref name="jumps"/>
    /// reaches: one closed edge round it, and one round each part of it that lies apart or can't be reached; none where
    /// they share none. A click's point is worked out from the tile under it as if the tile lay flat
    /// at its top corner's height (MCCamera::InverseProject), so on a slope the edge breaks from one tile to the next, as
    /// the ground a click is taken on does. The slivers that leaves on either side of it, smaller than a tile, aren't
    /// drawn.
    /// </summary>
    void Outline(std::span<const MCJumpReach> jumps, MCWork& work, std::vector<MCEdge>& edges);

    /// <summary>
    /// Eases <paramref name="edge"/>, one of the outline <paramref name="work"/> was last used for, along its own length: the
    /// breaks between one tile and the next become gentle bends, a corner where two units' ranges cross stays, and it stays
    /// as large as it was. Its points are then evenly along the edge it was.
    /// </summary>
    void Ease(MCEdge& edge, MCWork& work);

    /// <summary>
    /// Adds <paramref name="edge"/>'s dashes to <paramref name="lines"/>, a few lines end to end each: a whole number of
    /// them, all of a length, with the same gap after each, the last too. Their length is the ground's, so they lie on it as
    /// the view scrolls and zooms. <paramref name="dashes"/> is how many it had before it changed, 0 when it's new, then how
    /// many it has: as many while they nearly fit, three at least. Round so little ground that three would be specks they
    /// have no gaps: one line all round.
    /// </summary>
    void Dashes(std::span<const MCVector2D> edge, MCWork& work, int32_t& dashes, std::vector<MCLine>& lines);
}
