// Port-only (Redux HD): the map editor's window of the systems without MFC (src/apps/MCEditor/window), run unseen by a
// script: new maps, the recovery copies, the settings kept, the files for other players, Find, Problems and Preview. Built
// as EditorWindowTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/DistributionWrite.h"
#include "../../MCEditor/MapPack.h"
#include "../../MCEditor/NewMapModel.h"
#include "../../MCEditor/window/EditorSettings.h"
#include "../../MCEditor/window/MainWindow.h"
#include "../../MCEditor/window/MessageButtons.h"
#include "../../MCEditor/window/ProblemsWatch.h"
#include "logistics/MCMapPackage.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <atomic>
#include <format>
#include <functional>
#include <optional>
#include <regex>
#include <set>
#include <thread>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>Opens <see cref="OwnMap"/> by the Open box.</summary>
    const std::string OpenOwnMap = std::format("menu File > Open...\n"
                                               "type {0}\n"
                                               "key Enter\n"
                                               "expect title {0}\n",
                                               OwnMap);
    /// <summary>Puts a hangar in the middle of the map open.</summary>
    constexpr std::string_view PlaceHangar = "key Cmd+Shift+F\n"
                                             "type hangar\n"
                                             "click piece Hangar\n"
                                             "click cell 180,180\n"
                                             "key Esc\n"
                                             "menu Tools > Select\n";
    /// <summary>More than the time between two recovery copies, in the script's seconds.</summary>
    constexpr std::string_view PassTwoMinutes = "later 121\n";
    /// <summary>The first recovery copy's file that says it's whole.</summary>
    constexpr std::string_view FirstCopy = "Teditor/Recovery/1/copy.txt";

    std::filesystem::path Folder(const MCEditorTestGame& game)
    {
        return game.DataFolder().parent_path();
    }

    /// <summary>Leaves <see cref="OwnMap"/>'s recovery copy, with a change that isn't saved, as a crash does.</summary>
    void LeaveCopy(const MCEditorTestGame& game)
    {
        SaidBy(game, OpenOwnMap + std::string(PlaceHangar) + std::string(PassTwoMinutes) +
                         std::format("copy {} to copy.txt\nanswer no\nmenu File > Exit\n", FirstCopy));
        std::filesystem::copy_file(Folder(game) / "copy.txt", Folder(game) / FirstCopy);
    }

    /// <summary>The names of the files that differ between <paramref name="a"/> and <paramref name="b"/>, a line each.</summary>
    std::string Different(const std::map<std::string, std::string>& a, const std::map<std::string, std::string>& b)
    {
        std::string names;

        for (const auto& [name, bytes] : a)
        {
            if (const auto same = b.find(name); same == b.end() || same->second != bytes)
            {
                names += name + "\n";
            }
        }

        for (const auto& [name, bytes] : b)
        {
            names += a.contains(name) ? "" : name + "\n";
        }

        return names;
    }

    /// <summary>What a mission's copies are called while a .dpk is made: a name in the form of a GUID.</summary>
    constexpr char CopyName[] = "[0-9a-f]{8}(_[0-9a-f]{4}){3}_[0-9a-f]{12}";

    /// <summary>
    /// <paramref name="files"/> of a .dpk with one name for the mission's copies, which have another in each.
    /// </summary>
    std::map<std::string, std::string> WithoutCopyNames(const std::map<std::string, std::string>& files)
    {
        const std::regex copy(CopyName, std::regex::icase);
        std::map<std::string, std::string> named;

        for (const auto& [name, bytes] : files)
        {
            // A match's save begins with the sum of what follows, the names too.
            const size_t start = name.ends_with(".mpk") ? sizeof(uint32_t) : 0;
            named.emplace(std::regex_replace(name, copy, "copy"),
                          std::regex_replace(bytes.substr(start), copy, "copy"));
        }

        return named;
    }

    /// <summary>The files of <paramref name="package"/>, by their paths.</summary>
    std::map<std::string, std::string> FilesOf(const MCMapPackage::MCPackage& package)
    {
        std::map<std::string, std::string> files;

        for (const MCMapPackage::MCMapFile& file : package.Files)
        {
            files.emplace(file.Path, std::string(file.Bytes.begin(), file.Bytes.end()));
        }

        return files;
    }
}

/// <summary>Two coverages can't be more than all of the ground, and Cermak's are Cermak's grounds.</summary>
TEST_CASE("Editor window: a new map's water, forest and hills leave each other room")
{
    using enum NewMapModel::Cover;
    constexpr int32_t Most = NewMapModel::MAX_COVERAGE;
    constexpr int32_t Forested = 70;
    NewMapModel model;
    model.setCoverage(Forest, Forested);
    model.setCoverage(Water, Most - Forested);
    CHECK_EQ(model.coverage(Forest), Forested);
    model.setCoverage(Water, Most);
    CHECK_EQ(model.coverage(Water), Most);
    CHECK_EQ(model.coverage(Forest), 0);
    CHECK(model.groundName(0) != model.groundName(1));
    const CString arthur = model.groundName(1);
    model.locale = 1;
    CHECK(model.groundName(1) != arthur);
}

/// <summary>
/// The map File > New makes is, saved, the one the editor's own code makes and saves with the same answers. A box cancelled
/// leaves the map open as it was.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a new map is made as its boxes say, and a cancelled one loses nothing")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::map<std::string, std::string> byWindow;
    constexpr std::string_view Fresh = "fresh";

    {
        const MCEditorTestGame game("window-new");
        MakeOwnMap(game);
        const std::string said = SaidBy(game, OpenOwnMap + std::string(PlaceHangar) +
                                                  std::format("answer no\n"
                                                              "menu File > New...\n"
                                                              "click #solo\n"
                                                              "key Esc\n"
                                                              "key Esc\n"
                                                              "expect title {0}\n"
                                                              "expect menu on Edit > Undo\n"
                                                              "answer no\n"
                                                              "menu File > New...\n"
                                                              "click #first\n"
                                                              "click #size-1\n"
                                                              "click #ground-1\n"
                                                              "click #ok\n"
                                                              "expect title Untitled\n"
                                                              "expect menu on Mission > Preview in Redux HD\n"
                                                              "menu File > Save Map Only\n"
                                                              "type {1}\n"
                                                              "key Enter\n"
                                                              "expect title {1}\n",
                                                              OwnMap, Fresh));
        CHECK_EQ(said, std::format("message: Save changes to {0}?\nmessage: Save changes to {0}?\n", OwnMap));
        byWindow = MCEditorTestFiles::FilesIn(game.TerrainFolder());
    }

    const MCEditorTestGame game("window-new-tools");
    MakeOwnMap(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    NewMapModel model;
    model.size = 1;
    model.ground = 1;
    REQUIRE(document.makeMap(true, model.accept()).value_or(false));
    REQUIRE(document.saveAll(game.MapPath(Fresh), false));
    const std::map<std::string, std::string> byTools = MCEditorTestFiles::FilesIn(game.TerrainFolder());

    for (const std::string_view extension : {"fit", "elv", "dat", "obj"})
    {
        const std::string name = std::format("{}.{}", Fresh, extension);
        MCTest::Scope named(name);
        REQUIRE(byTools.contains(name));
        CHECK(byWindow.contains(name) && byWindow[name] == byTools.at(name));
    }
}

/// <summary>
/// Two minutes after a change the editor keeps a copy of the mission. A crash leaves it, and the next start asks about it;
/// saved, it's the map as it was. Closed without saving, or saved, there's none.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a mission the editor closed on is offered at the next start")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-recovery");
    MakeOwnMap(game);
    const std::filesystem::path copy = Folder(game) / FirstCopy;
    const std::filesystem::path aside = Folder(game) / "copy.txt";

    // Nothing is kept of a map that hasn't changed. What says a copy is whole is put back after, as a crash leaves it.
    const std::string change = OpenOwnMap + std::string(PassTwoMinutes) +
                               std::format("expect no-file {}\n", FirstCopy) + std::string(PlaceHangar) +
                               std::string(PassTwoMinutes) +
                               std::format("expect file {0}\ncopy {0} to copy.txt\n", FirstCopy);
    CHECK_EQ(SaidBy(game, change + "answer no\nmenu File > Exit\n"),
             std::format("message: Save changes to {}?\n", OwnMap));
    CHECK(!std::filesystem::exists(copy));
    std::filesystem::copy_file(aside, copy);

    const std::string offered = SaidBy(game, std::format("answer yes\n"
                                                         "start\n"
                                                         "expect title {}\n"
                                                         "expect message closed before\n"
                                                         "key Cmd+S\n"
                                                         "expect no-file {}\n",
                                                         OwnMap, FirstCopy));
    CHECK(offered.contains(std::format("The editor closed before {} was saved.", OwnMap)));
    const std::map<std::string, std::string> recovered = MCEditorWindowRun::FilesOf(game);

    // The same change, saved at once.
    const MCEditorTestGame other("window-recovery-saved");
    MakeOwnMap(other);
    RunWindow(other, OpenOwnMap + std::string(PlaceHangar) + "key Cmd+S\n");
    CHECK_EQ(Different(recovered, MCEditorWindowRun::FilesOf(other)), "");
}

/// <summary>A finished map recovered after a crash still says what a save of it can lose.</summary>
TEST_CASE_ISOLATED("Editor window: a finished map recovered after a crash says what a copy of it will not have")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-recovery-finished");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    game.TakeRoomFiles();
    constexpr std::string_view Lost = "The editor cannot read all of the map's script.";
    const std::string opened =
        SaidBy(game, "menu File > Open...\ntype arena\nanswer ok\nkey Enter\n"
                     "key Cmd+Shift+F\ntype hangar\nclick piece Hangar\nclick cell 174,174\nkey Esc\n"
                     "menu Tools > Select\n" +
                         std::string(PassTwoMinutes) +
                         std::format("copy {} to copy.txt\nanswer no\nmenu File > Exit\n", FirstCopy));
    CHECK(opened.contains(Lost));
    std::filesystem::copy_file(Folder(game) / "copy.txt", Folder(game) / FirstCopy);
    CHECK(SaidBy(game, "answer yes\nanswer ok\nstart\n").contains(Lost));
}

/// <summary>
/// The copy refused is gone, and the start goes on to its boxes; those cancelled close the editor. A copy that can't be kept
/// says so, and the map stays as it is.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a copy refused is forgotten, and one that can't be kept is told of")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-recovery-refused");
    MakeOwnMap(game);
    const std::filesystem::path copy = Folder(game) / FirstCopy;
    {
        // A file where the copies' folder goes.
        const std::filesystem::path recovery = Folder(game) / "Teditor/Recovery";
        MCEditorTestFiles::WriteBytes(recovery, "not a folder");
        CHECK_EQ(SaidBy(game, OpenOwnMap + std::string(PlaceHangar) + std::string(PassTwoMinutes) +
                                  "expect status Couldn't keep a copy of this mission.\n"
                                  "expect menu on Edit > Undo\n"
                                  "answer no\n"
                                  "menu File > Exit\n"),
                 std::format("message: Save changes to {}?\n", OwnMap));
        std::filesystem::remove(recovery);
    }

    LeaveCopy(game);
    SaidBy(game, "answer no\n"
                 "start\n"
                 "click #first\n"
                 "expect text #caption Multiplayer Mission Editor\n"
                 "key Esc\n"
                 "click #solo\n"
                 "expect text #caption Solo Mission Editor\n"
                 "click #edit\n"
                 "key Esc\n"
                 "key Esc\n"
                 "key Esc\n"
                 "expect title nothing comes after the window has closed\n");
    SaidBy(game, "start\n"
                 "click #first\n"
                 "click #first\n"
                 "menu File > Exit\n"
                 "expect title nor after it quit\n");
    CHECK(!std::filesystem::exists(copy));
}

/// <summary>
/// Escape is Cancel's, and OK's alone: a question of yes or no waits for one of its buttons, as on Windows. The one about
/// the recovery copies loses them with No.
/// </summary>
TEST_CASE("Editor window: Escape doesn't answer a question of yes or no")
{
    const auto escapeOf = [](UINT style)
    {
        const std::vector<MessageButton> buttons = messageButtonsOf(style);
        const auto button = std::ranges::find_if(buttons, &MessageButton::isEscape);
        return button != buttons.end() ? button->answer : 0;
    };

    CHECK_EQ(escapeOf(MB_YESNO | MB_ICONQUESTION), 0);
    CHECK_EQ(escapeOf(MB_YESNOCANCEL), IDCANCEL);
    CHECK_EQ(escapeOf(MB_OKCANCEL), IDCANCEL);
    CHECK_EQ(escapeOf(MB_OK), IDOK);
    CHECK_EQ(messageButtonsOf(MB_YESNO).front().answer, IDYES);
}

/// <summary>Return is the first button's, or the second's where a question asks for that: a No that keeps what was changed.</summary>
TEST_CASE("Editor window: Return answers with the button the question says")
{
    const auto returnOf = [](UINT style)
    {
        const std::vector<MessageButton> buttons = messageButtonsOf(style);
        CHECK_EQ(std::ranges::count_if(buttons, &MessageButton::isEnter), 1);
        return std::ranges::find_if(buttons, &MessageButton::isEnter)->answer;
    };

    CHECK_EQ(returnOf(MB_OK), IDOK);
    CHECK_EQ(returnOf(MB_YESNOCANCEL), IDYES);
    CHECK_EQ(returnOf(MB_YESNO | MB_ICONQUESTION), IDYES);
    CHECK_EQ(returnOf(MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2), IDNO);
}

/// <summary>
/// Only No forgets the copies: a question that got no answer, as from a script without one, leaves them for the next start.
/// </summary>
TEST_CASE_ISOLATED("Editor window: the copy of a mission stays while the question about it has no answer")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-recovery-unanswered");
    MakeOwnMap(game);
    LeaveCopy(game);
    const std::filesystem::path script = Folder(game) / "window.txt";
    MCEditorTestFiles::WriteBytes(script, "start\n");
    std::ostringstream said;
    CHECK_EQ(runEditorWindow({.script = script}, said), 1);
    CHECK(said.str().contains("line 1: the editor asks, and the script has no answer"));
    CHECK(std::filesystem::exists(Folder(game) / FirstCopy));
    SaidBy(game, std::format("answer yes\nstart\nexpect title {}\nanswer no\nmenu File > Exit\n", OwnMap));
}

/// <summary>
/// A window closed while it still starts asks nothing: a mission recovered then would go with it, and its copy.
/// </summary>
TEST_CASE_ISOLATED("Editor window: closed as it starts, it leaves the copy of a mission for the next start")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-recovery-closed");
    MakeOwnMap(game);
    LeaveCopy(game);
    std::string asked;

    {
        // Its video shows nothing on the screen.
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        REQUIRE(SDL_Init(SDL_INIT_VIDEO));
        auto window = MainWindow::make({.size = EditorSettings::Size{1200, 900},
                                        .scale = 1.0f,
                                        .showMessage = [&asked](const EditorMessage& message)
                                        {
                                            asked += message.text;
                                            return IDYES;
                                        }});
        REQUIRE(window.has_value());
        REQUIRE((*window)->mapDocument().openMissions() != nullptr);
        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        SDL_PushEvent(&event);
        CHECK((*window)->run().has_value());
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    CHECK_EQ(asked, "");
    CHECK(std::filesystem::exists(Folder(game) / FirstCopy));
}

/// <summary>
/// A map another program writes, as an assistant's map command does, is opened again; with changes of the map maker's own,
/// they are asked first.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a map another program wrote is opened again, and changes are asked about")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-changed");
    MakeOwnMap(game);
    const std::filesystem::path before = Folder(game) / "before";
    const std::filesystem::path after = Folder(game) / "after";
    const auto everything =
        std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing;
    std::filesystem::copy(game.TerrainFolder(), before, everything);
    RunWindow(game, OpenOwnMap + std::string(PlaceHangar) + "key Cmd+S\n");
    std::filesystem::copy(game.TerrainFolder(), after, everything);
    std::filesystem::copy(before, game.TerrainFolder(), everything);
    const auto write = [](std::string_view folder)
    {
        std::string steps;

        // The one looked at last, as a save writes it.
        for (const std::string_view extension : {"fit", "dat", "obj", "elv"})
        {
            steps += std::format("copy {0}/{1}.{2} to Data/Terrain/{1}.{2}\n", folder, OwnMap, extension);
        }

        return steps + "later 1\nlater 1\nlater 1\n";
    };

    const std::string hangars = "menu Edit > Find...\ntype hangar\nexpect text #find-count {}\nkey Esc\n";
    const std::string none = std::vformat(hangars, std::make_format_args("No matches"));
    const std::string one = std::vformat(hangars, std::make_format_args("1 of 1"));
    const std::string said =
        SaidBy(game, OpenOwnMap + none + write("after") +
                         "expect status Another program changed mine. The editor opened it again.\n" + one +
                         "click cell 180,180\n"
                         "key Delete\n" +
                         none + "answer no\n" + write("after") + none + "answer yes\n" + write("before") +
                         "expect menu off Edit > Undo\n" + none);
    constexpr std::string_view Asked =
        "message: Another program changed mine.\n\nOpen it again and lose your changes?\n";
    CHECK_EQ(said, std::string(Asked) + std::string(Asked));
}

/// <summary>What the window keeps for the next time; a file of it that is damaged, or can't be written, loses no map.</summary>
TEST_CASE_ISOLATED("Editor window: the maps last opened, the theme and the panes are there the next time")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-settings");
    MakeOwnMap(game);
    const WindowOptions options{.settings = Folder(game) / EditorSettings::FILE_NAME};
    CHECK_EQ(SaidBy(game,
                    OpenOwnMap + "menu View > Dark Theme\n"
                                 "menu View > Tactical Map\n"
                                 "menu File > Exit\n",
                    options),
             "");
    const EditorSettings kept = EditorSettings::read(options.settings);
    REQUIRE_EQ(kept.recentMaps.size(), size_t{1});
    CHECK_EQ(kept.recentMaps.front().filename().string(), std::format("{}.fit", OwnMap));
    CHECK(kept.isDark.has_value());
    CHECK(kept.size.has_value());
    CHECK(!kept.panes.at("tactical"));

    // The window that opens again is as it was, and what isn't there any more leaves the menu.
    const std::string theme = std::format("expect menu {} View > Dark Theme\n", *kept.isDark ? "checked" : "on");
    CHECK_EQ(SaidBy(game,
                    theme + std::format("menu File > Open Recent > {0}\n"
                                        "expect title {0}\n",
                                        OwnMap),
                    options),
             "");
    std::filesystem::remove(kept.recentMaps.front());
    const std::string gone = SaidBy(game, std::format("answer ok\nmenu File > Open Recent > {}\n", OwnMap), options);
    CHECK(gone.starts_with("message: "));
    CHECK(EditorSettings::read(options.settings).recentMaps.empty());

    for (const std::string_view damaged :
         {"", "{", "[1]", R"({"window": {"width": -5, "height": "x"}, "recentMaps": [7, "mine.fit"], "theme": 3})"})
    {
        MCTest::Scope named(damaged);
        MCEditorTestFiles::WriteBytes(options.settings, damaged);
        CHECK(EditorSettings::read(options.settings) == EditorSettings());
    }

    CHECK_EQ(SaidBy(game, "menu View > Dark Theme\n", options), "");
    CHECK(EditorSettings::read(options.settings).isDark.has_value());
    const WindowOptions nowhere{.settings = Folder(game) / "no such folder" / EditorSettings::FILE_NAME};
    CHECK_EQ(SaidBy(game, "menu View > Dark Theme\n", nowhere), "");
}

/// <summary>Only the last four maps are kept, each once.</summary>
TEST_CASE("Editor window: the maps last opened are four, the last first")
{
    EditorSettings settings;

    for (const char* map : {"/a.fit", "/b.fit", "/a.fit", "/c.fit", "/d.fit", "/e.fit"})
    {
        settings.addRecent(map);
    }

    CHECK(settings.recentMaps == std::vector<std::filesystem::path>({"/e.fit", "/d.fit", "/c.fit", "/a.fit"}));
    const MCScratchFolder folder("mc_editor", "settings");
    const std::filesystem::path file = folder.Path() / EditorSettings::FILE_NAME;
    settings.distributionFolder = "/maps";
    REQUIRE(settings.write(file).has_value());
    CHECK(EditorSettings::read(file) == settings);
    const std::string before = MCEditorTestFiles::Bytes(file);
    settings.addRecent("/f.fit");
    {
        const MCEditorTestFiles::FullDisk full(1);
        CHECK(!settings.write(file).has_value());
    }

    // The one before it stays whole.
    CHECK_EQ(MCEditorTestFiles::Bytes(file), before);
    CHECK_EQ(MCEditorTestFiles::FilesIn(folder.Path()).size(), size_t{1});
}

/// <summary>
/// The editors of two games' folders keep their settings in one file: each writes it whole, and neither spoils the other's.
/// </summary>
TEST_CASE("Editor window: two editors that write their settings at once leave one's, whole")
{
    constexpr int32_t Times = 500;
    const MCScratchFolder folder("mc_editor", "settings-twice");
    const std::filesystem::path file = folder.Path() / EditorSettings::FILE_NAME;
    EditorSettings one;
    one.distributionFolder = "/maps";
    EditorSettings other = one;

    for (const char* map : {"/a.fit", "/b.fit", "/c.fit", "/d.fit"})
    {
        other.addRecent(map);
    }

    REQUIRE(one.write(file).has_value());
    std::atomic<int32_t> notWritten = 0;
    std::atomic<int32_t> writers = 2;
    const auto writeOften = [&](const EditorSettings& settings)
    {
        for (int32_t time = 0; time < Times; ++time)
        {
            notWritten += settings.write(file).has_value() ? 0 : 1;
        }

        --writers;
    };

    int32_t spoiled = 0;
    std::thread first(writeOften, std::cref(one));
    std::thread second(writeOften, std::cref(other));

    while (writers > 0)
    {
        const EditorSettings read = EditorSettings::read(file);
        spoiled += read == one || read == other ? 0 : 1;
    }

    first.join();
    second.join();
    CHECK_EQ(notWritten.load(), 0);
    CHECK_EQ(spoiled, 0);
    CHECK_EQ(MCEditorTestFiles::FilesIn(folder.Path()).size(), size_t{1});
}

/// <summary>A second editor on a game's folder doesn't open: each would write over the other's maps.</summary>
TEST_CASE_ISOLATED("Editor window: only one editor is open on a game's folder")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-second");
    MakeOwnMap(game);
    const std::map<std::string, std::string> before = MCEditorTestFiles::FilesIn(game.DataFolder());
    const std::filesystem::path script = Folder(game) / "window.txt";
    MCEditorTestFiles::WriteBytes(script, "menu File > Exit\n");
    const int folder = open(Folder(game).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    REQUIRE_EQ(flock(folder, LOCK_EX | LOCK_NB), 0);
    std::ostringstream said;
    CHECK_EQ(runEditorWindow({.script = script}, said), 1);
    CHECK(said.str().contains("The map editor is already open."));
    CHECK(MCEditorTestFiles::FilesIn(game.DataFolder()) == before);
    close(folder);
    CHECK_EQ(runEditorWindow({.script = script}, said), 0);
}

/// <summary>
/// An editor opened by a double click that found no game tells the map maker what to do, and names no folder: it was
/// told none.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a start that finds no game says to start the game first")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-no-game");
    const std::filesystem::path script = Folder(game) / "window.txt";
    MCEditorTestFiles::WriteBytes(script, "menu File > Exit\n");
    std::ostringstream said;
    CHECK_EQ(runEditorWindow({.isGameKnown = false, .script = script}, said), 1);
    CHECK_EQ(said.str(), "The map editor didn't find MechCommander Gold.\n\nStart the game first, then open the editor "
                         "again.\n");
}

/// <summary>
/// A script whose editor can't start, as its database can't be read, tells the message. An empty one has
/// no step at all to blame for the answer it doesn't have.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a script tells why the editor can't start before its first step")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-no-database");
    MCEditorTestFiles::WriteBytes(Folder(game) / "Teditor" / "FitAbl.db", "not a database");
    const std::filesystem::path script = Folder(game) / "window.txt";
    MCEditorTestFiles::WriteBytes(script, "");
    std::ostringstream said;
    CHECK_EQ(runEditorWindow({.script = script}, said), 1);
    CHECK(said.str().starts_with("message: "));
}

/// <summary>
/// A map's files for other players: Redux HD's own package and the original game's have what the editor's own code packs.
/// The map's files stay as they are, with nothing left beside them, and a place that can't be written to is said.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a map is written for other players, and its own files stay")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-distribution");
    MakeOwnMap(game);
    // What a mission's script includes.
    game.TakeUnitArchive();
    const std::string said = SaidBy(game, OpenOwnMap + "menu File > Write Distribution File...\n"
                                                       "click #distribution-author\n"
                                                       "type Somebody\n"
                                                       "file nowhere/mine.mcgmap\n"
                                                       "answer ok\n"
                                                       "click #ok\n"
                                                       "expect text #ok OK\n"
                                                       "file none\n"
                                                       "click #ok\n"
                                                       "file mine.mcgmap\n"
                                                       "click #ok\n"
                                                       "expect status Wrote mine.mcgmap.\n"
                                                       "menu File > Write Distribution File...\n"
                                                       "file \xce\xa9.mcgmap\n"
                                                       "click #ok\n"
                                                       "expect status Wrote \xce\xa9.mcgmap.\n"
                                                       "menu File > Write Distribution File...\n"
                                                       "click #distribution-kind\n"
                                                       "key Down\n"
                                                       "key Enter\n"
                                                       "file nowhere/mine.dpk\n"
                                                       "answer ok\n"
                                                       "click #ok\n"
                                                       "expect message can't be written\n"
                                                       "file mine.dpk\n"
                                                       "click #ok\n"
                                                       "expect status Wrote mine.dpk.\n");
    CHECK(said.contains("mine.mcgmap (Redux HD Maps (*.mcgmap))"));
    CHECK(said.contains("mine.dpk (MCX Distribution Files, for the original game (*.dpk))"));
    const auto read = [&](const std::string& file)
    {
        const auto package = MCMapPackage::Read(Folder(game) / file);
        REQUIRE(package.has_value());
        return *package;
    };

    const MCMapPackage::MCPackage own = read("mine.mcgmap");
    const MCMapPackage::MCPackage dpk = read("mine.dpk");
    CHECK(!own.List.Old);
    CHECK(dpk.List.Old);
    const std::regex leftOver(std::string(CopyName) + "|[.](rsp|new)$", std::regex::icase);

    for (const auto& [name, bytes] : MCEditorTestFiles::FilesIn(Folder(game)))
    {
        MCTest::Scope named(name);
        CHECK(!std::regex_search(name, leftOver));
    }

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
    REQUIRE(document.saveAll(game.MapPath(OwnMap), true));
    const CString name(std::string(OwnMap).c_str());
    const MapPackAsked asked = nextMapPack(name);
    CHECK_EQ(asked.author, "Somebody");
    REQUIRE(packMap(*document.map, name, asked, Folder(game) / "tools.mcgmap").has_value());
    CHECK_EQ(Different(FilesOf(own), FilesOf(read("tools.mcgmap"))), "");
    const std::map<std::string, std::string> packed = MCEditorTestFiles::FilesIn(Folder(game));
    REQUIRE(writeDpk(document, name, (Folder(game) / "tools.dpk").c_str()));
    CHECK_EQ(Different(WithoutCopyNames(FilesOf(dpk)), WithoutCopyNames(FilesOf(read("tools.dpk")))), "");

    // On a full disk the one there stays.
    const std::string written = MCEditorTestFiles::Bytes(Folder(game) / "tools.dpk");
    {
        const MCEditorTestFiles::FullDisk full(written.size() / 2);
        CHECK(!writeDpk(document, name, (Folder(game) / "tools.dpk").c_str()));
    }

    CHECK_EQ(MCEditorTestFiles::Bytes(Folder(game) / "tools.dpk"), written);
    CHECK_EQ(Different(packed, MCEditorTestFiles::FilesIn(Folder(game))), "tools.dpk\n");
}

/// <summary>
/// The disk is searched for the units' own scripts once a while, however often the window asks, and at once for a map that
/// changed; the problems are due a while after the map or its scripts change.
/// </summary>
TEST_CASE("Editor window: the units' scripts are looked for now and then, not with every movement of the mouse")
{
    constexpr uint64_t Start = 5000;
    constexpr uint64_t Round = 15;
    constexpr uint64_t Rounds = 400;
    ProblemsWatch watch;
    ProblemsState there{.map = {.changes = 1}};
    int32_t looks = 0;
    const auto isDue = [&](uint64_t now)
    {
        return watch.isDue(now, there.map,
                           [&]
                           {
                               ++looks;
                               return there;
                           });
    };

    // The times it was due, over the rounds from `start`.
    const auto dueFrom = [&](uint64_t start)
    {
        std::vector<uint64_t> due;

        for (uint64_t round = 0; round < Rounds; ++round)
        {
            if (const uint64_t now = start + round * Round; isDue(now))
            {
                due.push_back(now);
            }
        }

        return due;
    };

    CHECK(dueFrom(Start) == std::vector<uint64_t>{Start + ProblemsWatch::INTERVAL});
    CHECK_EQ(looks, static_cast<int32_t>(Rounds * Round / ProblemsWatch::INTERVAL));

    // Another program adds a script: seen at the next look.
    const uint64_t added = Start + Rounds * Round;
    there.scripts = {{.path = "lookout.abl", .stamp = {}}};
    const std::vector<uint64_t> due = dueFrom(added);
    REQUIRE_EQ(due.size(), size_t{1});
    CHECK(due.front() <= added + 2 * ProblemsWatch::INTERVAL);

    // A change of the map is seen at once.
    const uint64_t edited = added + Rounds * Round;
    looks = 0;
    CHECK(!isDue(edited));
    ++there.map.changes;
    CHECK(!isDue(edited + 1));
    CHECK(looks >= 1);
    CHECK(!isDue(edited + ProblemsWatch::INTERVAL));
    CHECK(isDue(edited + 1 + ProblemsWatch::INTERVAL));
}

/// <summary>
/// Find counts and steps through what's on the map as MapFind finds it, and goes with Esc; the Problems pane lists what the
/// editor's own check finds, and a line's piece is selected.
/// </summary>
TEST_CASE_ISOLATED("Editor window: Find and Problems show what the map has, and go to it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-find");
    MakeOwnMap(game);
    std::string sentence;
    size_t count = 0;

    {
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
        constexpr int32_t ControlCell = 180;
        MCEditorPlay::PutBuilding(*document.map, "Turret Control", ControlCell, ControlCell);
        REQUIRE(document.saveAll(game.MapPath(OwnMap), true));
        const MapProblems problems = document.findProblems();
        count = problems.list.size();
        REQUIRE(count > 0);
        sentence = problems.list.front().Sentence;
    }

    RunWindow(game, OpenOwnMap + std::format("menu Edit > Find...\n"
                                             "type drop\n"
                                             "expect text #find-count of 6\n"
                                             "key Enter\n"
                                             "expect text #find-count of 6\n"
                                             "click #find-text\n"
                                             "key Cmd+A\n"
                                             "type processing\n"
                                             "expect text #find-count 1 of 1\n"
                                             "key Cmd+A\n"
                                             "type nothing like it\n"
                                             "expect text #find-count No matches\n"
                                             "key Esc\n"
                                             "later 1\n"
                                             "expect text #map-problems {0}\n"
                                             "click #map-problems\n"
                                             "expect menu checked View > Problems\n"
                                             "click line #problems-list {1}\n"
                                             "expect text #problems-list line on\n"
                                             "expect menu on Edit > Cut\n"
                                             "key Down\n"
                                             "key Esc\n"
                                             "menu View > Problems\n"
                                             "expect menu on View > Problems\n",
                                             count, sentence.substr(0, sentence.find('\''))));
}

/// <summary>
/// Preview saves the map and starts the game on it; one that doesn't start is said, and a map with a problem that stops a
/// save starts none.
/// </summary>
TEST_CASE_ISOLATED("Editor window: Preview starts the game on the map once it's saved")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-preview");
    MakeOwnMap(game);
    const std::map<std::string, std::string> before = MCEditorWindowRun::FilesOf(game);
    std::vector<std::vector<std::string>> started;
    bool starts = true;
    const WindowOptions options{.startGame = [&](const std::vector<std::string>& words)
                                {
                                    started.push_back(words);
                                    return starts;
                                }};
    const std::string change = OpenOwnMap + std::string(PlaceHangar);
    CHECK_EQ(SaidBy(game, change + "menu Mission > Preview in Redux HD\nexpect status mine\n", options), "");
    REQUIRE_EQ(started.size(), size_t{1});
    CHECK_EQ(started.front().at(0), "--data");
    CHECK(std::filesystem::equivalent(started.front().at(1), Folder(game)));
    CHECK_EQ(started.front().at(2), "--preview-map");
    CHECK_EQ(started.front().at(3), OwnMap);
    CHECK(MCEditorWindowRun::FilesOf(game) != before);
    starts = false;
    CHECK(SaidBy(game, OpenOwnMap + "answer ok\nmenu Mission > Preview in Redux HD\n", options)
              .contains("can't be started."));
    REQUIRE_EQ(started.size(), size_t{2});
    starts = true;
    const std::string stopped = SaidBy(
        game,
        OpenOwnMap + "menu Edit > Select All\nanswer yes\nkey Delete\nanswer ok\nmenu Mission > Preview in Redux HD\n",
        options);
    CHECK_EQ(stopped,
             "message: If you erase this Processing Plant, objective Destroy Buildings will become invalid and "
             "will be deleted. Continue anyway?\n"
             "message: A multiplayer mission requires at least one objective for each team. Currently Team 1 has 0 "
             "objectives and Team 2 has 1 objectives.\n");
    CHECK_EQ(started.size(), size_t{2});
}

/// <summary>
/// The Save box lists the maps, not the working files of the cell display beside them: Windows' short name of one can be
/// another map's file, which deleting its line would take.
/// </summary>
TEST_CASE_ISOLATED("Editor window: the Save box lists no working file of the cell display")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-save-list");
    MakeOwnMap(game);

    for (const char* name : {"other.fit", "other~working.fit"})
    {
        MCEditorTestFiles::WriteBytes(game.TerrainFolder() / name, "");
    }

    const std::string open = OpenOwnMap + "menu File > Save As...\nclick line #save-list other\n";
    CHECK_EQ(SaidBy(game, open + "key Esc\n"), "");
    const std::filesystem::path script = Folder(game) / "window.txt";
    MCEditorTestFiles::WriteBytes(script, open + "click line #save-list other~working\n");
    std::ostringstream said;
    CHECK_EQ(runEditorWindow({.script = script}, said), 1);
    CHECK(said.str().contains("there is no line #save-list other~working in the window"));
}

#endif
