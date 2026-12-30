#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "GameFiles.h"
#include "logistics/MCRefitRules.h"
#include "mission/MCMissionForce.h"

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mission-files.md): what the game has to equip a unit with, or to give or sell
/// a solo mission's player: its parts, its units' files, 1998's two shops and the pilots they have. Each is read, from the
/// folder of the game's own files, when it's first asked for.
/// </summary>
class MissionStock
{
public:
    /// <summary>A pilot by the callsign the game shows.</summary>
    struct Pilot
    {
        std::string callsign;
        std::string profile;
        /// <summary>From 0, a green one's.</summary>
        int32_t rank = 0;
    };

    MissionStock();

    /// <summary>The master component table; empty when it can't be read.</summary>
    MCRefitRules::MCComponents parts();
    /// <summary>The names of the weapons, sensors, ECM and probes a unit, a force or a shop can have.</summary>
    std::vector<std::string> partNames();
    /// <summary>The text of the unit's file <paramref name="name"/> ("PM207100"); none when there isn't one.</summary>
    std::optional<std::string> profile(std::string_view name) const;
    bool hasProfile(std::string_view name) const;
    /// <summary>Whether the game's type <paramref name="number"/> is a 'Mech, or a vehicle; none for anything else.</summary>
    std::optional<bool> isMechBody(int32_t number) const;
    /// <summary>Whether the game has the pilot's file <paramref name="name"/> ("PMW00057").</summary>
    bool hasPilot(std::string_view name) const;
    /// <summary>
    /// Whether the pilot <paramref name="name"/> can be one of the player's, who have a callsign and a picture: the game
    /// stops as a mission starts with another in a 'Mech that joins the player.
    /// </summary>
    bool isPlayersPilot(std::string_view name) const;
    /// <summary>
    /// The text of a unit's file, or a pilot's, that only a map in the Maps folder has: whoever gets a copy of the map
    /// needs the file too. None for one the game's folder or its archives have.
    /// </summary>
    std::optional<std::string> addedProfile(std::string_view name) const;
    std::optional<std::string> addedPilot(std::string_view name) const;
    /// <summary>Whether a unit's file, or a pilot's, is loose in the game's folder, and in none of its archives.</summary>
    bool isLooseProfile(std::string_view name) const;
    bool isLoosePilot(std::string_view name) const;
    /// <summary>
    /// The pilots 1998's shops sell. The game has other files of some of them, with other skills, and its enemies' pilots,
    /// which have no names of their own.
    /// </summary>
    const std::vector<Pilot>& pilots();
    /// <summary>
    /// The profile of the pilot <paramref name="callsign"/>, in any case. One of the player's who isn't among
    /// <see cref="pilots"/> has the name of its file in the game's archives, "PMW00086". Else what's wrong with the name.
    /// </summary>
    std::expected<std::string, std::string> pilotNamed(std::string_view callsign);
    /// <summary>The shop a mission's own starts from; an empty one for <see cref="MCShopStart::Nothing"/>.</summary>
    MCShopFile shop(MCShopStart start) const;
    /// <summary>The purchase file of a shop of 1998's: Teditor\issolo.pur or clansolo.pur.</summary>
    static CString shopPath(MCShopStart start);

    /// <summary>
    /// The names, in lower case, of the units' files in the folder the editor works in that aren't in an archive.
    /// </summary>
    static std::vector<std::string> looseProfiles();

private:
    std::optional<std::string> read(std::string_view gamePath) const;
    bool has(const std::string& path) const;
    std::optional<std::string> added(const std::string& path) const;

    GameFiles _files;
    std::optional<std::vector<MCMasterComponent>> _parts;
    std::optional<std::vector<Pilot>> _pilots;
};
