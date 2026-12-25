#pragma once

#include <filesystem>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>

// Port-only (Redux HD; the workspace's SPEC-mission-files.md, "The command"): a map checked, built, looked at and changed
// from a command line, with no window, for a map maker's scripts and assistants. It works in the folder
// SetEditorDataPath or setMapCommandFolder set, by the editor's own tools and saves.

/// <summary>What starts the command on the game's own command line.</summary>
inline constexpr std::string_view MAP_COMMAND_OPTION = "--map";

/// <summary>Makes <paramref name="folder"/> the game's folder the command works in, from where it's run.</summary>
void setMapCommandFolder(const std::filesystem::path& folder);

/// <summary>
/// Runs the command <paramref name="arguments"/> (a verb, a map's name and its options) and writes what it found to
/// <paramref name="out"/>, in UTF-8: text, or with --json one JSON document.
/// </summary>
/// <returns>The exit code: 0 done, 1 the map has mistakes, 2 the command couldn't run.</returns>
int runMapCommand(std::span<const std::string> arguments, std::ostream& out);

/// <summary>The command's own help: its verbs and options.</summary>
std::string_view mapCommandUsage();
