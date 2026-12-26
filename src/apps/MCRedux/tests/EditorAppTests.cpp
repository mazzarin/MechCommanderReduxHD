// Port-only (Redux HD): where the game and the map editor find each other on a Mac, and the link to the editor beside the
// game's app (MCEditorApp.h).
#include "stdafx.h"
#ifndef _WIN32

#include "../MCEditorApp.h"
#include "MCScratchFolder.h"
#include "MCTest.h"

namespace
{
    constexpr std::string_view GameApp = "MechCommander Redux HD.app";
    constexpr std::string_view EditorApp = "MechCommander Mission Editor.app";
    constexpr std::string_view NotedFile = "editorlink.txt";

    /// <summary>Makes program <paramref name="name"/> of app <paramref name="app"/>.</summary>
    std::filesystem::path MakeProgram(const std::filesystem::path& app, std::string_view name)
    {
        const std::filesystem::path program = app / "Contents" / "MacOS" / name;
        std::filesystem::create_directories(program.parent_path());
        std::ofstream(program) << "program";
        return program;
    }

    /// <summary>A released folder: the game's app with the editor's in it, and a player's own folder.</summary>
    struct Installed
    {
        explicit Installed(std::string_view name)
            : Scratch("mc_editor_app", name)
            , Folder(Scratch.Path() / "MechCommander Redux HD")
            , User(Scratch.Path() / "user")
            , Game(MakeProgram(Folder / GameApp, "MechCommander Redux"))
            , Editor(MakeProgram(Folder / GameApp / "Contents" / "Helpers" / EditorApp, "MechCommander Mission Editor"))
            , Link(Folder / EditorApp)
        {
            std::filesystem::create_directories(User);
        }

        std::expected<bool, std::string> Start() const { return MCEditorApp::LinkBeside(Folder / GameApp, User); }

        MCScratchFolder Scratch;
        std::filesystem::path Folder;
        std::filesystem::path User;
        std::filesystem::path Game;
        std::filesystem::path Editor;
        std::filesystem::path Link;
    };

    bool IsThere(const std::filesystem::path& path)
    {
        return std::filesystem::symlink_status(path).type() != std::filesystem::file_type::not_found;
    }
}

/// <summary>
/// The game finds the editor in its app, and the editor the game: from inside the game's app, beside each other in one
/// folder, and from a developer's build with the game's app beside it.
/// </summary>
TEST_CASE("Editor app: the game and the editor find each other")
{
    const Installed installed("programs");
    CHECK_EQ(MCEditorApp::EditorFor(installed.Game), installed.Editor);
    CHECK_EQ(MCEditorApp::GameFor(installed.Editor), installed.Game);
    CHECK_EQ(MCEditorApp::HolderOf(installed.Folder / GameApp / "Contents" / "Helpers" / EditorApp),
             installed.Folder / GameApp);
    CHECK_EQ(MCEditorApp::HolderOf(installed.Folder / GameApp), std::filesystem::path());
    CHECK_EQ(MCEditorApp::HolderOf(installed.Link), std::filesystem::path());

    CHECK_EQ(MCEditorApp::GameFor(installed.Folder / "MCEditor"), installed.Game);
    CHECK_EQ(MCEditorApp::GameFor(installed.Game.parent_path() / "MCEditor"), installed.Game);
    CHECK_EQ(MCEditorApp::GameFor(installed.User / "MCEditor"), installed.User / "MechCommander Redux");
}

/// <summary>
/// The first start links the editor beside the game's app, by a path that goes with the folder. A player who removes the
/// link doesn't get it again, whichever start it was and whoever made it.
/// </summary>
TEST_CASE("Editor app: the link beside the game's app is made once, and not again once removed")
{
    const Installed installed("once");
    CHECK(installed.Start() == true);
    CHECK_EQ(std::filesystem::read_symlink(installed.Link),
             std::filesystem::path(GameApp) / "Contents" / "Helpers" / EditorApp);
    CHECK(installed.Start() == false);
    CHECK(std::filesystem::remove(installed.Link));
    CHECK(installed.Start() == false);
    CHECK(!IsThere(installed.Link));

    // Another folder's game is another matter.
    const std::filesystem::path other = installed.Scratch.Path() / "Other";
    std::filesystem::copy(installed.Folder, other, std::filesystem::copy_options::recursive);
    CHECK(MCEditorApp::LinkBeside(other / GameApp, installed.User) == true);
    CHECK(std::filesystem::equivalent(other / EditorApp / "Contents" / "MacOS" / installed.Editor.filename(),
                                      MCEditorApp::EditorFor(MCEditorApp::GameFor(other / "MCEditor"))));

    // The installer's own link counts as made.
    const Installed packaged("packaged");
    std::filesystem::create_directory_symlink(std::filesystem::path(GameApp) / "Contents" / "Helpers" / EditorApp,
                                              packaged.Link);
    CHECK(packaged.Start() == false);
    CHECK(std::filesystem::remove(packaged.Link));
    CHECK(packaged.Start() == false);
    CHECK(!IsThere(packaged.Link));
}

/// <summary>
/// What is there by the link's name stays as it is: a folder, a file, or a link that leads nowhere. A game without the
/// editor gets no link and notes nothing, so one updated later gets it.
/// </summary>
TEST_CASE("Editor app: what has the link's name is left alone, and a game without the editor gets no link")
{
    const Installed folder("folder");
    const std::filesystem::path own = MakeProgram(folder.Link, "own");
    CHECK(folder.Start() == false);
    CHECK(std::filesystem::exists(own));
    CHECK(!std::filesystem::is_symlink(folder.Link));

    const Installed broken("broken");
    std::filesystem::create_directory_symlink("gone.app", broken.Link);
    CHECK(broken.Start() == false);
    CHECK_EQ(std::filesystem::read_symlink(broken.Link), std::filesystem::path("gone.app"));

    const Installed without("without");
    const std::filesystem::path helpers = without.Folder / GameApp / "Contents" / "Helpers";
    std::filesystem::rename(helpers, without.Scratch.Path() / "Helpers");
    CHECK(without.Start() == false);
    CHECK(!IsThere(without.Link));
    CHECK(!IsThere(without.User / NotedFile));
    std::filesystem::rename(without.Scratch.Path() / "Helpers", helpers);
    CHECK(without.Start() == true);
}

/// <summary>
/// A folder the player can't write to gets no link, says why, and is tried again at the next start; so is a link that
/// couldn't be noted, which stays.
/// </summary>
TEST_CASE("Editor app: a folder that can't be written to is tried again")
{
    const Installed installed("read-only");
    constexpr std::filesystem::perms Writing = std::filesystem::perms::owner_write;
    std::filesystem::permissions(installed.Folder, Writing, std::filesystem::perm_options::remove);
    const auto refused = installed.Start();
    std::filesystem::permissions(installed.Folder, Writing, std::filesystem::perm_options::add);
    REQUIRE(!refused.has_value());
    CHECK(refused.error().contains("MechCommander Mission Editor.app can't be made"));
    CHECK(!IsThere(installed.User / NotedFile));

    std::filesystem::create_directory(installed.User / NotedFile);
    const auto unnoted = installed.Start();
    REQUIRE(!unnoted.has_value());
    CHECK(unnoted.error().contains("editorlink.txt can't be written"));
    CHECK(IsThere(installed.Link));
    CHECK(std::filesystem::remove(installed.User / NotedFile));
    CHECK(installed.Start() == false);
    CHECK(IsThere(installed.User / NotedFile));
}

#endif
