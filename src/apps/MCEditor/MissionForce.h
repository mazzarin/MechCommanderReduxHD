#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mission/MCMissionSource.h"
#include "mission/MCUnitEquipment.h"
#include "network/MCMapUnits.h"

class EditorMap;
class MissionStock;
class MoverObject;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the equipment of a map's units, and what a solo mission's
// player starts with and can buy (mission/MCMissionForce.h), by the names its text has: whether the game has them, and
// the files a save writes for them. A unit with equipment of its own has a profile of the mission's own, which its part
// names in place of 1998's; the starting force is in the mission's save game, and so is its shop.

/// <summary>What's wrong with a mission's force, shop or units' equipment.</summary>
struct ForceMistake
{
    /// <summary>Where, by the names down from the top of its text (MCMissionReading::Places).</summary>
    std::string path;
    std::string what;
};

/// <summary>
/// What <paramref name="mission"/>'s force, shop and units' equipment name that the game hasn't, or a unit can't have; a
/// unit on the map of a type there isn't is left out.
/// </summary>
std::vector<ForceMistake> mistakesInForces(const MCMissionSource& mission);

/// <summary>
/// The force group and place that a save gives each of <paramref name="map"/>'s units, in their order (MCGroupUnits), as the
/// mission numbers them; a group of -1 for one that no group has room for.
/// </summary>
std::vector<MCUnitPlace> forceGroupsOf(EditorMap& map);

/// <summary>
/// A unit of <paramref name="type"/> ("Mad Cat A") with <paramref name="equipment"/>, as a box that asks for it checks it;
/// none for a type there isn't.
/// </summary>
std::optional<MCEquippedUnit> equipUnit(MissionStock& stock, std::string_view type,
                                        const std::vector<MCNamedCount>& equipment);
/// <summary>What a unit of <paramref name="type"/> has as it comes; nothing for a type there isn't.</summary>
std::vector<MCNamedCount> equipmentOfType(MissionStock& stock, std::string_view type);

/// <summary>A file of a mission's own that a save writes.</summary>
struct OwnFile
{
    CString path;
    std::string text;
};

/// <summary>
/// What a save of mission <paramref name="name"/> that writes <paramref name="files"/> says when one would go over a file
/// made by hand, which hasn't the line a save puts in its own, or is another mission's, whose saves take it away; empty when
/// none would.
/// </summary>
CString ownFilesRefusal(const std::vector<OwnFile>& files, const CString& name);

/// <summary>
/// What a save of <paramref name="map"/> as the mission <paramref name="name"/> says when it can't be made: what
/// <see cref="mistakesInForces"/> or a unit without a place stops, then its <see cref="ownFilesRefusal"/>; empty when it can.
/// </summary>
CString missionRefusal(EditorMap& map, const CString& name);

/// <summary>Profiles of a mission's own, each once however many units have it.</summary>
struct OwnProfiles
{
    std::vector<OwnFile> files;
    /// <summary>The profile of each unit that has one of its own, by its name.</summary>
    std::map<const MoverObject*, std::string> ofUnits;

    /// <summary>That of <paramref name="unit"/>; empty for its variant's.</summary>
    std::string of(const MoverObject* unit) const
    {
        const auto found = ofUnits.find(unit);
        return found != ofUnits.end() ? found->second : std::string();
    }
};

/// <summary>
/// The profiles of the units of <paramref name="map"/>, the mission <paramref name="name"/>'s, and the units' and pilots'
/// files they name that only an added map has: a copy of that map needs them where the map isn't.
/// </summary>
OwnProfiles unitProfilesOf(const EditorMap& map, const CString& name);

/// <summary>
/// The pilot's file of each unit of <paramref name="map"/> as its mission has them (EditorMap::unitsAsWritten); empty for
/// its skill's. A 'Mech that joins the player has one of the player's (MissionStock::isPlayersPilot): with none given, one
/// of its pilot's skill that neither the player's force nor another of those has.
/// </summary>
std::vector<std::string> pilotFilesOf(const EditorMap& map);
/// <summary>The same of the numbers of the game's types whose bodies they have; 0 for their own types'.</summary>
std::vector<int32_t> bodiesOf(const EditorMap& map);

/// <summary>
/// The units' and pilots' files that <paramref name="map"/> names and only an added map has, which a copy of its mission's
/// text needs.
/// </summary>
std::vector<OwnFile> addedFilesOf(const EditorMap& map);

/// <summary>A unit as a profile of a mission's own says it.</summary>
struct UnitOfProfile
{
    /// <summary>Its variant's profile, "PM207100".</summary>
    std::string stock;
    std::vector<MCNamedCount> equipment;
};

/// <summary>
/// The unit a save wrote the text <paramref name="profile"/> for (<see cref="unitProfilesOf"/>); none for a file no save
/// writes.
/// </summary>
std::optional<UnitOfProfile> unitOfProfile(MissionStock& stock, std::string_view profile);

/// <summary>A solo mission's force and shop in the game's files.</summary>
struct SoloStartFiles
{
    /// <summary>The start file's text, <paramref name="start"/> with the force in it.</summary>
    std::string start;
    /// <summary>The force's own profiles, and the mission's purchase file when its shop isn't one of 1998's.</summary>
    std::vector<OwnFile> files;
    /// <summary>The purchase file its save game takes: one of 1998's or its own.</summary>
    CString shopPath;
};

/// <summary>
/// The files of <paramref name="force"/> and <paramref name="shop"/> for the solo mission <paramref name="name"/>, whose
/// start file's text is <paramref name="start"/>; <paramref name="base"/> is its technology base's shop.
/// </summary>
SoloStartFiles soloStartFilesOf(const MCMissionForce& force, const MCMissionShop& shop, const CString& name,
                                std::string_view start, MCShopStart base);

/// <summary>What of a saved game a mission's text has no names for: how many things, and the first's file.</summary>
struct UnnamedThings
{
    int32_t count = 0;
    std::string first;

    void add(std::string_view file, int32_t copies = 1)
    {
        first = count == 0 ? std::string(file) : first;
        count += copies;
    }
};

/// <summary>
/// The units that a saved game has as they were when it was saved, by the names of their blocks ("Vehicle0"): each one's
/// text is a packet of the save.
/// </summary>
using SavedUnits = std::map<std::string, std::string>;

/// <summary>A solo mission's force and shop by the names its text has.</summary>
struct SoloStart
{
    MCMissionForce force;
    MCMissionShop shop;
    /// <summary>The technology base, whose shop the mission's is the nearest to.</summary>
    MCShopStart base = MCShopStart::InnerSphere;
    UnnamedThings notInForce;
    /// <summary>The units of the force that were damaged, or a saved game's: they are standard ones of their types here.</summary>
    UnnamedThings notStandard;
    UnnamedThings notInShop;
};

/// <summary>
/// What a solo mission's saved game starts its player with, <paramref name="start"/>, and what it sells,
/// <paramref name="purchases"/>: the other way of <see cref="soloStartFilesOf"/>. <paramref name="base"/> is the shop to
/// start from where another is no nearer. Of the <paramref name="saved"/> units the force has the types.
/// </summary>
SoloStart soloStartOf(MissionStock& stock, std::string_view start, std::string_view purchases, MCShopStart base,
                      const SavedUnits& saved = {});

/// <summary>
/// The profiles of the mission <paramref name="name"/>'s own, and the units' and pilots' files its units name that the
/// game's archives haven't, a line each as a FastFile's list names them: a player it's shared with needs them, and a match
/// compares them.
/// </summary>
CString ownProfilesToPack(const EditorMap& map, const CString& name);

/// <summary>Writes <paramref name="files"/>; throws, naming it, on one it can't write.</summary>
void writeOwnFiles(const std::vector<OwnFile>& files);

/// <summary>
/// The files in the game's folder that a save wrote for the mission <paramref name="name"/> alone: its units' profiles and
/// its purchase file, by the line that tells them from a map maker's. One that can't be read may be, and is among them.
/// </summary>
std::vector<CString> ownFilesThere(const CString& name);

/// <summary>
/// Deletes the profiles of the mission <paramref name="name"/>'s own that aren't one of <paramref name="kept"/>, and its
/// purchase file unless that is: those of a save before.
/// </summary>
void deleteOwnFiles(const CString& name, const std::vector<OwnFile>& kept);
