#pragma once

// Port-only (Redux HD): the check of a mission's scripts (mission/MCMissionScripts.h) on the game's own files.

#include "abl/MCAblScanner.h"
#include "mission/MCMissionScripts.h"

#include <optional>
#include <string_view>

class MCFitIniFile;

/// <summary><paramref name="mission"/>'s entries, a mission's file (.fit) open as its load has it; for while it is.</summary>
MCMissionEntries MCMissionEntriesOf(MCFitIniFile& mission);

/// <summary>
/// Why mission <paramref name="mission"/>'s scripts (its file's name, "mis0101") would end the game as it loads; none
/// when they let it start, or when its file can't be read (its own check's to say). Its files are the game's, or those
/// <paramref name="read"/> gives, in the order of a start as <paramref name="start"/>. It takes some milliseconds, on the game's thread or any <paramref name="read"/> may be called on.
/// </summary>
std::optional<MCScriptFault> MCCheckMissionScripts(std::string_view mission, MCMissionStart start,
                                                   const MCAblSourceReader& read = nullptr);
