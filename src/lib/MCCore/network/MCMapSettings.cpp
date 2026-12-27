#include "stdafx.h"
#include "network/MCMapSettings.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "main/MCGamePaths.h"
#include "mission/MCScriptCheck.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapPacket.h"
#include "network/MCMapUnits.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "object/MCObjectBlockManager.h"
#include "sprite/MCSceneLights.h"
#include "sprite/MCWeather.h"

#include <cstring>
#include <format>
#include <map>

namespace
{
    /// <summary>The mission's block of its objectives, and its time limit's key there (MCScenario::LoadObjectives').</summary>
    constexpr std::string_view ObjectivesBlock = "Objectives";
    constexpr std::string_view TimeLeftKey = "TimeLeft";
    /// <summary>A time limit as the room and CHOOSE MAP write it ("15:00").</summary>
    constexpr std::string_view TimeFormat = "{}:{:02}";
    constexpr uint32_t SecondsAMinute = 60;
    /// <summary>What a mistake in a map's scripts is said of (MCScriptFaultText).</summary>
    constexpr std::string_view MapsScript = "This map's script";
    /// <summary>
    /// The mission's parts' block and keys, its warriors' block and its brain parameter file's key there
    /// (MCReadComputerUnits'), and a pilot's section in that file (MCReadBrainParameters').
    /// </summary>
    constexpr std::string_view PartsBlock = "Parts";
    constexpr std::string_view NumPartsKey = "NumParts";
    constexpr std::string_view PartBlockFormat = "Part{}";
    constexpr std::string_view PlayerPartKey = "PlayerPart";
    constexpr std::string_view PilotKey = "Pilot";
    constexpr std::string_view WarriorsBlock = "Warriors";
    constexpr std::string_view BrainParameterFileKey = "BrainParameterFile";
    constexpr std::string_view WarriorSectionFormat = "Warrior{}";
    constexpr std::string_view FitExtension = ".fit";
    /// <summary>
    /// The mission's blocks and keys of its map and its object types' file, those files' extensions, and a type's class
    /// there (MCObjectTypeManager::LoadType's), a turret's.
    /// </summary>
    constexpr std::string_view TerrainBlock = "TerrainSystem";
    constexpr std::string_view TerrainKey = "TerrainFileName";
    constexpr std::string_view ObjectsBlock = "ObjectSystem";
    constexpr std::string_view ObjectsKey = "ObjectFileName";
    constexpr std::string_view MapObjectsExtension = ".obj";
    constexpr std::string_view TypesExtension = ".pak";
    constexpr std::string_view ClassBlock = "ObjectClass";
    constexpr std::string_view ClassKey = "ObjectTypeNum";
    constexpr int32_t TurretClass = 0x15;

    /// <summary>The text of <paramref name="mission"/>'s <paramref name="key"/> in <paramref name="block"/>; empty without one.</summary>
    std::string TextIn(MCFitIniFile& mission, std::string_view block, std::string_view key)
    {
        return mission.SeekBlock(block) == 0 ? mission.Read<std::string>(key).value_or("") : std::string();
    }

    /// <summary>How many objects of each type the map file <paramref name="path"/> places (MCObjectBlockManager's).</summary>
    std::map<int16_t, int32_t> ObjectsPlaced(const std::string& path)
    {
        std::map<int16_t, int32_t> placed;
        MCPacketFile blocks;

        if (blocks.Open(path) != 0)
        {
            return placed;
        }

        for (int32_t block = 0; block < blocks.GetNumPackets(); block++)
        {
            if (blocks.SeekPacket(block) != 0)
            {
                continue;
            }

            std::vector<uint8_t> packet(static_cast<size_t>(blocks.GetPacketSize()));
            blocks.ReadPacket(block, packet);

            for (size_t offset = 0; offset + sizeof(MCObjData) <= packet.size(); offset += sizeof(MCObjData))
            {
                MCObjData record;
                std::memcpy(&record, packet.data() + offset, sizeof(MCObjData));

                if (!MCIsPassedOverOnMap(record.ObjTypeNum))
                {
                    placed[record.ObjTypeNum]++;
                }
            }
        }

        return placed;
    }

    /// <summary>Whether type <paramref name="type"/> of the object types' file <paramref name="types"/> is a turret's.</summary>
    bool IsTurretType(MCPacketFile& types, int16_t type)
    {
        MCFitIniFile file;
        return type > 0 && types.SeekPacket(type) == 0 &&
               file.Open(types, static_cast<uint32_t>(types.GetPacketSize())) == 0 && file.SeekBlock(ClassBlock) == 0 &&
               file.Read<int32_t>(ClassKey).value_or(-1) == TurretClass;
    }

    /// <summary>Opens <paramref name="path"/> into <paramref name="file"/> as <paramref name="open"/> does (none: MCFile::Open).</summary>
    int32_t OpenBy(const MCMissionFileOpener& open, MCFitIniFile& file, const std::string& path)
    {
        return open ? open(file, path) : file.Open(path);
    }
}

MCMapOptions MCReadMapOptions(MCFitIniFile& facts, std::string_view map)
{
    MCMapOptions options;

    if (facts.SeekBlock(MCMapOptionsBlock) != 0)
    {
        return options;
    }

    // Each key read as its launcher flag's word is: into options of their own, then only the rows the map starts kept.
    MCMatchOptions read;

    for (const MCMapOptionKey& key : MCMapOptionKeys)
    {
        const MCFitResult<std::string> value = facts.Read<std::string>(key.Key);

        if (!value.has_value())
        {
            continue;
        }

        if (!MPReadMatchOption(key.Flag, *value, read))
        {
            SDL_Log("Map %.*s: its [%.*s] %.*s \"%s\" isn't one of the row's values; the row starts at the host's",
                    static_cast<int>(map.size()), map.data(), static_cast<int>(MCMapOptionsBlock.size()),
                    MCMapOptionsBlock.data(), static_cast<int>(key.Key.size()), key.Key.data(), value->c_str());
            continue;
        }

        options.Set |= MPMatchOptionRules(key.Flag);
    }

    options.Rules = read.Rules.value_or(0) & options.Set;

    if (options.Set != 0)
    {
        SDL_Log("Map %.*s starts MATCH OPTIONS' rows %s at %s", static_cast<int>(map.size()), map.data(),
                MCRulesText(options.Set).c_str(), MCRulesText(options.Rules).c_str());
    }

    return options;
}

bool MCMissionHasUnitOrders(MCFitIniFile& mission, const MCMissionFileOpener& open)
{
    if (mission.SeekBlock(WarriorsBlock) != 0)
    {
        return false;
    }

    const MCFitResult<std::string> fileName = mission.Read<std::string>(BrainParameterFileKey);

    if (!fileName.has_value() || fileName->empty() || mission.SeekBlock(PartsBlock) != 0)
    {
        return false;
    }

    const MCFitResult<uint32_t> numParts = mission.Read<uint32_t>(NumPartsKey);

    if (!numParts.has_value())
    {
        return false;
    }

    // The computer units' pilots: every part's but the player's stand-ins (MCReadComputerUnits'). Up to the first part
    // the mission lacks, where that read stops (fatal there), so a NumParts past its blocks (a damaged map's 4294967295)
    // never holds the room.
    std::set<uint32_t> pilots;

    for (uint32_t number = 1; number <= *numParts; number++)
    {
        if (mission.SeekBlock(std::format(PartBlockFormat, number)) != 0)
        {
            break;
        }

        if (mission.Read<bool>(PlayerPartKey).value_or(false))
        {
            continue;
        }

        if (const MCFitResult<uint32_t> pilot = mission.Read<uint32_t>(PilotKey); pilot.has_value())
        {
            pilots.insert(*pilot);
        }
    }

    if (pilots.empty())
    {
        return false;
    }

    MCFitIniFile parameters;

    if (OpenBy(open, parameters, GamePath(WarriorPath, *fileName, FitExtension)) != 0)
    {
        return false;
    }

    const bool any =
        std::ranges::any_of(pilots, [&parameters](uint32_t pilot)
                            { return parameters.SeekBlock(std::format(WarriorSectionFormat, pilot)) == 0; });
    parameters.Close();
    return any;
}

int32_t MCTurretsOnMap(MCFitIniFile& mission)
{
    const std::string map = TextIn(mission, TerrainBlock, TerrainKey);
    const std::string typesFile = TextIn(mission, ObjectsBlock, ObjectsKey);

    if (map.empty() || typesFile.empty())
    {
        return 0;
    }

    const std::map<int16_t, int32_t> placed = ObjectsPlaced(GamePath(TerrainPath, map, MapObjectsExtension));
    MCPacketFile types;

    if (placed.empty() || types.Open(GamePath(ObjectPath, typesFile, TypesExtension)) != 0)
    {
        return 0;
    }

    int32_t turrets = 0;

    for (const auto& [type, count] : placed)
    {
        turrets += IsTurretType(types, type) ? count : 0;
    }

    return turrets;
}

MCMissionSettings MCMissionSettingsOf(MCFitIniFile& mission, const MCMissionFileOpener& open)
{
    MCMissionSettings own{.Weather = MCWeather::Read(mission),
                          .TimeOfDay = MCSceneLights::ReadTimeOfDay(mission),
                          .UnitOrders = MCMissionHasUnitOrders(mission, open)};

    // As the battle reads it: a limit only above none (MCScenario's warnings and HbGetTimeLeft).
    if (mission.SeekBlock(ObjectivesBlock) == 0)
    {
        if (const MCFitResult<int32_t> seconds = mission.Read<int32_t>(TimeLeftKey);
            seconds.has_value() && *seconds > 0)
        {
            own.Seconds = static_cast<uint32_t>(*seconds);
        }
    }

    return own;
}

std::optional<MCMissionSettings> MCReadMissionSettings(std::string_view mission, const MCMissionFileOpener& open)
{
    MCFitIniFile file;
    const std::string path = GamePath(MissionPath, mission, FitExtension);

    if (mission.empty() || OpenBy(open, file, path) != 0)
    {
        SDL_Log("Map settings: the mission %s can't be read; its room packet's time limit is shown", path.c_str());
        return std::nullopt;
    }

    MCMissionSettings own = MCMissionSettingsOf(file, open);
    file.Close();
    return own;
}

std::optional<MCScriptFault> MCMapScriptFault(std::string_view mission, uint32_t needs)
{
    // A co-op room's mission starts as single player's.
    return MCCheckMissionScripts(mission, (needs & MCMatchFeature::Coop) != 0 ? MCMissionStart::Mission
                                          : (needs & MCMatchFeature::ComputerUnits) != 0
                                              ? MCMissionStart::MatchWithUnits
                                              : MCMissionStart::Match);
}

std::string MCMapScriptFaultText(const MCScriptFault& fault)
{
    return MCScriptFaultText(MapsScript, fault);
}

uint32_t MCNeedsOf(const MCMissionSettings& own, uint32_t packetNeeds)
{
    // Port-only (Redux HD): orders matter only where the match carries the map's units; a co-op room's mission plays as
    // single player's, with its orders, on every build that has co-op.
    const bool ordered = own.UnitOrders && (packetNeeds & MCMatchFeature::ComputerUnits) != 0 &&
                         (packetNeeds & MCMatchFeature::Coop) == 0;
    return MCEnvironmentNeeds(own.Weather == MCWeatherKind::Clear, own.TimeOfDay == MCTimeOfDay::Night) |
           (ordered ? MCMatchFeature::UnitOrders : 0);
}

uint32_t MCTurretNeedsOf(std::string_view mission, uint32_t packetNeeds)
{
    MCFitIniFile file;

    if ((packetNeeds & MCMatchFeature::ManyTurrets) != 0 || mission.empty() ||
        file.Open(GamePath(MissionPath, mission, FitExtension)) != 0)
    {
        return 0;
    }

    const int32_t turrets = MCTurretsOnMap(file);
    file.Close();
    return turrets > MCMapLimit::Turrets1998 ? MCMatchFeature::ManyTurrets : 0;
}

MCMatchOptions MCMapOptionsOver(const MCMatchOptions& own, const MCMapOptions& map, uint32_t keep)
{
    const uint32_t set = map.Set & ~keep;

    if (set == 0)
    {
        return own;
    }

    MCMatchOptions over = own;
    over.Rules = (MCWantedRules(own.Rules) & ~set) | (map.Rules & set);
    return over;
}

std::string MCTimeLimitText(std::optional<uint32_t> seconds)
{
    return seconds.has_value() && *seconds > 0
               ? std::format(TimeFormat, *seconds / SecondsAMinute, *seconds % SecondsAMinute)
               : std::string();
}
