#pragma once

class MCMover;

// Port-only (Redux HD; the workspace's SPEC-unit-ai.md, 3c): what a running unit of a group does to its path as it walks
// it (object/MCGroupMoves.h). It goes round a slower one of its side, where 1998's stops behind it, goes on as its cell
// clears and stops again a step later: the new path they would plan comes only after two seconds' standing, which a unit
// walking on never gives them. Coming in, it goes to a spot of its own, where 1998's all make for the one cell and stand
// wherever they are held up.

namespace MCPassing
{
    /// <summary>
    /// A few times a second, has <paramref name="mover"/>, its own path locks lifted, pick its spot by the goal
    /// (<see cref="TakeSpot"/>) or go round who would hold it up (<see cref="TakeWayRound"/>).
    /// </summary>
    void Steer(MCMover& mover);

    /// <summary>
    /// Has <paramref name="mover"/> go round the slower units of its side that would hold it up: its path leaves them
    /// room and comes back to its own steps past them.
    /// </summary>
    /// <returns>Whether it took a way round.</returns>
    bool TakeWayRound(MCMover& mover);

    /// <summary>
    /// Has <paramref name="mover"/>, coming in to where its player sent it, end its path at a spot that leaves room for
    /// those of its group still on their way (object/MCParkingSpots.h).
    /// </summary>
    /// <returns>Whether its path was planned again.</returns>
    bool TakeSpot(MCMover& mover);
}
