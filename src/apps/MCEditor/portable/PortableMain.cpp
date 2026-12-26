// Built without the precompiled header: MCGameFolder.h's macOS and the editor's Windows stand-ins can't meet.
#include "../MapCommand.h"
#include "../../MCRedux/MCAppImage.h"
#include "../../MCRedux/MCGameFolder.h"
#include "../../MCRedux/MCRestart.h"

#include <filesystem>
#include <iostream>
#include <string_view>
#include <system_error>
#include <vector>

// Port-only (Redux HD): the Mac's and Linux's MCEditor, beside the game's program (in the app, in the AppImage): the map
// editor without its windows, which are Windows' only. It does what Windows' MCEditor.exe does from a command line: the map
// command (MapCommand.h).

namespace
{
    /// <summary>The game beside it, which plays a map for the command.</summary>
#ifdef __APPLE__
    constexpr std::string_view GAME_PROGRAM = "MechCommander Redux";
#else
    constexpr std::string_view GAME_PROGRAM = "MCRedux";
#endif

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

#ifdef __linux__
        if (const std::filesystem::path beside = MCGameFolder::ProgramFolder();
            !beside.empty() && MCGameFolder::HasGameData(beside))
        {
            return beside;
        }
#endif

        if (const auto player = MCGameFolder::PlayerFolder(); player.has_value())
        {
            if (const std::filesystem::path chosen = MCGameFolder::Remembered(*player);
                !chosen.empty() && MCGameFolder::HasGameData(chosen))
            {
                return chosen;
            }
        }

        const std::filesystem::path only = MCGameFolder::FindInUsualPlaces().Only();
        return only.empty() ? current : only;
    }
}

int main(int argc, char* argv[])
{
#ifdef __linux__
    // Held until the command is done: the games it starts run from the same unpacked copy.
    const MCAppImage::MCUnpackedCopy unpacked(MCProgramPath());
#endif
    const std::vector<std::string_view> words(argv + 1, argv + argc);
    const MapCommandLine line = mapCommandLineOf(words);
    setMapCommandFolder(gameFolder(line.folder));
    setMapCommandGame(MCProgramPath().parent_path() / GAME_PROGRAM);

    if (const auto player = MCGameFolder::PlayerFolder(); player.has_value())
    {
        setMapCommandPlayer(*player);
    }

    return runMapCommand(line.arguments, std::cout);
}
