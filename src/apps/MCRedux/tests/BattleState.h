#pragma once

// Port-only: the battle's state as the tests read it, in parts: each part a hash and, to name the field two runs part on,
// a listing. Read from the live game by code of its own, never by what saves or sends the battle.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace MCTestGame
{
    /// <summary>A part of the battle's state.</summary>
    enum class MCStatePart
    {
        /// <summary>Every unit: where it is, how it moves, its damage, its weapons, its legs and torso.</summary>
        Units,
        /// <summary>Every pilot: orders, alarms, target, memory, brain times, tallies.</summary>
        Pilots,
        /// <summary>The paths being walked and those asked for, in the queue's order.</summary>
        Movement,
        /// <summary>Buildings, trees, walls, bridges, gates and turrets: damage, fire, collapse, opening.</summary>
        Structures,
        /// <summary>The movement map's cells and overlays, its doors and what each side sees.</summary>
        Map,
        /// <summary>The scripts' values that live outside their modules: messages and what the mission's returned.</summary>
        Scripts,
        /// <summary>Objectives, time limit, clocks and the mission's timers as time left.</summary>
        Mission,
        /// <summary>Each team's sensors and contacts.</summary>
        Sensors,
        /// <summary>Shots, strikes, explosions, fires and drones.</summary>
        InFlight,
        /// <summary>The gameplay dice.</summary>
        Dice,
    };

    inline constexpr size_t StatePartCount = 10;

    /// <summary>The parts' names, in their order.</summary>
    inline constexpr std::array<std::string_view, StatePartCount> StatePartNames{
        "units", "pilots", "movement", "structures", "map", "scripts", "mission", "sensors", "in flight", "dice"};

    using MCPartHashes = std::array<uint32_t, StatePartCount>;

    /// <summary>FNV-1a of each part of the battle up now (floats by their bits); every part's start value with none.</summary>
    MCPartHashes PartHashes();

    /// <summary>Part <paramref name="part"/>'s fields, a line each (<c>unit 512.Position.X = 1234.5 (0x449a5000)</c>).</summary>
    std::string PartListing(MCStatePart part);

    /// <summary><paramref name="hashes"/> as one.</summary>
    uint32_t WholeHash(std::initializer_list<uint32_t> hashes);
}
