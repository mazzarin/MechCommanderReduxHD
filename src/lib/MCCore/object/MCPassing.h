#pragma once

class MCMover;

// Port-only (Redux HD; the workspace's SPEC-unit-ai.md, 3c): the player's running units go round a slower one of their
// side. 1998's stop behind it, go on as its cell clears, and stop again a step later: the new path they would plan
// comes only after two seconds' standing, which a unit walking on never gives them.

/// <summary>PREFS "PassSlower" (gameplay): 1 has running units pass slower ones; 0 as the original.</summary>
extern int GPassSlower;

namespace MCPassing
{
    /// <summary>Whether units pass in this mission: PassSlower, outside a match.</summary>
    [[nodiscard]] bool InForce();

    /// <summary>
    /// Has <paramref name="mover"/>, its own path locks lifted, go round the slower units of its side that would hold
    /// it up: its path leaves them room and comes back to its own steps past them. Looked at a few times a second.
    /// </summary>
    /// <returns>Whether it took a way round.</returns>
    bool TakeWayRound(MCMover& mover);
}
