#include "stdafx.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCFakeReports.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSmackerWindow.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenFlow.h"
#include "iface/MCKeyBindings.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCSavesMenu.h"
#include "main/MCFrameRecording.h"
#include "main/MCTelemetry.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "update/MCUpdateJson.h"

#include <miniz.h>

#include <cstdio>
#include <fstream>
#include <thread>

#ifdef _WIN32
#include <share.h>
#endif

// The player's own frame log (main/MCFrameRecording): its key in the menus and in a battle, its time over both, its end by
// itself, its file, and its way to the reports' server once no battle runs.

namespace
{
    using namespace MCReportsTest;
    using Clock = std::chrono::steady_clock;
    constexpr float FrameSeconds = 1.0f / 60.0f;

    /// <summary>The logs' folder's files that end in <paramref name="extension"/>, in order.</summary>
    std::vector<std::filesystem::path> LogFiles(std::string_view extension)
    {
        std::vector<std::filesystem::path> files;

        if (std::filesystem::exists(MCFrameRecording::Folder()))
        {
            for (const auto& entry : std::filesystem::directory_iterator(MCFrameRecording::Folder()))
            {
                if (entry.path().extension() == extension)
                {
                    files.push_back(entry.path());
                }
            }
        }

        std::ranges::sort(files);
        return files;
    }

    std::string TextOf(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        REQUIRE(file.is_open());
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    /// <summary>What <paramref name="packed"/> (zlib in base64) holds.</summary>
    std::string Unpacked(std::string_view packed, size_t size)
    {
        const std::vector<uint8_t> bytes = MCUpdateJson::Base64(packed, "log");
        std::string text(size, '\0');
        mz_ulong length = static_cast<mz_ulong>(size);
        REQUIRE_EQ(mz_uncompress(reinterpret_cast<uint8_t*>(text.data()), &length, bytes.data(),
                                 static_cast<mz_ulong>(bytes.size())),
                   MZ_OK);
        text.resize(length);
        return text;
    }

    /// <summary>The logs' folder without the files earlier tests left, the tests' clock put back at the end.</summary>
    class MCLogsStage
    {
    public:
        MCLogsStage()
        {
            Clear();
            MCFrameRecording::SetClockForTests([this] { return Now; });
        }

        ~MCLogsStage()
        {
            MCFrameRecording::Stop();
            MCFrameRecording::SetClockForTests(nullptr);
            Clear();
        }

        MCLogsStage(const MCLogsStage&) = delete;
        MCLogsStage& operator=(const MCLogsStage&) = delete;

        Clock::time_point Now = Clock::now();

    private:
        static void Clear()
        {
            std::error_code error;
            std::filesystem::remove_all(MCFrameRecording::Folder(), error);
        }
    };

    /// <summary>Presses alt+L, FRAME LOG's key, as a player does.</summary>
    void PressFrameLog()
    {
        MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_L);
    }

    /// <summary>The words over the window with the log at <paramref name="time"/> (the key as this system names it).</summary>
    std::string WordsAt(std::string_view time)
    {
        return std::format("Frame log {} {} stops it.", time, MCFrameRecording::KeyLabel());
    }

    /// <summary>
    /// A file no other can read for the scope's length: held as a scanner or a backup holds one on Windows, its reading
    /// not allowed elsewhere.
    /// </summary>
    class MCHeldFile
    {
    public:
        explicit MCHeldFile(std::filesystem::path path) : _Path(std::move(path))
        {
#ifdef _WIN32
            _Held.reset(_wfsopen(_Path.c_str(), L"rb", _SH_DENYRW));
            REQUIRE(_Held != nullptr);
#else
            std::filesystem::permissions(_Path, std::filesystem::perms::none);
#endif
            REQUIRE(!std::ifstream(_Path, std::ios::binary).is_open());
        }

        ~MCHeldFile()
        {
#ifndef _WIN32
            std::error_code error;
            std::filesystem::permissions(
                _Path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, error);
#endif
        }

        MCHeldFile(const MCHeldFile&) = delete;
        MCHeldFile& operator=(const MCHeldFile&) = delete;

    private:
        std::filesystem::path _Path;
#ifdef _WIN32
        std::unique_ptr<std::FILE, decltype(&std::fclose)> _Held{nullptr, &std::fclose};
#endif
    };

    /// <summary>Runs a second of frames.</summary>
    void RunFrames()
    {
        constexpr int32_t Frames = 60;

        for (int32_t frame = 0; frame < Frames; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>Runs frames until <paramref name="done"/>, a few seconds at most.</summary>
    bool FramesUntil(const std::function<bool()>& done)
    {
        constexpr auto Most = std::chrono::seconds(10);
        const Clock::time_point start = Clock::now();

        while (!done() && Clock::now() - start < Most)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        return done();
    }
}

/// <summary>
/// A log is sent without the labels under the mouse, which can name a player, and packed small. --frame-log <file> packs that
/// one too and prints how long it took: a player's log on a slow PC.
/// </summary>
TEST_CASE("frame log: what's sent leaves out the labels under the mouse, and unpacks to the rest")
{
    const std::string log = std::format("game: 0.9.6\nframe 1 16.60 ms (usual 16.60)\n    present     2.00\n"
                                        "    * {0} 'SOMEONE/Shadow Cat J'\n    * flow: the main menu\n    + quads: 3\n"
                                        "    * {0} ''",
                                        MCFrameLog::LabelNote);
    const std::string sent = MCFrameRecording::Sendable(log);
    CHECK_EQ(sent, std::string("game: 0.9.6\nframe 1 16.60 ms (usual 16.60)\n    present     2.00\n"
                               "    * flow: the main menu\n    + quads: 3\n"));
    CHECK_EQ(MCFrameRecording::Sendable(""), std::string());

    std::string repeated;

    for (int i = 0; i < 1000; i++)
    {
        repeated += sent;
    }

    const std::expected<std::string, std::string> packed = MCFrameRecording::Packed(repeated);
    REQUIRE(packed.has_value());
    CHECK(packed->size() * 10 < repeated.size());
    CHECK(packed->starts_with('e'));
    CHECK(Unpacked(*packed, repeated.size()) == repeated);

    if (const std::optional<std::string_view> file = MCTest::Option("frame-log"); file.has_value())
    {
        const std::string whole = TextOf(MCFileSystem::FromUtf8(*file));
        const Clock::time_point start = Clock::now();
        const std::string kept = MCFrameRecording::Sendable(whole);
        const Clock::time_point left = Clock::now();
        const std::expected<std::string, std::string> small = MCFrameRecording::Packed(kept);
        const Clock::time_point end = Clock::now();
        REQUIRE(small.has_value());
        const auto ms = [](Clock::duration took) { return std::chrono::duration<double, std::milli>(took).count(); };
        std::cout << std::format("  {} bytes, {} without the labels ({:.1f} ms), packed to {} ({:.1f} ms)\n",
                                 whole.size(), kept.size(), ms(left - start), small->size(), ms(end - left));
    }
}

/// <summary>
/// FRAME LOG's key in the menus: a log starts, its time over the screen, and ends by itself after five minutes; its file
/// stays, and it's sent once, packed, to the reports' server while they're on; REPORTS off, none waits to be sent.
/// </summary>
TEST_CASE_ISOLATED("game: the frame log's key starts a log over the menus, which ends by itself and is sent once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCLogsStage stage;
    MCFakeReports reports;
    MCTestGame::RunFrame(FrameSeconds);
    CHECK_EQ(MCFrameRecording::Words(), std::string());

    // REPORTS off: a log of the player's own.
    PressFrameLog();
    REQUIRE(MCFrameRecording::Running());
    CHECK(MCFrameLog::Enabled());
    CHECK_EQ(MCFrameRecording::Words(), WordsAt("0:00"));
    stage.Now += std::chrono::seconds(84);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK_EQ(MCFrameRecording::Words(), WordsAt("1:24"));
    MCScreenInput::SaveWindowShot("frame_log_menus");
    PressFrameLog();
    CHECK(!MCFrameRecording::Running());
    CHECK(!MCFrameLog::Enabled());
    CHECK_EQ(MCFrameRecording::Words(), std::string());
    REQUIRE_EQ(LogFiles(".log").size(), size_t{1});
    CHECK(TextOf(LogFiles(".log").front()).contains("\ngame: "));
    CHECK(LogFiles(".unsent").empty());
    std::filesystem::remove(LogFiles(".log").front());

    // On: it ends by itself, and goes.
    StartReporting(reports);
    PressFrameLog();
    REQUIRE(MCFrameRecording::Running());
    CHECK_EQ(LogFiles(".unsent").size(), size_t{1});
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(reports.Log->Requests.empty());
    stage.Now += MCFrameRecording::Longest;
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(!MCFrameRecording::Running());
    REQUIRE(FramesUntil([&reports] { return !reports.Log->Requests.empty(); }));
    const auto& [path, body] = reports.Log->Requests.front();
    CHECK_EQ(path, std::string("report"));
    CHECK(body.contains(R"("kind":"frames")"));
    CHECK(body.contains(R"("vsync":)"));
    constexpr std::string_view LogKey = R"("log":")";
    const size_t at = body.find(LogKey) + LogKey.size();
    const std::string log = TextOf(LogFiles(".log").front());
    CHECK(Unpacked(std::string_view(body).substr(at, body.find('"', at) - at), log.size()) ==
          MCFrameRecording::Sendable(log));
    reports.Reply(0, HttpOk, R"({"ok":true})");
    CHECK(LogFiles(".unsent").empty());
    CHECK_EQ(LogFiles(".log").size(), size_t{1});
    RunFrames();
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});
}

/// <summary>
/// In a battle: the key starts and stops a log with its time over the battlefield, and nothing is packed or sent until the
/// battle is over. One the server didn't take waits for the next start, and one made under an ID since dropped never goes.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a battle's frame log is sent only after the battle, and one not taken waits for the next start")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    MCLogsStage stage;
    MCFakeReports reports;
    StartReporting(reports);
    PressFrameLog();
    REQUIRE(MCFrameRecording::Running());
    stage.Now += std::chrono::seconds(7);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK_EQ(MCFrameRecording::Words(), WordsAt("0:07"));
    MCScreenInput::SaveWindowShot("frame_log_battle");
    PressFrameLog();
    REQUIRE(!MCFrameRecording::Running());
    RunFrames();
    CHECK(reports.Log->Requests.empty());
    CHECK_EQ(LogFiles(".unsent").size(), size_t{1});

    // The battle over (as MCGuiSystem's loop then says): it goes, and the server is busy.
    constexpr bool OutOfBattle = false;
    const auto sent = [&reports]
    {
        MCFrameRecording::Tend(OutOfBattle);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return !reports.Log->Requests.empty();
    };

    constexpr int32_t MostTries = 10000;

    for (int32_t tries = 0; tries < MostTries && !sent(); tries++)
    {
    }

    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Reply(0, ServerError);
    CHECK_EQ(LogFiles(".unsent").size(), size_t{1});
    MCFrameRecording::Tend(OutOfBattle);
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});

    // Started again: tried again, and taken.
    reports.Log->Requests.clear();
    reports.Log->Replies.clear();
    MCFrameRecording::StartAgainForTests();

    for (int32_t tries = 0; tries < MostTries && !sent(); tries++)
    {
    }

    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Reply(0, HttpOk);
    CHECK(LogFiles(".unsent").empty());

    // One made under another ID (REPORTS off since) is never sent.
    std::ofstream(MCFrameRecording::Folder() / "2026-01-01 00-00-00.log") << "frame 1\n";
    std::ofstream(MCFrameRecording::Folder() / "2026-01-01 00-00-00.unsent") << "another";
    MCFrameRecording::StartAgainForTests();
    static_cast<void>(sent());
    CHECK(LogFiles(".unsent").empty());

    // Nor one whose ID goes as it's packed: REPORTS off and on again, under a new one.
    std::ofstream(MCFrameRecording::Folder() / "2026-01-01 00-00-00.unsent") << MCTelemetry::ReportingId();
    MCFrameRecording::StartAgainForTests();
    static_cast<void>(sent());
    CHECK_EQ(LogFiles(".unsent").size(), size_t{1});

    for (const int32_t on : {0, 1})
    {
        GReports = on;
        MCTelemetry::Chosen();
    }

    static_cast<void>(sent());
    CHECK(LogFiles(".unsent").empty());
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});

    // Nor one deleted once it's packed, before its turn to go.
    constexpr auto LongerThanPacking = std::chrono::milliseconds(200);
    std::ofstream(MCFrameRecording::Folder() / "2026-01-01 00-00-00.unsent") << MCTelemetry::ReportingId();
    MCFrameRecording::StartAgainForTests();
    static_cast<void>(sent());
    REQUIRE_EQ(LogFiles(".unsent").size(), size_t{1});
    std::this_thread::sleep_for(LongerThanPacking);
    REQUIRE(std::filesystem::remove(MCFrameRecording::Folder() / "2026-01-01 00-00-00.log"));
    static_cast<void>(sent());
    CHECK(LogFiles(".unsent").empty());
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});
}

/// <summary>
/// A log, or the file that marks it to be sent, that another program holds as its turn comes waits for the next start; the
/// logs after it go. One whose log the player deleted waits no more. Red before: the mark was removed, the log never sent.
/// </summary>
TEST_CASE_ISOLATED("game: a frame log another program holds for a moment is sent at a later start")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCLogsStage stage;
    MCFakeReports reports;
    StartReporting(reports);
    std::filesystem::create_directories(MCFrameRecording::Folder());
    const auto file = [](std::string_view name, std::string_view extension)
    { return MCFrameRecording::Folder() / (std::string(name) + std::string(extension)); };
    const auto write = [&file](std::string_view name)
    {
        std::ofstream(file(name, ".log")) << "frame " << name << "\n";
        std::ofstream(file(name, ".unsent")) << MCTelemetry::ReportingId();
    };

    // The next start: the first log it sends goes, the server taking it.
    const auto startAgain = [&reports]
    {
        reports.Log->Requests.clear();
        reports.Log->Replies.clear();
        MCFrameRecording::StartAgainForTests();
        REQUIRE(FramesUntil([&reports] { return !reports.Log->Requests.empty(); }));
        reports.Reply(0, HttpOk);
    };

    constexpr std::string_view Deleted = "2026-01-01 00-00-00";
    constexpr std::string_view Held = "2026-01-02 00-00-00";
    constexpr std::string_view After = "2026-01-03 00-00-00";

    for (const std::string_view extension : {".log", ".unsent"})
    {
        const MCTest::Scope scope(extension);

        for (const std::string_view name : {Deleted, Held, After})
        {
            write(name);
        }

        std::filesystem::remove(file(Deleted, ".log"));

        {
            const MCHeldFile held(file(Held, extension));
            startAgain();
            CHECK(LogFiles(".unsent") == std::vector{file(Held, ".unsent")});
        }

        if (!LogFiles(".unsent").empty())
        {
            startAgain();
        }

        CHECK(LogFiles(".unsent").empty());
    }
}

/// <summary>
/// The five minutes are up during a full-screen movie, which runs none of the menus' callbacks: the log ends then, in the
/// game's own loop. Red before: it went on to the movie's end.
/// </summary>
TEST_CASE_ISOLATED("game: a frame log ends at its five minutes during a full-screen movie too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr auto Between = std::chrono::milliseconds(5);
    REQUIRE(MCTestGame::StartLogistics());
    MCLogsStage stage;
    MCTestGame::RunFrame(FrameSeconds);
    PressFrameLog();
    REQUIRE(MCFrameRecording::Running());
    REQUIRE_EQ(GuiSystem().StartSmackerMovie("data\\movies\\PILOT00A.smk"), 0);
    REQUIRE(GuiSystem().SmackerWindow != nullptr);
    stage.Now += MCFrameRecording::Longest;
    // Looked at from the loop's own messages, a few milliseconds apart, until the log or the movie ends.
    bool endedInMovie = false;
    MCInput::SetEventLayer(
        [&endedInMovie](const SDL_Event&)
        {
            const bool movie = GuiSystem().SmackerWindow != nullptr;

            if (!MCFrameRecording::Running() || !movie)
            {
                endedInMovie = endedInMovie || (movie && !MCFrameRecording::Running());
                MCInput::PostQuitMessage(0);
            }

            return true;
        });

    {
        const std::jthread events(
            [Between](const std::stop_token& stop)
            {
                while (!stop.stop_requested())
                {
                    std::this_thread::sleep_for(Between);
                    SDL_Event event{};
                    event.type = SDL_EVENT_USER;
                    SDL_PushEvent(&event);
                }
            });
        GuiSystem().Run();
    }

    MCInput::SetEventLayer({});
    CHECK(endedInMovie);
}

/// <summary>
/// FRAME LOG's key while a text box is typed in: one the box types (the keypad's too), edits or submits with stays the
/// box's; any other (ALT+L, a function key, Ctrl+Alt with a letter) starts and stops a log there too. Red before: Backspace started a log and took no letter.
/// </summary>
TEST_CASE_ISOLATED("game: a text box keeps its keys from FRAME LOG's binding, which works in it by any other key")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t BackspaceKey = 0x0e;
    constexpr uint32_t LetterKey = 0x10;
    constexpr uint32_t KeypadKey = 0x4f;
    constexpr uint32_t FunctionKey = 0x57;
    constexpr uint32_t PasteKey = 0x2f;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGame::RunWhileChanging(FrameSeconds);
    MCMenuScreens::LeaveCampaign();
    MCTestGame::RunWhileChanging(FrameSeconds);
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Save()));
    MCTestGame::RunWhileChanging(FrameSeconds);
    REQUIRE(MCSavesMenu::Screen().has_value());
    const MCSavesScreen& screen = MCSavesMenu::Screen()->get();
    const std::string name = screen.Name();
    REQUIRE(!name.empty());
    MCLogsStage stage;
    const auto bind = [](uint32_t key)
    {
        MCKeyBindings::MCKeyTable keys = MCKeyBindings::Defaults();
        MCKeyBindings::Bind(keys, MCKeyCommand::FrameLog, key);
        MCKeyBindings::SetPlayer(keys);
    };

    bind(BackspaceKey);
    MCScreenInput::RealKey(SDL_SCANCODE_END);
    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
    CHECK(!MCFrameRecording::Running());
    CHECK_EQ(screen.Name(), name.substr(0, name.size() - 1));

    bind(LetterKey);
    MCScreenInput::RealKey(SDL_SCANCODE_Q);
    CHECK(!MCFrameRecording::Running());

    bind(KeypadKey);
    MCScreenInput::RealKey(SDL_SCANCODE_KP_1, SDL_KMOD_NUM);
    CHECK(!MCFrameRecording::Running());

    bind(FunctionKey);
    MCScreenInput::RealKey(SDL_SCANCODE_F11);
    CHECK(MCFrameRecording::Running());
    MCScreenInput::RealKey(SDL_SCANCODE_F11);
    CHECK(!MCFrameRecording::Running());

    // AltGr+L, a letter on some keyboards, with FRAME LOG on Alt+L.
    MCKeyBindings::SetPlayer(MCKeyBindings::Defaults());
    MCScreenInput::RealChord(SDL_SCANCODE_RALT, SDL_KMOD_RALT, SDL_SCANCODE_L);
    CHECK(!MCFrameRecording::Running());

    // Ctrl+Alt+V, which pastes nothing.
    bind(PasteKey | KeyCtrl | KeyAlt);
    MCScreenInput::RealKey(SDL_SCANCODE_V, SDL_KMOD_LCTRL | SDL_KMOD_LALT);
    CHECK(MCFrameRecording::Running());
    MCScreenInput::RealKey(SDL_SCANCODE_V, SDL_KMOD_LCTRL | SDL_KMOD_LALT);
    CHECK(!MCFrameRecording::Running());

    MCKeyBindings::SetPlayer(MCKeyBindings::Defaults());
    PressFrameLog();
    CHECK(MCFrameRecording::Running());
    PressFrameLog();
    CHECK(!MCFrameRecording::Running());

    // Out of the box the key is FRAME LOG's again.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunWhileChanging(FrameSeconds);
    bind(BackspaceKey);
    MCScreenInput::RealKey(SDL_SCANCODE_BACKSPACE);
    CHECK(MCFrameRecording::Running());
    MCKeyBindings::SetPlayer(MCKeyBindings::Defaults());
}
