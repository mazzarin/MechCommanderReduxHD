#pragma once

// The port's own: the folder the editor works in, and installing the Mission Editor's own files there. The original
// read the folder from the registry (HKCU\Software\FIT\Dreditor\Paths\DataPath), which its setup wrote along with the
// files. The port works in its own folder (the game folder, or the one -d/--data names) and, when the files are
// missing, copies them from an installed editor or extracts them from the Gold CD's editor setup.

#include "terrain/MCMapPictures.h"
#include <expected>
#include <string>
#include <vector>

/// <summary>
/// The files a map is made of in Data\Terrain, deleted with it (SAVE AS's and SELECT MISSION's delete). Port-only
/// (Redux HD): one list for both, with its own briefing map and minimap (MCMapPictures' files; their suffixes' literals
/// end in a null); the original's second ".log24.tga" gone.
/// </summary>
inline constexpr const char* EDITOR_MAP_FILE_EXTENSIONS[] = {".elv",
                                                             ".pre",
                                                             ".bdg",
                                                             ".gmm",
                                                             ".dat",
                                                             ".tga",
                                                             ".log24.tga",
                                                             ".log.tga",
                                                             ".obj",
                                                             ".fit",
                                                             MCMapPictures::BriefingMapSuffix.data(),
                                                             MCMapPictures::MinimapSuffix.data()};

/// <summary>
/// The game folder the editor works in, without a trailing backslash: the one <see cref="SetEditorDataPath"/> set, else
/// the exe's own folder.
/// </summary>
CString EditorDataPath();

/// <summary>Makes <paramref name="folder"/> (-d/--data on the command line) the folder the editor works in.</summary>
void SetEditorDataPath(const CString& folder);

/// <summary>
/// Port-only (Redux HD): the file a Quick Save keeps the units' orders in, for the mission whose script is
/// <paramref name="scriptName"/>: Teditor\&lt;script&gt;.quick.fit, beside the database that has the units' rows. A full
/// save's go to the file the game reads, Data\Missions\Warriors\&lt;script&gt;.fit.
/// </summary>
CString QuickOrdersPath(const CString& scriptName);

/// <summary>Whether <paramref name="folder"/> is a MechCommander Gold folder: one with SYSTEM.CFG.</summary>
bool IsGameFolder(const CString& folder);

/// <summary>The editor's files missing from <paramref name="folder"/>\Teditor.</summary>
std::vector<CString> MissingEditorFiles(const CString& folder);

/// <summary>
/// Puts the editor's files into <paramref name="folder"/> (Teditor\ and the sounds in Data\Sound\), as the original
/// setup did, from <paramref name="source"/>: an installed editor's folder (or its Teditor folder) is copied, and the
/// Gold CD (or its MCEDSETP\DISK1 folder) is extracted. Files already there are kept.
/// </summary>
std::expected<void, std::string> InstallEditorFiles(const CString& source, const CString& folder);

/// <summary>The root of the first CD-ROM drive that holds the editor's setup, or empty.</summary>
CString FindEditorSetupDisc();
