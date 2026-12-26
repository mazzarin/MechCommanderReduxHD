// Built without the precompiled header, as MCRestart.cpp is: the map editor's program has it too.
#include "MCEditorApp.h"

#include "platform/MCUtf8Path.h"

#include <format>
#include <fstream>
#include <string_view>
#include <system_error>

namespace
{
    using MCFileSystem::ToUtf8;

    constexpr std::string_view GameProgram = "MechCommander Redux";
    constexpr std::string_view EditorProgram = "MechCommander Mission Editor";
    constexpr std::string_view EditorAppName = "MechCommander Mission Editor.app";
    constexpr std::string_view AppExtension = ".app";
    /// <summary>Where an app keeps its programs, and the apps that come in it, from its own folder.</summary>
    constexpr std::string_view Contents = "Contents";
    constexpr std::string_view Programs = "MacOS";
    constexpr std::string_view Helpers = "Helpers";
    /// <summary>The file in the user folder that names the folders that have had the link: UTF-8, one on a line.</summary>
    constexpr std::string_view NotedFile = "editorlink.txt";

    std::filesystem::path ProgramOf(const std::filesystem::path& app, std::string_view program)
    {
        return app / Contents / Programs / program;
    }

    bool IsNoted(const std::filesystem::path& userFolder, const std::filesystem::path& folder)
    {
        std::ifstream in(userFolder / NotedFile, std::ios::binary);
        const std::string wanted = ToUtf8(folder);

        for (std::string line; std::getline(in, line);)
        {
            if (line == wanted)
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>Notes that <paramref name="folder"/> has had the link.</summary>
    std::expected<void, std::string> Note(const std::filesystem::path& userFolder, const std::filesystem::path& folder)
    {
        const std::filesystem::path file = userFolder / NotedFile;
        std::ofstream out(file, std::ios::binary | std::ios::app);
        out << ToUtf8(folder) << '\n';

        if (!out.flush())
        {
            return std::unexpected(std::format("{} can't be written", ToUtf8(file)));
        }

        return {};
    }
}

std::filesystem::path MCEditorApp::EditorFor(const std::filesystem::path& game)
{
    return ProgramOf(game.parent_path().parent_path() / Helpers / EditorAppName, EditorProgram);
}

std::filesystem::path MCEditorApp::HolderOf(const std::filesystem::path& app)
{
    const std::filesystem::path helpers = app.parent_path();
    const std::filesystem::path contents = helpers.parent_path();
    const std::filesystem::path holder = contents.parent_path();
    const bool isHelper =
        helpers.filename() == Helpers && contents.filename() == Contents && holder.extension() == AppExtension;
    return isHelper ? holder : std::filesystem::path();
}

std::filesystem::path MCEditorApp::GameFor(const std::filesystem::path& editor)
{
    const std::filesystem::path folder = editor.parent_path();
    const std::filesystem::path beside = folder / GameProgram;
    std::error_code error;

    if (std::filesystem::exists(beside, error))
    {
        return beside;
    }

    // Up from <app>/Contents/MacOS/<program>.
    if (const std::filesystem::path holder = HolderOf(folder.parent_path().parent_path()); !holder.empty())
    {
        return ProgramOf(holder, GameProgram);
    }

    std::filesystem::path first;

    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        const std::filesystem::path program = ProgramOf(it->path(), GameProgram);
        std::error_code unread;

        if (it->path().extension() == AppExtension && std::filesystem::exists(program, unread) &&
            (first.empty() || program < first))
        {
            first = program;
        }
    }

    return first.empty() ? beside : first;
}

std::expected<bool, std::string> MCEditorApp::LinkBeside(const std::filesystem::path& gameApp,
                                                         const std::filesystem::path& userFolder)
{
    // From the folder of both, so the link goes on working wherever that folder is moved.
    const std::filesystem::path target = gameApp.filename() / Contents / Helpers / EditorAppName;
    const std::filesystem::path folder = gameApp.parent_path();
    const std::filesystem::path link = folder / EditorAppName;
    std::error_code error;

    if (!std::filesystem::is_directory(folder / target, error) || IsNoted(userFolder, folder))
    {
        return false;
    }

    // The link itself is asked after, not what it leads to: one that leads nowhere is there too.
    const std::filesystem::file_type there = std::filesystem::symlink_status(link, error).type();
    const bool isMissing = there == std::filesystem::file_type::not_found;

    if (there == std::filesystem::file_type::none)
    {
        return std::unexpected(std::format("{} can't be looked for: {}", ToUtf8(link), error.message()));
    }

    if (isMissing)
    {
        std::filesystem::create_directory_symlink(target, link, error);

        // Another copy of the game starting now may have made it.
        if (error && error != std::errc::file_exists)
        {
            return std::unexpected(std::format("{} can't be made: {}", ToUtf8(link), error.message()));
        }
    }

    if (auto noted = Note(userFolder, folder); !noted)
    {
        return std::unexpected(std::move(noted.error()));
    }

    return isMissing;
}
