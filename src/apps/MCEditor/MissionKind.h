#pragma once

#include <optional>
#include <vector>

class DaoDatabase;

// Port-only (Redux HD): the files a match map has and a single-player mission hasn't, and the other way round, by the names
// 1998's editor gave them. A match map's briefings are called with letters before its name, so one can be another
// mission's file: cross.txt is what team 2 of the match map ross reads, and what a single-player mission called cross
// has. A save, a delete and a package go by what is said here of whose a file is.

/// <summary>
/// Whether mission <paramref name="name"/> is a match map's: by its text, else its row in <paramref name="database"/>, else
/// its start in Data\SaveGame. None when there is no such mission, or nothing says which.
/// </summary>
std::optional<bool> isMatchMission(DaoDatabase& database, const CString& name);

/// <summary>
/// The names, in Data\Missions, of the briefings of mission <paramref name="name"/>: with <paramref name="isMatch"/> each
/// team's (isNAME.txt and cNAME.txt), else the player's (NAME.txt).
/// </summary>
std::vector<CString> briefingFilesOf(const CString& name, bool isMatch);

/// <summary>
/// The paths of what starts mission <paramref name="name"/>, there or not: with <paramref name="isMatch"/> its room file
/// (NAME.mpk), else its save game and campaign (NAME.sol and campaignNAME.fit).
/// </summary>
std::vector<CString> launchFilesOf(const CString& name, bool isMatch);

/// <summary>
/// Those of <see cref="launchFilesOf"/> that are there and aren't another map maker's: none when the first of them starts a
/// mission called something else.
/// </summary>
std::vector<CString> ownLaunchFilesOf(const CString& name, bool isMatch);

/// <summary>
/// Whether what starts the match map, or the solo mission, <paramref name="name"/> is there and starts another: another map
/// maker's, whose files are called the same.
/// </summary>
bool isLaunchOfAnother(const CString& name, bool isMatch);

/// <summary>A briefing and the mission it's of.</summary>
struct BriefingOwner
{
    CString file;
    CString mission;
};

/// <summary>
/// The first briefing a mission <paramref name="name"/> would have, a match map's with <paramref name="isMatch"/>, that is
/// another mission's; none when they are all its own.
/// </summary>
std::optional<BriefingOwner> briefingOfAnother(DaoDatabase& database, const CString& name, bool isMatch);

/// <summary>The paths of <see cref="briefingFilesOf"/>'s that aren't another mission's, there or not.</summary>
std::vector<CString> ownBriefingsOf(DaoDatabase& database, const CString& name, bool isMatch);

/// <summary>
/// The files there are of mission <paramref name="name"/> as it was, which one of the other kind, a match map's with
/// <paramref name="isMatch"/>, hasn't when it's saved over it: the game would go on listing its start. They're found by
/// its room file or save game, whatever the mission's text says now: its kind may have been changed there. None without
/// one, or if it starts another mission.
/// </summary>
std::vector<CString> filesOfOtherKind(DaoDatabase& database, const CString& name, bool isMatch);
