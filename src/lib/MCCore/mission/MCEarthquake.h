#pragma once

#include "lib/MCVector2D.h"

#include <optional>
#include <vector>

class MCFitIniFile;

/// <summary>
/// Port-only (Redux HD): earthquakes. A light tremor warns; the main shock five seconds later shakes the picture, has
/// every standing mech check its footing and damages the buildings, and may bring a bridge down; an aftershock follows.
/// Its damage is the game's own weapon hits and its falls the game's own piloting checks.
/// </summary>
/// <remarks>
/// One is a single-player mission's own, at a time of its clock and all over its map; an event starts the others
/// (mission/MCEventsScript.h), each round a place. In a multiplayer game every game shakes and only the host's does the
/// damage, which goes to the others as any hit and fall does. All of it is timed from the mission's clock (ScenarioTime):
/// a saved battle has the events' earthquakes that aren't over (<see cref="Unfinished"/>) and no more.
/// </remarks>
namespace MCEarthquake
{
    /// <summary>An earthquake: when its tremor starts, how hard it is, whether a bridge falls, and where it is.</summary>
    struct MCQuake
    {
        /// <summary>The mission's second (ScenarioTime) its tremor starts at.</summary>
        float Time = 0.0f;
        /// <summary>How hard: 1 the design's, 0 nothing.</summary>
        float Strength = 1.0f;
        /// <summary>Whether its main shock brings down a bridge nobody is on.</summary>
        bool Bridge = false;
        /// <summary>Its middle, in world units; none for one all over the map, a mission's own.</summary>
        std::optional<MCVector2D> Centre;
        /// <summary>How far from its middle it damages buildings and trips mechs, in world units.</summary>
        float Radius = 0.0f;
    };

    /// <summary>The scenario's [Earthquake] block (Time, Strength, Bridge); none without one or without a time.</summary>
    std::optional<MCQuake> Read(MCFitIniFile& file);

    /// <summary>
    /// Sets the mission's earthquake (a mission's load; none clears it). One given on the command line
    /// (<see cref="Force"/>) goes before the mission's own.
    /// </summary>
    void Set(const std::optional<MCQuake>& quake);
    /// <summary>For trying one in any mission: every mission loaded from now on has this one ("-earthquake").</summary>
    void Force(const MCQuake& quake);
    /// <summary>One more, from its own time on, beside any there are: an event's.</summary>
    void Start(const MCQuake& quake);
    /// <summary>The mission's events may start one: told as its script loads.</summary>
    void Expect();
    /// <summary>Whether the mission may shake: it has an earthquake, or its events may start one.</summary>
    bool MayCome();
    /// <summary>The events' earthquakes that aren't over, for a saved battle; each put back by <see cref="Start"/>.</summary>
    std::vector<MCQuake> Unfinished();
    /// <summary>
    /// A saved battle's time and earthquakes are back: the shocks before that time have been, and what they did is in the
    /// battle.
    /// </summary>
    void Resume();

    /// <summary>A frame of the mission's logic (MCScenario::Run): makes the shocks this frame's time reached.</summary>
    void Update();

    /// <summary>
    /// How hard the ground shakes now where the player looks, 0 to 1 (the main shock at strength 1, near its middle).
    /// </summary>
    float Shaking();

    /// <summary>Whether a rumble starts this frame, and how loud (0 to 1); taken once (the sound system).</summary>
    std::optional<float> TakeRumble();
}
