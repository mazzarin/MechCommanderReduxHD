#pragma once

// Port-only (Redux HD): range rings. While the player holds RANGE RINGS (V), or from one press of it to the next, the
// selected units show how far their weapons reach: each unit a ring on the ground for each of the payload screen's range
// bands its working weapons are in (1998's short, medium and long lists, which take a weapon by its long range:
// logistics/MCMechBay.h), at the farthest long range among them, in the colour of the command palette's button for that
// range (S, M or L). Several units' rings of a band are drawn as one outline, the edge of their reach together. A player
// option (PREFS "RangeRings", main/MCHdSettings.h): off by default, held in the personal build, with HD or without (it
// needs none of the pack).

#include "lib/MCVector2D.h"

class MCCamera;
class MCMover;

namespace MCMechBay
{
    enum class MCFitList : uint8_t;
}

/// <summary>
/// Port-only: PREFS "RangeRings", what RANGE RINGS does (<see cref="MCRangeRingsSetting"/>): the original's default is off,
/// the personal build's held, with HD or without.
/// </summary>
extern int GRangeRings;

/// <summary>GRangeRings's values.</summary>
enum MCRangeRingsSetting : int
{
    /// <summary>The key shows nothing.</summary>
    RangeRingsOff = 0,
    /// <summary>The rings show while the key is held.</summary>
    RangeRingsHold = 1,
    /// <summary>A press of the key shows them, the next hides them.</summary>
    RangeRingsToggle = 2,
};

namespace MCRangeRings
{
    /// <summary>
    /// The rings drawn: the selection's weapons' reach, in unbroken lines, and the ground it can jump to, in dashes
    /// (iface/MCJumpRing.h).
    /// </summary>
    enum class MCRingKind : uint8_t
    {
        Weapons,
        Jump,
    };

    inline constexpr std::array RingKinds = {MCRingKind::Weapons, MCRingKind::Jump};

    /// <summary>
    /// A ring: the range band it stands for, and how far its weapons reach on the ground, in world units: their long
    /// range (metres) over the mission's MetersPerWorldUnit, the distance at which the game (MCGameObject::DistanceFrom)
    /// measures a target at that range.
    /// </summary>
    struct MCRing
    {
        MCMechBay::MCFitList Band{};
        float Radius = 0.0f;

        bool operator==(const MCRing&) const = default;
    };

    /// <summary>
    /// <paramref name="mover"/>'s rings, short first: one for each band a weapon of its that can fire (not disabled,
    /// with shots left) is in, at the farthest long range of those weapons. None for a mover without such a weapon.
    /// </summary>
    std::vector<MCRing> RingsOf(MCMover& mover);

    /// <summary>The palette index a ring of <paramref name="band"/> is drawn in (a weapon band's: short, medium or long).</summary>
    uint8_t ColorOf(MCMechBay::MCFitList band);

    /// <summary>The palette index the jump ring is drawn in.</summary>
    uint8_t JumpRingColor();

    /// <summary>
    /// Whether the rings of <paramref name="kind"/> show now. The weapons': a mission's interface is up and RANGE RINGS is
    /// held, or pressed on where the option toggles them. A text line (the chat's) having the keys lets go of a held RANGE
    /// RINGS: its key-up would go to the line, never the interface. The jump ring: its option is on and a jump is being
    /// aimed, however it was picked.
    /// </summary>
    bool Shown(MCRingKind kind = MCRingKind::Weapons);

    /// <summary>
    /// Adds the selected units' rings to the draw list for <paramref name="camera"/> when they show, each following
    /// the ground, under every unit and object, the markers and the interface; where a weapons' ring of one unit lies
    /// inside another's of its band, it isn't drawn (each band one outline). Their lines are worked out again only when the
    /// selection's rings, the zoom, the camera's angle or the map change: a still selection's draw the same lines each
    /// frame, the view's scroll taken off as they're drawn.
    /// </summary>
    void Draw(const MCCamera& camera);

    /// <summary>Port-only, for tests: a line of the rings on the world's picture, in its ring's colour.</summary>
    struct MCRingLine
    {
        uint8_t Color = 0;
        MCVector2D From;
        MCVector2D To;

        bool operator==(const MCRingLine& other) const
        {
            return Color == other.Color && From.X == other.From.X && From.Y == other.From.Y && To.X == other.To.X &&
                   To.Y == other.To.Y;
        }
    };

    /// <summary>
    /// Port-only, for tests: the selected units' rings' lines on <paramref name="camera"/>'s picture now, as
    /// <see cref="Draw"/> draws them: from the lines kept from before while nothing they come from has changed
    /// (<paramref name="cached"/>), or worked out afresh.
    /// </summary>
    std::vector<MCRingLine> Lines(const MCCamera& camera, bool cached, MCRingKind kind = MCRingKind::Weapons);

    /// <summary>Port-only, for tests: how many times the rings' lines have been worked out for drawing.</summary>
    uint64_t Rebuilds(MCRingKind kind = MCRingKind::Weapons);
}
