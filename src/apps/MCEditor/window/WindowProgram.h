#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): the start of the editor's window (MainWindow.h) by a program: no Windows or MFC type here, as the
// program's own start can't have the stand-ins for them (portable/PortableMain.cpp).

class MainWindow;

/// <summary>What the program's command line says of the window.</summary>
struct WindowOptions
{
    /// <summary>
    /// Whether the start found the game or was told its folder: one opened by a double click has no folder to name in the
    /// message.
    /// </summary>
    bool isGameKnown = true;
    /// <summary>A script the window runs in place of a map maker, unseen (WindowScript.h); none for the window itself.</summary>
    std::filesystem::path script;
    std::optional<std::pair<int32_t, int32_t>> size;
    std::optional<float> scale;
    std::optional<bool> isDark;
    /// <summary>The file that keeps the window's settings (window/EditorSettings.h); none to keep none.</summary>
    std::filesystem::path settings;
    /// <summary>The player's Redux folder, whose HD art the library shows; none for none.</summary>
    std::filesystem::path player;
    /// <summary>
    /// Called before the script's first step, for a test that opens a map or shows a box of its own; none for none.
    /// </summary>
    std::function<void(MainWindow&)> whenOpen;
    /// <summary>Starts the game with these words of its command line; none for a script's window, which starts none.</summary>
    std::function<bool(const std::vector<std::string>& words)> startGame;
};

/// <summary>
/// The window's options in <paramref name="arguments"/>: --window-script FILE, --window-size WIDTHxHEIGHT,
/// --window-scale NUMBER, --window-theme dark or light, and --window-settings FILE.
/// </summary>
/// <returns>The options, or what is wrong with the arguments.</returns>
std::expected<WindowOptions, std::string> windowOptionsOf(std::span<const std::string> arguments);

/// <summary>
/// Opens the editor's window on the game in the folder setMapCommandFolder set, and runs it until it's closed.
/// </summary>
/// <returns>The program's exit code: 0, or 1 where it couldn't run or a step of the script went wrong.</returns>
int runEditorWindow(const WindowOptions& options, std::ostream& out);

/// <summary>
/// The game's program for the editor's, <paramref name="editor"/>: the one beside it, as in the game's app; else that of an
/// app in the folder the editor's own app is in, the first by name. Where there's neither, the one that would be beside it.
/// </summary>
std::filesystem::path gameProgramFor(const std::filesystem::path& editor);

/// <summary>The file of the player's Redux folder <paramref name="player"/> that keeps the window's settings.</summary>
std::filesystem::path windowSettingsIn(const std::filesystem::path& player);
