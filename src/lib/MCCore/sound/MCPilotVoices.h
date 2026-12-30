#pragma once

#include <cstdint>
#include <span>
#include <string_view>

/// <summary>
/// Port-only (Redux HD): the lines in which a MechWarrior says who he is. 1998's 30 voices (PILOTA.PAK to PILOTAD.PAK)
/// each have two, and the fan campaigns' own MechWarriors borrow those voices: Prometheus's Cleopatra and Leya both
/// said "This is Isis.", as Isis does.
/// </summary>
namespace MCPilotVoices
{
    /// <summary>A voice's two lines with its callsign in them: "Isis here." and "This is Isis.".</summary>
    inline constexpr int32_t NameHereLine = 9;
    inline constexpr int32_t ThisIsNameLine = 10;
    /// <summary>A voice's first line, an order taken with nobody's name in it ("Leave it to me, sir.").</summary>
    inline constexpr int32_t OrderTakenLine = 0;

    /// <summary>Whether <paramref name="line"/> (a wave, as the voice's file holds it) is one of 1998's recordings of a
    /// callsign, and not of <paramref name="callsign"/>. A recording of the campaign's own is taken at its word.
    /// </summary>
    bool SaysAnothersCallsign(std::span<const uint8_t> line, std::string_view callsign);
}
