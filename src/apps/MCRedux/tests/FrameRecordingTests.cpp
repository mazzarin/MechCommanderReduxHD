#include "stdafx.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCFakeReports.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCKeyBindings.h"
#include "main/MCFrameRecording.h"
#include "main/MCTelemetry.h"
#include "platform/MCFileSystem.h"
#include "../MCTelemetryBackend.h"
#include "platform/MCDisplay.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "gui/MCGuiGlobals.h"
#include "update/MCUpdateJson.h"

#include <miniz.h>

#include <fstream>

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
}

TEST_CASE_ISOLATED("game: PROBE a frame log's cost")
{
    REQUIRE(MCTestGame::Available());
    GRenderer = static_cast<int>(MCRendererKind::Software);
    GUnlimitedFrames = true;
    MCTestGame::BootOptions.WindowWidth = 1600;
    MCTestGame::BootOptions.WindowHeight = 900;
    REQUIRE(MCTestGame::StartMission(1));
    MCInput::Display()->SetVSync(false);
    constexpr int32_t Modes = 3;
    constexpr const char* Names[Modes] = {"no log", "log", "log, every frame written"};
    const std::unique_ptr<MCTelemetry::MCBackend> backend = MCMakeTelemetryBackend(std::filesystem::temp_directory_path(), "https://reports.invalid"); double cpu[Modes] = {}; int32_t rounds[Modes] = {};
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "probe-frames.log";
    std::vector<double> all[Modes];
    for (int32_t round = 0; round < 12; round++)
    {
        const int32_t mode = (round + round / Modes) % Modes;
        if (mode != 0) { REQUIRE(MCFrameLog::Open(file)); }
        constexpr int32_t Warm = 10;
        constexpr int32_t Frames = 150;
        std::vector<double> times;
        MCTelemetry::MCProcessorTimes used;
        for (int32_t i = 0; i < Warm + Frames; i++)
        {
            if (i == Warm) { used = backend->ProcessorTimes(); }
            const auto start = Clock::now();
            if (mode == 2) { MCFrameLog::Note("probe"); }
            MCTestGame::RunFrame(FrameSeconds);
            MCFrameLog::NextFrame(60.0, false);
            if (i >= Warm) { times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count()); }
        }
        const double thread = std::chrono::duration<double, std::milli>(backend->ProcessorTimes().Since(used).Thread.value_or(std::chrono::nanoseconds{})).count() / Frames;
        cpu[mode] += thread; rounds[mode]++;
        MCFrameLog::WaitForWrites();
        MCFrameLog::Close();
        all[mode].insert(all[mode].end(), times.begin(), times.end());
        std::ranges::sort(times);
        std::cout << std::format("PROBE round {:2} {:24} median {:.3f} ms, the thread's own {:.3f}\n", round, Names[mode], times[times.size() / 2], thread);
    }
    for (int32_t mode = 0; mode < Modes; mode++)
    {
        double sum = 0.0;
        for (const double ms : all[mode]) { sum += ms; }
        std::ranges::sort(all[mode]);
        std::cout << std::format("PROBE all {:24} mean {:.3f}, median {:.3f}, p95 {:.3f} ms, the thread's own mean {:.3f}\n", Names[mode], sum / all[mode].size(), all[mode][all[mode].size() / 2], all[mode][all[mode].size() * 95 / 100], cpu[mode] / rounds[mode]);
    }
    std::cout << std::format("PROBE last log {} bytes for 160 frames\n", std::filesystem::file_size(file));
}
