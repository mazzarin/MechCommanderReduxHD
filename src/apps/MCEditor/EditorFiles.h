#pragma once

// The port's own: the folder the editor works in, and installing the Mission Editor's own files there. The original
// read the folder from the registry (HKCU\Software\FIT\Dreditor\Paths\DataPath), which its setup wrote along with the
// files. The port works in its own folder (the game folder, or the one -d/--data names) and, when the files are
// missing, copies them from an installed editor or extracts them from the Gold CD's editor setup.

#include "terrain/MCMapPictures.h"
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

class PacketFile;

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
/// What follows a mission's name in its files in Data\Missions (its FIT, its script and the script's includes): FitAbl
/// writes them at a full save, and they're deleted with it.
/// </summary>
inline constexpr const char* EDITOR_MISSION_FILE_SUFFIXES[] = {".abl",      ".fit",     "_MP.abi", "_LOP.abi",
                                                               "_INIT.abi", "_STR.abi", "_Var.abi"};

/// <summary>
/// Port-only (Redux HD): what a file that replaces another is called until it does: a mission's text and a save game until
/// they're whole, a Quick Save's orders until the save's rows are kept. One left by a save that failed is never read, and
/// the next writes over it.
/// </summary>
inline constexpr const char* NEW_FILE_SUFFIX = ".new";

/// <summary>Port-only (Redux HD): how a save writes a file, so whether another program having it open stops it.</summary>
enum class EditorFileWrite
{
    /// <summary>Written over, another program reading or writing it or not.</summary>
    Shared,
    /// <summary>Written over, no other program having it open.</summary>
    Alone,
    /// <summary>Written beside the old one, then moved into its place.</summary>
    Replaced,
};

/// <summary>Port-only (Redux HD): a file a save writes, and how.</summary>
struct EditorSaveFile
{
    CString path;
    EditorFileWrite how = EditorFileWrite::Alone;
};

#ifndef MC_EDITOR_PORTABLE
/// <summary>Port-only (Redux HD): the game's program, beside the editor's (MCRedux.exe).</summary>
CString GameProgram();
#endif

/// <summary>
/// The game folder the editor works in, without a trailing backslash: the one <see cref="SetEditorDataPath"/> set, else
/// the exe's own folder.
/// </summary>
CString EditorDataPath();

/// <summary>
/// Port-only (Redux HD): the folder with the game's own files, as <see cref="EditorDataPath"/> gives it: that one, but
/// while a recovery copy is written or opened in a folder of its own.
/// </summary>
CString EditorGamePath();

/// <summary>
/// Makes <paramref name="folder"/> (-d/--data on the command line) the folder the editor works in; the game's own files
/// are in <paramref name="game"/>, or there when it's empty.
/// </summary>
void SetEditorDataPath(const CString& folder, const CString& game = CString());

/// <summary>
/// Port-only (Redux HD): the file a Quick Save keeps the units' orders in, for the mission whose script is
/// <paramref name="scriptName"/>: Teditor\&lt;script&gt;.quick.fit, beside the database that has the units' rows. A full
/// save's go to the file the game reads, Data\Missions\Warriors\&lt;script&gt;.fit.
/// </summary>
CString QuickOrdersPath(const CString& scriptName);

/// <summary>
/// Port-only (Redux HD): the first of <paramref name="files"/> a save couldn't write (it's read-only or hidden, or another
/// program has it open, or its folder can't be made); none: it can write them all. Nothing in them is changed: a missing
/// folder is made, and a missing file is made and gone again, so one that couldn't be deleted counts as one it couldn't
/// write.
/// </summary>
std::optional<CString> FirstUnwritable(const std::vector<EditorSaveFile>& files);

/// <summary>
/// Port-only (Redux HD): the bytes of the file at <paramref name="path"/>, or none when it can't be read whole.
/// </summary>
std::optional<std::vector<uint8_t>> FileBytes(LPCTSTR path);
/// <summary>
/// Port-only (Redux HD): writes <paramref name="bytes"/> to the file at <paramref name="path"/>, over what is there.
/// </summary>
/// <returns>Whether they were all written.</returns>
bool WriteFileBytes(LPCTSTR path, std::span<const uint8_t> bytes);
/// <summary>
/// Port-only (Redux HD): writes <paramref name="bytes"/> beside the file at <paramref name="path"/> (NEW_FILE_SUFFIX) and
/// moves them into its place, so that one that can't be written whole, as on a full disk, leaves it as it was.
/// </summary>
/// <returns>Whether it holds them.</returns>
bool ReplaceFileBytes(const CString& path, std::span<const uint8_t> bytes);
/// <summary>Port-only (Redux HD): whether the file at <paramref name="path"/> is there and can't be read.</summary>
bool isFileUnread(const CString& path);

/// <summary>Port-only (Redux HD): files as they were before a save, to be put back when it stops part way.</summary>
class FilesBefore
{
public:
    explicit FilesBefore(const std::vector<CString>& files);

    /// <summary>A file that is there and couldn't be read, which nothing could put back.</summary>
    const std::optional<CString>& unread() const { return _unread; }

    /// <summary>Puts back those that aren't as they were; one that wasn't there goes.</summary>
    /// <returns>Those that couldn't be.</returns>
    std::vector<CString> putBack() const;

private:
    std::vector<std::pair<CString, std::optional<std::vector<uint8_t>>>> _files;
    std::optional<CString> _unread;
};

/// <summary>Packet <paramref name="packet"/> of <paramref name="file"/>, unpacked; empty for one it can't read.</summary>
std::vector<uint8_t> PacketBytes(PacketFile& file, int32_t packet);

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
