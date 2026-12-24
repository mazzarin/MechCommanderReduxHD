#pragma once

// Port-only (Redux HD): the jump ring. While the player aims a jump, the edge of the ground every selected unit can jump
// to is drawn as the range rings are (iface/MCRangeRings.h draws both). It says what the click will accept, distance
// alone: the reach a click is checked against (MCTacticalInterface::CanSelectionJumpTo), at the point the click gives.
// Ground inside it that nobody can stand on is still refused.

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

    /// <summary>A tile of the map as it's drawn, and what a click on it gives.</summary>
    struct MCTile
    {
        /// <summary>Its corners on the terrain's projection, clockwise from the top.</summary>
        std::array<MCVector2D, 4> Corners;
        /// <summary>Its top corner in the world: a click anywhere on the tile is at its height.</summary>
        MCVector3D Top;
    };

    /// <summary>Working space for the outline, kept from one to the next.</summary>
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
    };

    /// <summary>
    /// Into <paramref name="lines"/>, the edge of the ground on the loaded map that every one of <paramref name="jumps"/>
    /// reaches, none where they share none. A click's point is worked out from the tile under it as if the tile lay flat
    /// at its top corner's height (MCCamera::InverseProject), so on a slope the edge breaks from one tile to the next, as
    /// the ground a click is taken on does. The slivers that leaves on either side of it, smaller than a tile, aren't
    /// drawn.
    /// </summary>
    void Outline(std::span<const MCJumpReach> jumps, MCWork& work, std::vector<MCLine>& lines);
}
