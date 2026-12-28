// Built without the precompiled header: MCGameFolder.h's macOS and the editor's Windows stand-ins can't meet.
#include "../MapCommand.h"
#include "../../MCRedux/MCEditorApp.h"
#include "../../MCRedux/MCGameFolder.h"
#include "../../MCRedux/MCRestart.h"
#include "../window/WindowProgram.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <system_error>
#include <vector>

// Port-only (Redux HD): the Mac's map editor, in an app of its own inside the game's (../MCRedux/MCEditorApp.h), and MCEditor
// in a developer's build: its window (window/MainWindow.h), and with --map the map command (MapCommand.h), as Windows'
// MCEditor.exe has both.

namespace
{
    /// <summary>
    /// The game's folder: <paramref name="named"/>, a game's or not; else the one the game would find, asking nothing;
    /// else the current folder, which the command then says isn't one.
    /// </summary>
    std::filesystem::path gameFolder(const std::filesystem::path& named)
    {
        std::error_code error;
        const std::filesystem::path current = std::filesystem::current_path(error);

        if (!named.empty() || MCGameFolder::HasGameData(current))
        {
            return named.empty() ? current : named;
        }

        if (const auto player = MCGameFolder::PlayerFolder(); player.has_value())
        {
            if (const std::filesystem::path chosen = MCGameFolder::Remembered(*player);
                !chosen.empty() && MCGameFolder::HasGameData(chosen))
            {
                return chosen;
            }
        }

        const std::vector<std::filesystem::path> found = MCGameFolder::FindInUsualPlaces();
        return found.size() == 1 ? found.front() : current;
    }
}

int main(int argc, char* argv[])
{
    const std::vector<std::string_view> words(argv + 1, argv + argc);
    const MapCommandLine line = mapCommandLineOf(words);
    const std::filesystem::path folder = gameFolder(line.folder);
    setMapCommandFolder(folder);
    // It plays a map for the command and shows one for the window.
    const std::filesystem::path game = MCEditorApp::GameFor(MCProgramPath());
    setMapCommandGame(game);
    // The Campaign box has its missions built by this program again.
    setMapCommandProgram(MCProgramPath());

    const auto player = MCGameFolder::PlayerFolder();

    if (player.has_value())
    {
        setMapCommandPlayer(*player);
    }

    if (std::ranges::contains(words, MAP_COMMAND_OPTION))
    {
        return runMapCommand(line.arguments, std::cout);
    }

    auto options = windowOptionsOf(line.arguments);

    if (!options)
    {
        std::cout << options.error() << ". The map command starts with " << MAP_COMMAND_OPTION << ".\n";
        return MAP_COMMAND_NOT_RUN;
    }

    options->isGameKnown = !line.folder.empty() || MCGameFolder::HasGameData(folder);
    options->player = player.value_or(std::filesystem::path());

    // A script leaves the map maker's settings be, and starts no game.
    if (options->script.empty())
    {
        options->startGame = [&game](const std::vector<std::string>& words) { return MCStartProgram(game, words); };

        if (options->settings.empty() && player.has_value())
        {
            options->settings = windowSettingsIn(*player);
        }
    }

    return runEditorWindow(*options, std::cout);
}
