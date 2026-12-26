#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a match map the map editor's core makes, whose events a
// match between games plays (MatchTests.cpp). Made in EditorEventTests.cpp, which is built with the editor's headers;
// not on Windows, whose tests have no such core.
#ifndef _WIN32

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace MCWavesMap
{
    /// <summary>The map's name, as a room picks it.</summary>
    inline constexpr std::string_view Name = "ZZORDERS";
    /// <summary>Its events' places: the depot taken brings two waves; the depot held after them wins it for team 1.</summary>
    inline constexpr size_t Waves = 0;
    inline constexpr size_t Held = 1;
    /// <summary>
    /// The event that would lose team 1's second objective, won before the first, once the first is won: too late.
    /// </summary>
    inline constexpr size_t Undone = 3;
    /// <summary>How far from the barn the first event's earthquake does damage, in metres.</summary>
    inline constexpr int32_t QuakeWithin = 200;
    /// <summary>What the first event says to everyone as each wave comes.</summary>
    inline constexpr std::string_view FirstLine = "The first wave is here.";
    inline constexpr std::string_view SecondLine = "The second wave is here.";

    /// <summary>The map in the tests' user folder, and its part numbers in play; its files go with it.</summary>
    struct MCGiven
    {
        std::shared_ptr<void> Files;
        int32_t Depot = 0;
        /// <summary>A building beside it that no event waits for; one refuses its capture at the end.</summary>
        int32_t Mill = 0;
        /// <summary>One that no event is about: an objective of team 1's is to capture it.</summary>
        int32_t Yard = 0;
        int32_t First = 0;
        int32_t Second = 0;
        /// <summary>A unit that withdraws from the start.</summary>
        int32_t Leaver = 0;
        /// <summary>What the strike with the second wave falls on, and the middle of the earthquake with it.</summary>
        int32_t Shed = 0;
        int32_t Barn = 0;
    };

    /// <summary>Whether the tests' game has what the map editor makes maps from.</summary>
    bool CanMake();
    MCGiven Give();
}

#endif
