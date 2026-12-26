#pragma once

#include "GameFiles.h"

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <vector>

class EditorMap;

// Port-only (Redux HD): the map maker's own scripts, written by hand in the game's script language, which no save writes:
// their part of a mission's script, Data\Missions\NAME_OWN.abi, which the script includes, and a unit's, a file of
// Data\Missions\Warriors, which it runs in place of its orders.

/// <summary>What follows a mission's name in the file.</summary>
inline constexpr const char* OWN_SCRIPT_SUFFIX = "_OWN.abi";
/// <summary>The functions of it the script calls, when it has them: as the mission starts, and in each pass.</summary>
inline constexpr const char* OWN_START_FUNCTION = "OwnStart";
inline constexpr const char* OWN_PASS_FUNCTION = "OwnPass";

struct OwnScript
{
    /// <summary>Whether the mission has one.</summary>
    bool isThere = false;
    /// <summary>Whether it has each of the functions the script calls.</summary>
    bool starts = false;
    bool passes = false;

    bool operator==(const OwnScript&) const = default;
};

/// <summary>The path of mission <paramref name="name"/>'s, there or not.</summary>
CString ownScriptPath(const CString& name);

OwnScript ownScriptOf(const CString& name);
/// <summary>
/// The one the script of mission <paramref name="name"/> was made with at its last full save: what it includes and calls.
/// </summary>
OwnScript ownScriptIn(const CString& name);

/// <summary>
/// Gives mission <paramref name="name"/> a copy of <paramref name="from"/>'s, if that has one: a mission saved under
/// another name. Whether it may take the place of another there is the caller's to know.
/// </summary>
/// <returns>False when it couldn't be written.</returns>
bool copyOwnScript(const CString& from, const CString& name);

/// <summary>
/// The scripts units can run, as they are while it lives: each is looked for once, and the game's archives are read once,
/// for the first that isn't loose.
/// </summary>
class UnitScripts
{
public:
    /// <summary>
    /// Whether a unit can run <paramref name="script"/>: the name of a file, without its ".abl", that is in the game's
    /// folder or its archives.
    /// </summary>
    bool has(const std::string& script);

private:
    std::map<std::string, bool> _known;
    std::optional<GameFiles> _files;
};

/// <summary>
/// The scripts of <paramref name="map"/>'s units that are loose in the game's folder, by their paths in it: another list
/// once one is added, taken away or named.
/// </summary>
std::vector<std::string> looseUnitScripts(const EditorMap& map);

/// <summary>
/// Why the scripts of <paramref name="map"/>'s units can't go to another player with it, a sentence: one is neither in the
/// game's folder nor its archives, as one that came with another map. None when they can.
/// </summary>
std::optional<std::string> whyUnitScriptsStay(const EditorMap& map);

/// <summary>
/// The lines of a distribution file's list for the scripts of <paramref name="map"/>'s units that aren't the game's, and
/// what they and the map maker's own part of mission <paramref name="name"/>'s script include of such; or why they can't go
/// along, a sentence.
/// </summary>
std::expected<CString, std::string> unitScriptsToPack(const EditorMap& map, const CString& name);

/// <summary>The script a save writes for the units of mission <paramref name="name"/>, without its ".abl".</summary>
CString ordersScriptOf(const CString& name);

/// <summary>
/// Whether the unit script <paramref name="brainFile"/> is named as those a save writes, for its mission's units' orders
/// (mission/MCOrdersScript.h), and not the map maker's.
/// </summary>
bool isOrdersScript(const CString& brainFile);
