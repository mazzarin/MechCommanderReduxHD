#pragma once

#include <optional>

class MCFitIniFile;

/// <summary>
/// Port-only (Redux HD): an earthquake in a single-player mission. A light tremor warns; the main shock five seconds
/// later shakes the picture, has every standing mech check its footing and damages the buildings, and may bring a bridge
/// down; an aftershock follows. Its damage is the game's own weapon hits and its falls the game's own piloting checks.
/// </summary>
/// <remarks>
/// Everything is timed from the mission's clock (ScenarioTime) and nothing else is kept, so a saved game has nothing of
/// it: once its time is back, <see cref="Resume"/>. None in a multiplayer game: what it does isn't among what a room's games agree on yet.
/// </remarks>
namespace MCEarthquake
{
    /// <summary>An earthquake: when its tremor starts, how hard it is and whether a bridge falls.</summary>
    struct MCQuake
    {
        /// <summary>The mission's second (ScenarioTime) its tremor starts at.</summary>
        float Time = 0.0f;
        /// <summary>How hard: 1 the design's, 0 nothing.</summary>
        float Strength = 1.0f;
        /// <summary>Whether its main shock brings down a bridge nobody is on.</summary>
        bool Bridge = false;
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
    /// <summary>A saved battle's time is back: the shocks before it have been, and what they did is in the battle.</summary>
    void Resume();
    /// <summary>The mission's earthquake, if it has one.</summary>
    const std::optional<MCQuake>& Planned();

    /// <summary>A frame of the mission's logic (MCScenario::Run): makes the shocks this frame's time reached.</summary>
    void Update();

    /// <summary>How hard the ground shakes now, 0 to 1 (the main shock at strength 1).</summary>
    float Shaking();

    /// <summary>Whether a rumble starts this frame, and how loud (0 to 1); taken once (the sound system).</summary>
    std::optional<float> TakeRumble();
}
