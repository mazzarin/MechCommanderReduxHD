#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Port-only (Redux HD): the start of the editor's window (MainWindow.h) by a program: no Windows or MFC type here, as the
// program's own start can't have the stand-ins for them (portable/PortableMain.cpp).

class MainWindow;

/// <summary>What the program's command line says of the window.</summary>
struct WindowOptions
{
    /// <summary>A script the window runs in place of a map maker, unseen (WindowScript.h); none for the window itself.</summary>
    std::filesystem::path script;
    std::optional<std::pair<int32_t, int32_t>> size;
    std::optional<float> scale;
    std::optional<bool> isDark;
    /// <summary>The player's Redux folder, whose HD art the library shows; none for none.</summary>
    std::filesystem::path player;
    /// <summary>
    /// Called before the script's first step, for a test that opens a map or shows a box of its own; none for none.
    /// </summary>
    std::function<void(MainWindow&)> whenOpen;
};

/// <summary>
/// The window's options in <paramref name="arguments"/>: --window-script FILE, --window-size WIDTHxHEIGHT,
/// --window-scale NUMBER and --window-theme dark or light.
/// </summary>
/// <returns>The options, or what is wrong with the arguments.</returns>
std::expected<WindowOptions, std::string> windowOptionsOf(std::span<const std::string> arguments);

/// <summary>
/// Opens the editor's window on the game in the folder setMapCommandFolder set, and runs it until it's closed.
/// </summary>
/// <returns>The program's exit code: 0, or 1 where it couldn't run or a step of the script went wrong.</returns>
int runEditorWindow(const WindowOptions& options, std::ostream& out);
