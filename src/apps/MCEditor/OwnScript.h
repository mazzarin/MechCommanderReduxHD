#pragma once

#include "GameFiles.h"
#include "MapState.h"

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

class EditorMap;
struct OwnFile; // MissionForce.h

// Port-only (Redux HD): the map maker's own scripts, written by hand in the game's script language, which no save writes:
// their part of a mission's script, Data\Missions\NAME_OWN.abi, which the script includes, and a unit's, a file of
// Data\Missions\Warriors, which it runs in place of its orders.

/// <summary>What follows a mission's name in the file.</summary>
inline constexpr const char* OWN_SCRIPT_SUFFIX = "_OWN.abi";
/// <summary>
/// The functions of it the script calls, when it has them: as the mission starts, in each pass before the script's own
/// checks, and in each pass after them all.
/// </summary>
inline constexpr const char* OWN_START_FUNCTION = "OwnStart";
inline constexpr const char* OWN_PASS_FUNCTION = "OwnPass";
inline constexpr const char* OWN_LAST_FUNCTION = "OwnLast";

struct OwnScript
{
    /// <summary>Whether the mission has one.</summary>
    bool isThere = false;
    /// <summary>Whether it has each of the functions the script calls.</summary>
    bool starts = false;
    bool passes = false;
    bool endsPasses = false;
    /// <summary>Its words, in small letters: a switch or a counter of the mission's events gets no name among them.</summary>
    std::vector<std::string> words;
    /// <summary>The names it declares for the units' scripts too ("eternal"), in small letters.</summary>
    std::set<std::string> shared;

    /// <summary>Whether a mission's script includes and calls the same of both.</summary>
    bool operator==(const OwnScript& other) const
    {
        return isThere == other.isThere && starts == other.starts && passes == other.passes &&
               endsPasses == other.endsPasses;
    }
};

/// <summary>The path of mission <paramref name="name"/>'s, there or not.</summary>
CString ownScriptPath(const CString& name);

OwnScript ownScriptOf(const CString& name);
/// <summary>The one whose file's text is <paramref name="script"/>.</summary>
OwnScript ownScriptOfText(const std::string& script);
/// <summary>
/// The one the script of mission <paramref name="name"/> was made with at its last full save: what it includes and calls.
/// </summary>
OwnScript ownScriptIn(const CString& name);

/// <summary>
/// Gives mission <paramref name="name"/> the script <paramref name="script"/> of the one saved under that name
/// (MapDocument::ownScript); nothing without one. Whether it may take the place of another there is the caller's to know.
/// </summary>
/// <returns>False when it couldn't be written.</returns>
bool copyOwnScript(const std::optional<std::vector<uint8_t>>& script, const CString& name);

/// <summary>
/// Whether <paramref name="script"/> can be the name of a unit's script: plain letters, as a map package's names are
/// (MCMapPackage).
/// </summary>
bool isUnitScriptName(std::string_view script);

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
/// The map maker's own scripts of mission <paramref name="name"/>, <paramref name="map"/>'s, that are loose in the game's
/// folder, its part of the mission's script and its units', and those of <paramref name="others"/>, by their paths there in
/// small letters: another list once one is added, taken away, named or written.
/// </summary>
std::vector<OwnScriptFile> ownScriptFiles(const EditorMap& map, const CString& name,
                                          const std::set<std::string>& others);

/// <summary>
/// The scripts of <paramref name="map"/>'s units, and the files those include, that only a map in the Maps folder has:
/// whoever gets a copy of the map needs them too.
/// </summary>
std::vector<OwnFile> addedScriptsOf(const EditorMap& map);

/// <summary>
/// The words that the scripts of <paramref name="map"/>'s units, and the files those include, use and don't declare, in small
/// letters: among them the names that they have from the mission's script.
/// </summary>
std::set<std::string> namesUnitScriptsUse(const EditorMap& map);

/// <summary>Whether mission <paramref name="name"/>, <paramref name="map"/>'s, runs a script of the map maker's own.</summary>
bool hasOwnScripts(const EditorMap& map, const CString& name);

/// <summary>
/// The lines of a distribution file's list for the scripts of <paramref name="map"/>'s units that aren't the game's, and
/// what they and the map maker's own part of mission <paramref name="name"/>'s script include of such; or why they can't go
/// along, a sentence.
/// </summary>
std::expected<CString, std::string> unitScriptsToPack(const EditorMap& map, const CString& name);

/// <summary>The script a save writes for the units of mission <paramref name="name"/>, without its ".abl".</summary>
CString ordersScriptOf(const CString& name);
/// <summary>What a save adds to the name of an orders' script that it keeps (EditorMap::unreadOrdersScripts).</summary>
inline constexpr const char* KEPT_ORDERS_SUFFIX = ".bak";

/// <summary>
/// Whether the unit script <paramref name="brainFile"/> is named as those a save writes, for its mission's units' orders
/// (mission/MCOrdersScript.h), and not the map maker's.
/// </summary>
bool isOrdersScript(const CString& brainFile);
