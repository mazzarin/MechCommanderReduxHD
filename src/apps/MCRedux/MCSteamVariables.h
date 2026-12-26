#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// <summary>
/// Port-only (Linux): what Steam adds to the variables of a game it starts, for the game alone: its overlay
/// (LD_PRELOAD) and its own copies of the system's libraries (LD_LIBRARY_PATH). A program of the system's that the game
/// opens (a browser, zenity's questions) is to have neither: older libraries than its own may keep it from starting, and
/// the overlay would draw on it. The game has read both by the time main runs, so it keeps the overlay.
/// </summary>
namespace MCSteamVariables
{
    /// <summary><paramref name="preloaded"/> (LD_PRELOAD's list) without Steam's overlay.</summary>
    std::string WithoutOverlay(std::string_view preloaded);

    /// <summary>
    /// <paramref name="folders"/> (LD_LIBRARY_PATH's list) without those in <paramref name="runtime"/>, the folder of
    /// Steam's own libraries (STEAM_RUNTIME).
    /// </summary>
    std::string WithoutRuntime(std::string_view folders, std::string_view runtime);

    /// <summary>
    /// Takes both out of the process's variables, which every program it starts is given: first thing in main, before
    /// another thread or SDL reads them. For good: only a new copy of the game is given them (<see cref="TakenOut"/>).
    /// </summary>
    void TakeOut();

    /// <summary>
    /// What <see cref="TakeOut"/> changed, by its name, as Steam had it: for the game's own file, tried or started again
    /// (MCAppImage.h), as Steam starts it.
    /// </summary>
    const std::vector<std::pair<std::string, std::string>>& TakenOut();
}
