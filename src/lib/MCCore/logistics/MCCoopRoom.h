#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): a co-op room's packet. A room plays what
// its room packet (data/savegame/NAME.mpk) names; a co-op room's names a campaign mission, needs co-op of every game
// (MCCoopNeeds), and starts the players' logistics as 1998's Arena packet does. Each game writes it from its own data,
// byte for byte the same (the mission named in lower case, however the campaign spells it), in its save folder: the host
// as it picks the mission, a guest when asked about one it lacks.
// The room's data check then covers the mission's file and script as a match map's (MCMissionDataHash). CHOOSE MAP
// doesn't list it.
// A fan campaign's packet names its package too (logistics/MCCoopPackages.h), in its name ("COOP_MIS0101(dh42-1a2b3c4d)":
// the package's id and the host's key of its files) and its facts (this game's own key, so another version's packet is
// another file), and needs co-op with packages of every game. Asked about one, a game lays that package over its data
// first; asked about any other map, takes it off.
#include "logistics/MCCoopPackages.h"

#include <optional>
#include <string>
#include <string_view>

namespace MCCoopRoom
{
    /// <summary>The start of a co-op room packet's name, before its mission's ("COOP_MIS0101").</summary>
    inline constexpr std::string_view PacketPrefix = "COOP_";

    /// <summary>The 1998 room packet a co-op room's is made from: its logistics' start (the match shop, no units).</summary>
    inline constexpr std::string_view TemplatePacket = "ARENA";

    /// <summary>What a co-op room packet's name names: its campaign mission, and the fan campaign's package it's of.</summary>
    struct MCNamed
    {
        /// <summary>The mission, in lower case.</summary>
        std::string Mission;
        /// <summary>The package as the packet's writer has it; none: 1998's campaigns'.</summary>
        std::optional<MCCoopPackage> Package;

        bool operator==(const MCNamed&) const = default;
    };

    /// <summary>
    /// The name (no folder or extension) of the co-op room packet of campaign mission <paramref name="mission"/>, of
    /// package <paramref name="package"/>'s campaign (none: 1998's).
    /// </summary>
    std::string PacketName(std::string_view mission, const std::optional<MCCoopPackage>& package = std::nullopt);

    /// <summary>
    /// What co-op room packet <paramref name="packet"/> (its name, or its file's path) names; none for a name that isn't a
    /// co-op packet's.
    /// </summary>
    std::optional<MCNamed> Named(std::string_view packet);

    /// <summary>
    /// The campaign mission co-op room packet <paramref name="packet"/> (its name, or its file's path) plays; none for a
    /// name that isn't a co-op packet's.
    /// </summary>
    std::optional<std::string> MissionOf(std::string_view packet);

    /// <summary>
    /// The text of the co-op room packet of <paramref name="mission"/> (packet 0, from FITini to FITend): the template's,
    /// its [Multiplayer] block naming the mission, its map and what it needs; none when the template or the mission
    /// can't be read.
    /// </summary>
    std::optional<std::string> PacketText(std::string_view mission);

    /// <summary>
    /// Writes the co-op room packet of <paramref name="mission"/>, of the campaign data in play (the package laid, or
    /// 1998's), in the save folder, unless it is there as it would be written: its name (<see cref="PacketName"/>); none
    /// when it isn't there.
    /// </summary>
    std::optional<std::string> Write(std::string_view mission);

    /// <summary>
    /// For a guest asked about the room packet <paramref name="fileName"/> (a path, as the host sends it): its data made
    /// the packet's (a fan campaign's package laid over them, or taken off for any other), and a co-op room's written here
    /// unless it is there as this build writes it (one another build left is written again), so its data check finds the
    /// host's; anything else left alone.
    /// </summary>
    /// <returns>For a fan campaign's packet this game can't play as its host does (its package not here, being changed, or
    /// another version's): a sentence for the player saying what to do (MCCoopPackages::Lacking). None otherwise.</returns>
    std::optional<std::string> Provide(std::string_view fileName);
}
