#pragma once

// The pieces of File > Write Distribution File (.dpk): a mission's files copied under a temporary name, its scripts
// rewritten to include the copies, and the FastFile packer that makes the .dpk (0x00429460, 0x00429530 and the game
// tools' makefst at 0x0047e1f0). Their source file names weren't kept; the names are the port's.

#include <span>

class CStringArray;

/// <summary>
/// Copies <paramref name="folder"/><paramref name="name"/><paramref name="extension"/> to
/// <paramref name="folder"/><paramref name="copyName"/><paramref name="extension"/>, over any file there.
/// </summary>
/// <returns>Whether it copied.</returns>
/// <remarks>0x00429460.</remarks>
bool copyMissionFile(const CString& name, const CString& copyName, const char* folder, const char* extension);

/// <summary>
/// Port-only (Redux HD): copies the map's own Redux HD pictures in <paramref name="folder"/> (its briefing map and
/// minimap, NAME.log.hd and NAME.tga.hd, which its save drew: EditorHdPictures.h) as <see cref="copyMissionFile"/>
/// copies its other files, where they are there. One that couldn't be copied is listed too, so that no file is made without
/// it.
/// </summary>
/// <returns>The response file's lines for the copies, each ending a line.</returns>
CString copyHdPictures(const CString& name, const CString& copyName, const char* folder);

/// <summary>
/// Port-only (Redux HD): copies the map maker's own part of the mission's script (OwnScript.h) in
/// <paramref name="folder"/>, where it has one, and adds to <paramref name="lines"/> the script's that includes it, after
/// its _INIT's.
/// </summary>
/// <returns>The response file's line for the copy, ending a line; empty without one.</returns>
CString copyOwnScriptToPack(const CString& name, const CString& copyName, const char* folder, CStringArray& lines);

/// <summary>
/// Port-only (Redux HD): copies the mission's own script of its units' orders (mission/MCOrdersScript.h) in
/// <paramref name="folder"/>, where its save wrote one, and adds to <paramref name="lines"/> those of the mission FIT
/// that name it: at most one for each of its <paramref name="units"/>, after all the others.
/// </summary>
/// <returns>The response file's line for the copy, ending a line; empty without one.</returns>
CString copyOrdersScript(const CString& name, const CString& copyName, const char* folder, size_t units,
                         CStringArray& lines);

/// <summary>
/// Writes <paramref name="folder"/><paramref name="name"/><paramref name="extension"/> again as
/// <paramref name="folder"/><paramref name="copyName"/><paramref name="extension"/>, line by line, giving the lines
/// <paramref name="lines"/> name in turn <paramref name="copyName"/> in place of <paramref name="name"/>.
/// </summary>
/// <param name="name">
/// The mission's name; lower-cased in place (the caller's later file names use it lower case), as are
/// <paramref name="lines"/>, which are found in each line without regard to case.
/// </param>
/// <returns>false when either file doesn't open (after a message box).</returns>
/// <remarks>
/// 0x00429530. Original behaviour: after the last line the line before it is looked at again for the next of
/// <paramref name="lines"/>; if it holds that one too, <paramref name="copyName"/> is written once more on its own.
/// </remarks>
bool rewriteMissionFile(CString& name, const CString& copyName, const char* folder, const char* extension,
                        CStringArray& lines);

/// <summary>
/// Port-only (Redux HD): the name a distribution file gives the archive in it, which the original's MCXTRACT.EXE puts in
/// the game's folder under it: the map's, but NAME_MAP for one called as an archive of the game's own, which that would
/// replace.
/// </summary>
CString distributionArchiveName(const CString& name);

/// <summary>Port-only (Redux HD): a file of <see cref="buildFastFile"/>'s list that is kept under another name.</summary>
struct ListedElsewhere
{
    /// <summary>Its line of the list, and so its entry's name.</summary>
    CString name;
    /// <summary>Where it is.</summary>
    CString path;
};

/// <summary>
/// Builds FastFile <paramref name="fastFileName"/> from the files <paramref name="responseName"/> lists, a line each up
/// to the last line: each entry named as its line, LZ packed when that is smaller.
/// </summary>
/// <param name="elsewhere">
/// Port-only (Redux HD): those kept under another name. A distribution file's archive is, while it is made: the original
/// made it as NAME.FST in the game's folder and deleted that, the game's own TERRAIN.FST for a map called Terrain. So are
/// a match map's save and a solo mission's campaign file, for whose sake the original moved the mission's own away.
/// </param>
/// <remarks>
/// 0x0047e1f0. EB-128 fixed: when the list or a listed file doesn't open, or the FastFile can't be made, the original
/// prints a fatal error to the (missing) console and exits the editor; the port stops. Port-only (Redux HD): it is
/// written beside the file there and takes its place once whole, so one that can't be made leaves that as it was.
/// </remarks>
/// <returns>Whether all of it was written.</returns>
bool buildFastFile(const char* responseName, const char* fastFileName, std::span<const ListedElsewhere> elsewhere = {});
