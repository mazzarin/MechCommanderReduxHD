#pragma once

#include <filesystem>
#include <span>
#include <string>

// Port-only (the personal build): the game started again once it has quit, for an update with no program to install
// (main/MCUpdater.h's RESTART; Sparkle restarts the game itself after a program update): the same program, with the
// same command line, and what it says of this run. (On Linux the process becomes the new copy instead: MCAppImage.h's
// StartAgain.)

#ifndef __linux__
/// <summary>
/// Starts this program again with <paramref name="arguments"/> (the program's name first, as main gets them), then
/// <paramref name="added"/>: this run's own words (MCLobbyUpdate::RestartWords), each plain letters and digits.
/// </summary>
/// <returns>Whether it started (why not is logged).</returns>
bool MCStartAgain(std::span<const std::string> arguments, std::span<const std::string> added = {});
#endif

#ifndef _WIN32
/// <summary>
/// Starts <paramref name="program"/> with <paramref name="words"/> of its command line: its app, where it's an app's, as
/// the Finder does.
/// </summary>
/// <returns>Whether it started (why not is logged).</returns>
bool MCStartProgram(const std::filesystem::path& program, std::span<const std::string> words);
#endif

/// <summary>This program's path, or empty when the system won't say.</summary>
std::filesystem::path MCProgramPath();
