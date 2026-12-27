#pragma once

// Port-only (Redux HD): whether a mission's scripts let it start. A mistake in one ends the game as the mission loads,
// as in MCX.EXE (MCAblRuntime::PreProcess), so SOLO MISSIONS, a match's room and the map editor look first, with the
// load's own compiler and registry (abl/MCAblModuleRegistry.h) over the same files: they refuse what the load would stop
// at, and nothing else. Plain C++, with nothing of the game: the map editor builds it too (MCEditor.vcxproj).

#include "abl/MCAblScanner.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A mission's file (.fit) as its scripts are looked up in it: each entry by its block and name, as the load reads it.</summary>
struct MCMissionEntries
{
    std::function<std::optional<std::string>(std::string_view block, std::string_view name)> Text;
    std::function<std::optional<uint32_t>(std::string_view block, std::string_view name)> Number;
    std::function<bool(std::string_view block, std::string_view name)> Flag;
    std::function<bool(std::string_view block)> HasBlock;
};

/// <summary>The folders a mission's scripts are in, each ending in a backslash (MissionPath and WarriorPath).</summary>
struct MCScriptFolders
{
    std::string Mission;
    std::string Units;
};

/// <summary>How a mission starts, which settles whose scripts it loads and in what order.</summary>
enum class MCMissionStart
{
    /// <summary>A solo or a campaign mission, in co-op too (MCLogistics::WriteStartFile).</summary>
    Mission,
    /// <summary>A match on a map without computer units (MCLogistics::PrepareMultiplayerScenario).</summary>
    Match,
    /// <summary>A match on a map with them (MCMatchFeature::ComputerUnits).</summary>
    MatchWithUnits,
};

/// <summary>The script files a mission loads, by their paths in the game's folder.</summary>
struct MCMissionScripts
{
    /// <summary>Its libraries (.abx), in order: they come first.</summary>
    std::vector<std::string> Libraries;
    /// <summary>Its own script (.abl); empty when it names none.</summary>
    std::string Mission;
    /// <summary>The players' units' and its own units' (.abl), each once. The load plays on without one that isn't there.</summary>
    std::vector<std::string> Units;
};

/// <summary>The names of <paramref name="mission"/>'s script libraries, as its file lists them: Library0, Library1, ...</summary>
std::vector<std::string> MCLibrariesOf(const MCMissionEntries& mission);

/// <summary>
/// The scripts <paramref name="mission"/> loads as it starts as <paramref name="start"/>, in the load's order: a script may
/// use what one before it declares (its eternal variables). The stand-ins for the player's force (PlayerPart) load none:
/// the players' units take their place, with the players' script.
/// </summary>
MCMissionScripts MCMissionScriptsOf(const MCMissionEntries& mission, const MCScriptFolders& folders,
                                    MCMissionStart start);

/// <summary>Why a mission's scripts end the game as it loads.</summary>
struct MCScriptFault
{
    /// <summary>The script at fault, or the file it includes, without its folder ("relief.abl"); empty: the mission names none.</summary>
    std::string File;
    /// <summary>The line of the mistake; 0 for a file that isn't there.</summary>
    int32_t Line = 0;
    /// <summary>The mistake, in the compiler's words ("undefined identifier").</summary>
    std::string Mistake;

    bool operator==(const MCScriptFault&) const = default;
};

/// <summary>
/// The first of <paramref name="scripts"/>, read by <paramref name="read"/>, that ends the game as the mission loads;
/// none when they let it start. Where the players' script and one of the map's can't both be there (two modules by one
/// name), it's the map's. It changes nothing of a mission being played.
/// </summary>
std::optional<MCScriptFault> MCScriptFaultOf(const MCMissionScripts& scripts, const MCAblSourceReader& read);

/// <summary>
/// <paramref name="fault"/> in a sentence after "Its script", "This map's script" or "The script" (<paramref name="whose"/>):
/// "Its script relief.abl has a mistake on line 9: undefined identifier."
/// </summary>
std::string MCScriptFaultText(std::string_view whose, const MCScriptFault& fault);
