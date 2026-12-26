#pragma once

#include "mission/MCMissionSource.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the file a mission's text is in, and what of the open
// mission is on the disk.

/// <summary>What follows a mission's name in its text's file, in Data\Missions beside the files made from it.</summary>
inline constexpr const char* MISSION_TEXT_SUFFIX = MCMissionSourceSuffix.data();

/// <summary>The file of mission <paramref name="name"/>'s text, in the folder the editor works in.</summary>
CString missionTextPath(const CString& name);
/// <summary>What the file of mission <paramref name="name"/>'s text holds; none when there is none.</summary>
std::optional<std::string> readMissionText(const CString& name);
/// <summary>
/// Writes <paramref name="text"/> as mission <paramref name="name"/>'s, beside the old file and then in its place.
/// </summary>
/// <returns>Whether it was written.</returns>
bool writeMissionText(const CString& name, const std::string& text);

/// <summary>When a file was written and how long it is: another after another program wrote it.</summary>
struct FileStamp
{
    std::filesystem::file_time_type written;
    uintmax_t size = 0;

    /// <summary>The stamp of <paramref name="path"/>; an empty one when it isn't there.</summary>
    static FileStamp of(const CString& path);
    bool operator==(const FileStamp&) const = default;
};

/// <summary>The open mission's text as the editor last read or wrote it.</summary>
struct OpenMissionText
{
    /// <summary>The file's text, which a save writes over; empty without a file.</summary>
    std::string text;
    /// <summary>
    /// What keeps it from the map, in the file's own lines: the map then has the mission it had, not the text's.
    /// </summary>
    std::vector<MCTextMistake> mistakes;
};
