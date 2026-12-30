#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Port-only (Redux HD): how the four units of a drop zone stand. The zone's block in a mission's file has an offset from its
// place and a direction for each of them, which every version of the game reads.

namespace MCMissionWords
{
    /// <summary>
    /// The ways on the screen, from down it and on round by its right: an eighth of a turn each, from the direction 0
    /// degrees. Every other one is one of <see cref="Facings"/>.
    /// </summary>
    inline constexpr std::array<std::string_view, 8> Ways = {"south", "southeast", "east", "northeast",
                                                             "north", "northwest", "west", "southwest"};
}

namespace MCDropZone
{
    /// <summary>The units after the first.</summary>
    inline constexpr size_t Others = 3;
    inline constexpr int32_t Units = static_cast<int32_t>(Others) + 1;

    /// <summary>A unit's place from the first one's in the world's units: X with the map's columns, Y against its rows.</summary>
    struct Offset
    {
        int32_t X = 0;
        int32_t Y = 0;

        bool operator==(const Offset&) const = default;
    };

    using Square = std::array<Offset, Others>;
}

/// <summary>How a drop zone's four units stand: the ways are places in MCMissionWords::Ways.</summary>
struct MCDropZoneFormation
{
    /// <summary>The way all four face.</summary>
    int32_t Facing = 0;
    /// <summary>The way the square goes from the first of them, which stands at the zone's place.</summary>
    int32_t Square = 0;
    /// <summary>A solo mission's: how many units the player may bring here.</summary>
    int32_t Units = MCDropZone::Units;
    /// <summary>A solo mission's: the first unit's place from the middle of the zone's cell.</summary>
    MCDropZone::Offset First;
    /// <summary>A solo mission's: the others' places from the first one's, where they aren't the square's.</summary>
    std::optional<MCDropZone::Square> Rest;

    /// <summary>The others' places from the first one's.</summary>
    const MCDropZone::Square& Places() const;

    bool operator==(const MCDropZoneFormation&) const = default;
};

namespace MCDropZone
{
    inline constexpr int32_t WholeTurn = 360;
    inline constexpr int32_t DegreesAWay = WholeTurn / static_cast<int32_t>(MCMissionWords::Ways.size());

    /// <summary>
    /// The squares by the way they go. 1998's own: its editor's "Diamond" has all but the one that goes north, which its
    /// missions have.
    /// </summary>
    inline constexpr std::array<Square, MCMissionWords::Ways.size()> Squares = {{
        {{{0, -100}, {100, 0}, {100, -100}}},
        {{{71, -71}, {71, 71}, {142, 0}}},
        {{{100, 0}, {0, 100}, {100, 100}}},
        {{{71, 71}, {-71, 71}, {0, 142}}},
        {{{0, 100}, {-100, 0}, {-100, 100}}},
        {{{-71, 71}, {-71, -71}, {-142, 0}}},
        {{{-100, 0}, {0, -100}, {-100, -100}}},
        {{{-71, -71}, {71, -71}, {0, -142}}},
    }};

    /// <summary>
    /// How far a way goes along the map's columns and its rows, whose first ones are at the top of the screen; not all of a
    /// length.
    /// </summary>
    struct Step
    {
        int32_t Columns;
        int32_t Rows;
    };

    inline constexpr std::array<Step, MCMissionWords::Ways.size()> Steps = {
        {{1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}, {0, 1}}};

    constexpr bool IsWay(int32_t way)
    {
        return way >= 0 && way < static_cast<int32_t>(MCMissionWords::Ways.size());
    }

    /// <summary>The direction of a unit that faces <paramref name="way"/>, over -180 and up to 180 degrees.</summary>
    constexpr int32_t DegreesOf(int32_t way)
    {
        const int32_t degrees = way * DegreesAWay;
        return degrees > WholeTurn / 2 ? degrees - WholeTurn : degrees;
    }

    /// <summary>The way a unit with the direction <paramref name="degrees"/> faces; none for one between two of them.</summary>
    constexpr std::optional<int32_t> WayOf(int32_t degrees)
    {
        const int32_t turned = (degrees % WholeTurn + WholeTurn) % WholeTurn;
        return turned % DegreesAWay == 0 ? std::optional(turned / DegreesAWay) : std::nullopt;
    }
}

inline const MCDropZone::Square& MCDropZoneFormation::Places() const
{
    return Rest.has_value() ? *Rest : MCDropZone::Squares[static_cast<size_t>(Square)];
}
