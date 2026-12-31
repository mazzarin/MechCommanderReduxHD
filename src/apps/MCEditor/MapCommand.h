#pragma once

#include <filesystem>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-mission-files.md, "The command"): a map checked, built, looked at and changed
// from a command line, with no window, for a map maker's scripts and assistants. It works in the folder
// SetEditorDataPath or setMapCommandFolder set, by the editor's own tools and saves.

/// <summary>What starts the command on the game's own command line.</summary>
inline constexpr std::string_view MAP_COMMAND_OPTION = "--map";

/// <summary>What starts the mod command (the workspace's SPEC-mods.md), run as the map command is.</summary>
inline constexpr std::string_view MOD_COMMAND_OPTION = "--mod";

/// <summary>Whether <paramref name="words"/>, a command line in UTF-8, ask for the map command or the mod command.</summary>
bool isEditorCommand(std::span<const std::string_view> words);

/// <summary>The exit code of a command that couldn't run.</summary>
inline constexpr int MAP_COMMAND_NOT_RUN = 2;

/// <summary>The command on a program's command line.</summary>
struct MapCommandLine
{
    /// <summary>What <see cref="runMapCommand"/> takes.</summary>
    std::vector<std::string> arguments;
    /// <summary>The game's folder --data (or -d) names, or none.</summary>
    std::filesystem::path folder;
};

/// <summary>
/// The command in <paramref name="words"/>, a command line in UTF-8 without the program: they may be in any order, but for
/// what an option takes.
/// </summary>
MapCommandLine mapCommandLineOf(std::span<const std::string_view> words);

/// <summary>Makes <paramref name="folder"/> the game's folder the command works in, from where it's run.</summary>
void setMapCommandFolder(const std::filesystem::path& folder);

/// <summary>Has play start the game by <paramref name="program"/>, which takes MCTrialAsked's words.</summary>
void setMapCommandGame(const std::filesystem::path& program);

/// <summary>
/// Has the editor's window run the command by <paramref name="program"/>, the editor's own, where it needs a program of its
/// own for it (CampaignWrite.h).
/// </summary>
void setMapCommandProgram(const std::filesystem::path& program);

/// <summary>
/// Has list tell of the added maps and mods as the game does that keeps the player's files in <paramref name="folder"/>.
/// </summary>
void setMapCommandPlayer(const std::filesystem::path& folder);

/// <summary>
/// Runs the command <paramref name="arguments"/> (a verb, a map's name and its options) and writes what it found to
/// <paramref name="out"/>, in UTF-8: text, or with --json one JSON document.
/// </summary>
/// <returns>The exit code: 0 done, 1 the map has mistakes, 2 the command couldn't run.</returns>
int runMapCommand(std::span<const std::string> arguments, std::ostream& out);

/// <summary>The command's own help: its verbs and options.</summary>
std::string_view mapCommandUsage();
