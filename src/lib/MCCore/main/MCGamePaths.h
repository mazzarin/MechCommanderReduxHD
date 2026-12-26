#pragma once

#include <string>
#include <string_view>

// The game's data folders, relative to the install (backslashes, ending in one). The start-up sets defaults
// (MCGuiStartup) and system.cfg overrides them (ReadSystemConfig). The original held them as 80-byte buffers in
// logistics\logmain.cpp, logistics\logbri.cpp, mission\mission.cpp, mission\scenario.cpp and object\objtype.cpp.

/// <summary>The logistics and menu art (<c>data\art\</c>), prefixed to every image name.</summary>
extern std::string ArtPath;
/// <summary>Sounds on the CD.</summary>
extern std::string CDsoundPath;
/// <summary>The in-mission interface art.</summary>
extern std::string InterfacePath;
/// <summary>The save games.</summary>
extern std::string SavePath;
/// <summary>Sprites on the CD.</summary>
extern std::string CDspritePath;
/// <summary>The terrain (mission) files.</summary>
extern std::string TerrainPath;
/// <summary>The pilot profiles.</summary>
extern std::string WarriorPath;
/// <summary>The sprites.</summary>
extern std::string SpritePath;
/// <summary>The object profiles.</summary>
extern std::string ProfilePath;
/// <summary>The fonts.</summary>
extern std::string FontPath;
/// <summary>The DirectX redistributable (kept for the settings; unused by the port).</summary>
extern std::string DirectXPath;
/// <summary>The sounds.</summary>
extern std::string SoundPath;
/// <summary>The shapes (hot spot files).</summary>
extern std::string ShapesPath;
/// <summary>The object files (<c>data\objects\</c>).</summary>
extern std::string ObjectPath;
/// <summary>The mission, scenario and ABL script files (<c>data\missions\</c>).</summary>
extern std::string MissionPath;
/// <summary>The Smacker movies (<c>data\movies\</c>).</summary>
extern std::string CDmoviePath;
/// <summary>The pilots' radio videos (<c>data\movies\</c>).</summary>
extern std::string MoviePath;
/// <summary>
/// Where a saved game's copies of the scenario, warrior and object profile FITs are unpacked: this process's own
/// folder under the save path (<c>temp\&lt;pid&gt;\</c>), made when SYSTEM.CFG is read. The scenario falls back on it
/// when a file isn't in its usual folder.
/// </summary>
extern std::string SaveTempPath;

// What a launch writes in SaveTempPath, for its mission to load. The load looks in the files' usual folders first, so a
// map's file of one of these names there would be played in place of it in every mission.

/// <summary>The mission's start: its own file with the player's units added (MCMission::PrepareStart).</summary>
inline constexpr std::string_view MissionStartFile = "bridge";
/// <summary>What the player's units' profiles are called before their number ("mech0000"); a match's, "part12".</summary>
inline constexpr std::string_view LaunchedUnitFile = "mech";
inline constexpr std::string_view LaunchedMatchUnitFile = "part";
/// <summary>What their pilots' are called before theirs ("warr0000").</summary>
inline constexpr std::string_view LaunchedPilotFile = "warr";
/// <summary>
/// What a match's start's own brain parameter file is called after it, its computer units' orders, as the map editor names
/// a mission's (<c>&lt;mission&gt;Params</c>).
/// </summary>
inline constexpr std::string_view StartOrdersSuffix = "Params";

/// <summary>
/// What a campaign's state for each mission is called before its number ("start1" for the second), in the save folder,
/// where a mission's results go by its own name.
/// </summary>
inline constexpr std::string_view CampaignStateFile = "start";

/// <summary>Whether <paramref name="name"/>, in lower case, is one of those: a mission called so would write over it.</summary>
inline bool IsCampaignStateFile(std::string_view name)
{
    return name.starts_with(CampaignStateFile) && name.size() > CampaignStateFile.size() &&
           name.find_first_not_of("0123456789", CampaignStateFile.size()) == std::string_view::npos;
}
