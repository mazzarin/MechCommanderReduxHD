#include "stdafx.h"
#include "MissionKind.h"
#include "MapName.h"
#include "EditorFiles.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MissionRecordSet.h"
#include "MissionTextFile.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

namespace
{
    constexpr const char* MISSIONS_FOLDER = "\\Data\\Missions\\";
    constexpr const char* SAVES_FOLDER = "\\Data\\SaveGame\\";
    constexpr const char* BRIEFING_EXTENSION = ".txt";
    /// <summary>What goes before a match map's name in each team's briefing's.</summary>
    constexpr const char* TEAM_BRIEFINGS[] = {"is", "c"};

    bool isThere(const CString& path)
    {
        return FileStamp::of(path) != FileStamp{};
    }

    /// <summary>
    /// Whether there are files of a map or a mission called <paramref name="name"/>: a delete by the original's Save box left
    /// a mission's row with neither.
    /// </summary>
    bool hasFiles(const CString& name)
    {
        return isThere(EditorDataPath() + "\\Data\\Terrain\\" + name + ".fit") ||
               isThere(EditorDataPath() + MISSIONS_FOLDER + name + ".fit");
    }

    /// <summary>The mission other than <paramref name="name"/> that the briefing <paramref name="file"/> is of, if any.</summary>
    std::optional<CString> otherWith(DaoDatabase& database, const CString& file, const CString& name)
    {
        const CString called = file.Left(file.GetLength() - static_cast<int>(std::strlen(BRIEFING_EXTENSION)));
        const auto isOf = [&](const CString& mission, bool isMatch)
        {
            return mission.CompareNoCase(name) != 0 && hasFiles(mission) &&
                   isMatchMission(database, mission) == std::optional(isMatch);
        };

        if (isOf(called, false))
        {
            return called;
        }

        for (const CString before : TEAM_BRIEFINGS)
        {
            const CString map = called.Mid(before.GetLength());

            if (!map.IsEmpty() && called.Left(before.GetLength()).CompareNoCase(before) == 0 && isOf(map, true))
            {
                return map;
            }
        }

        return std::nullopt;
    }
}

std::optional<bool> isMatchMission(DaoDatabase& database, const CString& name)
{
    const std::optional<std::string> text = readMissionText(name);
    const MCMissionReading reading = text.has_value() ? MCReadMission(*text) : MCMissionReading{};
    const bool isMatchByText = reading.Mission.Kind == MCMissionKind::Match;

    if (text.has_value() && reading.Mistakes.empty())
    {
        return isMatchByText;
    }

    MissionRecordSet missions(&database);
    missions.Open(dbOpenDynaset, nullptr, 0);
    CString ofMission;
    ofMission.Format("[MissionName] = '%s'", static_cast<LPCTSTR>(name));

    if (missions.FindFirst(ofMission))
    {
        return missions.m_Multiplayer != FALSE;
    }

    if (text.has_value())
    {
        return isMatchByText;
    }

    // One of finished files alone. Of both kinds' starts, one is of a mission saved over: nothing says which.
    const bool isMatch = isThere(launchFilesOf(name, true).front());
    const bool isSolo = isThere(launchFilesOf(name, false).front());
    return isMatch != isSolo ? std::optional(isMatch) : std::nullopt;
}

std::vector<CString> briefingFilesOf(const CString& name, bool isMatch)
{
    if (!isMatch)
    {
        return {name + BRIEFING_EXTENSION};
    }

    std::vector<CString> files;
    std::ranges::transform(TEAM_BRIEFINGS, std::back_inserter(files),
                           [&name](const char* before) { return CString(before) + name + BRIEFING_EXTENSION; });
    return files;
}

std::vector<CString> launchFilesOf(const CString& name, bool isMatch)
{
    const CString folder = EditorDataPath();

    if (isMatch)
    {
        return {folder + SAVES_FOLDER + name + ".mpk"};
    }

    // No backslash after "campaign", as in the original.
    return {folder + SAVES_FOLDER + name + ".sol", folder + MISSIONS_FOLDER + CAMPAIGN_FILE_START + name + ".fit"};
}

bool isLaunchOfAnother(const CString& name, bool isMatch)
{
    if (!isThere(launchFilesOf(name, isMatch).front()))
    {
        return false;
    }

    const std::optional<std::string> started =
        missionStartedBy(GameFiles(EditorDataPath() + "\\"), static_cast<LPCTSTR>(name), isMatch);
    return !started.has_value() || name.CompareNoCase(started->c_str()) != 0;
}

std::vector<CString> ownLaunchFilesOf(const CString& name, bool isMatch)
{
    std::vector<CString> files = launchFilesOf(name, isMatch);

    // EB-223 fixed: a save or a delete took these away by their names alone, and with them the start of another map maker's
    // match map or mission that has the same name.
    if (isLaunchOfAnother(name, isMatch))
    {
        return {};
    }

    std::erase_if(files, [](const CString& path) { return !isThere(path); });
    return files;
}

std::optional<BriefingOwner> briefingOfAnother(DaoDatabase& database, const CString& name, bool isMatch)
{
    for (const CString& file : briefingFilesOf(name, isMatch))
    {
        if (const std::optional<CString> other = otherWith(database, file, name); other.has_value())
        {
            return BriefingOwner{.file = file, .mission = *other};
        }
    }

    return std::nullopt;
}

std::vector<CString> ownBriefingsOf(DaoDatabase& database, const CString& name, bool isMatch)
{
    std::vector<CString> paths;

    for (const CString& file : briefingFilesOf(name, isMatch))
    {
        if (!otherWith(database, file, name).has_value())
        {
            paths.push_back(EditorDataPath() + MISSIONS_FOLDER + file);
        }
    }

    return paths;
}

std::vector<CString> filesOfOtherKind(DaoDatabase& database, const CString& name, bool isMatch)
{
    const std::vector<CString> starts = ownLaunchFilesOf(name, !isMatch);

    // Its campaign alone can be another's: one called the same.
    if (starts.empty() || starts.front().CompareNoCase(launchFilesOf(name, !isMatch).front()) != 0)
    {
        return {};
    }

    // What it's found by last: what a delete that fails leaves is found again.
    std::vector<CString> files = ownBriefingsOf(database, name, !isMatch);
    files.insert(files.end(), starts.rbegin(), starts.rend());
    std::erase_if(files, [](const CString& path) { return !isThere(path); });
    return files;
}
