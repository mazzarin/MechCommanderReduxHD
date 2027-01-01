#include "stdafx.h"
#include "../MCMemorySystem.h"
#include "../MCTelemetryBackend.h"
#include "MCMenusPictures.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "fakes/MCFakeMemorySystem.h"
#include "fakes/MCFakeReports.h"
#include "platform/MCManualClock.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiStartup.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCUpdateDisplay.h"
#include "lib/MCFatal.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCDriverNotice.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCReportsNotice.h"
#include "logistics/MCMenuDialog.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCHdSettings.h"
#include "main/MCLogistics.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "main/MCTelemetry.h"
#include "mission/MCMission.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCGpuLimits.h"
#include "platform/MCInput.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCSdlHandle.h"
#include "platform/MCVulkanShaders.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "update/MCContentList.h"
#include "update/MCInstalled.h"
#include "update/MCUpdateDisk.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <cstring>
#include <fstream>

// The reports (main/MCTelemetry.h), with a stand-in for the app's backend: nothing sent before the player has seen
// what the reports hold, the question where the law wants consent first (the system's own region, or the server's),
// the notice elsewhere; reports at the end of each qualifying match or mission; the last run's crash with its
// black box; a file the campaign's load refused, at once, saying why; the card the game draws on, as
// the system says it (a stand-in's, and this platform's own); the copy's content release, and the release due while it
// plays the art it has; and the main menu's notice and question (logistics/MCReportsNotice.h).

namespace
{
    using namespace MCReportsTest;
    using MCTelemetry::MCPrompt;
    constexpr double FrameMilliseconds = 16.0;

    /// <summary>Plays <paramref name="seconds"/> of 16 ms frames, every tenth one 40 ms (a hitch).</summary>
    void Play(double seconds)
    {
        constexpr int32_t hitchEvery = 10;
        constexpr double hitchMilliseconds = 40.0;
        double played = 0.0;

        for (int32_t frame = 0; played < seconds; frame++)
        {
            const double milliseconds = frame % hitchEvery == hitchEvery - 1 ? hitchMilliseconds : FrameMilliseconds;
            MCTelemetry::Frame(milliseconds);
            played += milliseconds / 1000.0;
        }
    }

    /// <summary>Plays <paramref name="seconds"/> of 16 ms frames, each throwing <paramref name="share"/> of the HD weather's pieces.</summary>
    void PlayWeather(double seconds, float share)
    {
        for (double played = 0.0; played < seconds; played += FrameMilliseconds / 1000.0)
        {
            MCTelemetry::WeatherDrawn(share);
            MCTelemetry::Frame(FrameMilliseconds);
        }
    }

    /// <summary>Whether <paramref name="json"/> holds <paramref name="part"/>.</summary>
    bool Holds(std::string_view json, std::string_view part)
    {
        return json.find(part) != std::string_view::npos;
    }

    /// <summary>
    /// Raises <paramref name="error"/>, one of the game's own error boxes, as a player's game does: its process ends there,
    /// here by the tests' hook.
    /// </summary>
    void StopsOn(const std::function<void()>& error)
    {
        struct MCStopped
        {
        };

        MCFatalHook = [](std::string_view) { throw MCStopped{}; };
        bool stopped = false;

        try
        {
            error();
        }
        catch (const MCStopped&)
        {
            stopped = true;
        }

        MCFatalHook = nullptr;
        CHECK(stopped);
    }

    /// <summary>
    /// reports.cfg as a build before there were IDs left it once the player had seen the notice, with what it still had to
    /// send (<paramref name="pending"/>'s lines).
    /// </summary>
    void WriteLegacyState(std::string_view pending = {})
    {
        std::ofstream file(MCTest::SettingsFolder() / StateFile);
        REQUIRE(file << "FITini\r\n[Reports]\r\nl Seen=1\r\n" << pending << "\r\nFITend\r\n");
    }

    /// <summary>The copy's ID <paramref name="report"/> holds, or nothing.</summary>
    std::string IdOf(std::string_view report)
    {
        constexpr std::string_view key = R"("id":")";
        const size_t at = report.find(key);

        if (at == std::string_view::npos)
        {
            return {};
        }

        const size_t start = at + key.size();
        return std::string(report.substr(start, report.find('"', start) - start));
    }
}

TEST_CASE("reports: without a backend nothing is measured, asked or sent")
{
    MCTelemetry::SetBackend(nullptr);
    MCTelemetry::Start();
    MCTelemetry::Frame(FrameMilliseconds);
    CHECK(!MCTelemetry::Available());
    CHECK(!MCTelemetry::Reporting());
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
}

TEST_CASE("reports: the law where the player is decides the question or the notice, and nothing is sent first")
{
    // The system's own region in the EEA: the question, with nothing sent, not even the region's question.
    {
        MCFakeReports reports;
        reports.Log->Countries = {"US", "DE"};
        MCTelemetry::Start();
        CHECK(MCTelemetry::Prompt() == MCPrompt::Ask);
        CHECK(reports.Log->Requests.empty());
        CHECK(!MCTelemetry::Reporting());
    }

    // Elsewhere the server says where the request came from: the notice, or the question.
    for (const auto& [reply, prompt] : std::to_array<std::pair<std::string_view, MCPrompt>>({
             {R"({"country":"US","ask":false})", MCPrompt::Notice},
             {R"({ "country" : "BR", "ask" : false })", MCPrompt::Notice},
             {R"({"country":"GB","ask":false})", MCPrompt::NoticeWithId},
             {R"({"country":"CH","ask":false})", MCPrompt::NoticeWithId},
             {R"({"country":"KR","ask":false})", MCPrompt::Ask},
             {R"({"country":"CA","ask":true})", MCPrompt::Ask},
             {R"({"country":"XX","ask":false})", MCPrompt::Ask},
             {R"({"ask":false})", MCPrompt::Ask},
             {"not json", MCPrompt::Ask},
         }))
    {
        MCFakeReports reports;
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK_EQ(reports.Log->Requests[0].first, std::string("region"));
        CHECK(reports.Log->Requests[0].second.empty());
        CHECK(MCTelemetry::Prompt() == MCPrompt::None);
        reports.Reply(0, HttpOk, std::string(reply));
        CHECK(MCTelemetry::Prompt() == prompt);
    }

    // Only the plain notice calls the reports anonymous; the UK's and the question name their ID.
    constexpr std::string_view anonymous = "anonymous";
    CHECK(Holds(ReportsText(MCPrompt::Notice), anonymous));
    CHECK(!Holds(ReportsText(MCPrompt::NoticeWithId), anonymous));
    CHECK(!Holds(ReportsText(MCPrompt::Ask), anonymous));
    CHECK(Holds(ReportsText(MCPrompt::NoticeWithId), "random ID"));

    // No answer: nothing shows, and the next start asks again.
    MCFakeReports reports;
    MCTelemetry::Start();
    reports.Reply(0, 0);
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
    reports.Restart();
    MCTelemetry::Start();
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});
}

TEST_CASE("reports: the player's answer is kept; a no is never asked again, and REPORTS chosen in HD OPTIONS is final")
{
    MCFakeReports reports;
    reports.Log->Countries = {"FR"};
    MCTelemetry::Start();
    REQUIRE(MCTelemetry::Prompt() == MCPrompt::Ask);
    MCTelemetry::Answered(false);
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
    CHECK_EQ(GReports, 0);
    CHECK(!MCTelemetry::Reporting());

    reports.Restart();
    MCTelemetry::Start();
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
    CHECK(reports.Log->Requests.empty());

    // Turned on in HD OPTIONS: reports go, with no question.
    GReports = 1;
    MCTelemetry::Chosen();
    CHECK(MCTelemetry::Reporting());
    reports.Restart();
    MCTelemetry::Start();
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
    CHECK(MCTelemetry::Reporting());

    // DEFAULTS and ORIGINAL leave the player's answer.
    const std::vector<int32_t> settings = MCHdSettings::Now();
    MCHdSettings::UseOriginal();
    CHECK_EQ(GReports, 1);
    MCHdSettings::UseDefaults();
    CHECK_EQ(GReports, 1);
    MCHdSettings::Restore(settings);
}

TEST_CASE("reports: one minimal open per run after both consent and the opening screen")
{
    MCFakeReports reports;
    reports.Log->Countries = {"DE"};
    MCTelemetry::Start();
    MCTelemetry::OpeningScreenShown();
    CHECK(reports.Log->Requests.empty());
    MCTelemetry::Answered(true);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& opened = reports.Log->Requests.front().second;
    CHECK(Holds(opened, R"("kind":"open")"));
    CHECK(!IdOf(opened).empty());
    CHECK(!Holds(opened, "machine"));
    CHECK(!Holds(opened, "settings"));
    CHECK(!Holds(opened, "play"));
    MCTelemetry::OpeningScreenShown();
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());
    MCTelemetry::OpeningScreenShown();
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});
    GReports = 0;
    MCTelemetry::Chosen();
    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::OpeningScreenShown();
    CHECK(reports.Log->Requests.empty());
}

TEST_CASE("reports: a region reply after REPORTS was chosen in HD OPTIONS shows nothing, and changes nothing")
{
    MCFakeReports reports;
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    MCTelemetry::Chosen();
    CHECK(reports.Log->Withdrawn.front().stop_requested());
    reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
    MCTelemetry::Answered(true);
    CHECK_EQ(GReports, 0);
    CHECK(!MCTelemetry::Reporting());
}

TEST_CASE("reports: a match of two minutes or more is reported at its end, with its frame times and players")
{
    MCFakeReports reports;
    StartReporting(reports);

    // A match left in its first minute counts for nothing.
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(4, true);
    Play(60.0);
    MCTelemetry::PlayEnded();
    MCTelemetry::Frame(0.0);
    CHECK(reports.Log->Requests.empty());

    // The load's frame isn't play (a load takes a frame of its own), and a mission's path is cut to its name.
    MCTelemetry::Frame();
    MCTelemetry::PlayLoading("missions\\mc2mp_01", true);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    MCTelemetry::PlayStarted(4, true);
    MCTelemetry::Frame();
    Play(130.0);
    MCTelemetry::PlayerLost();
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK_EQ(reports.Log->Requests[0].first, std::string("report"));
    const std::string& report = reports.Log->Requests[0].second;
    CHECK(report.starts_with(R"j({"v":1,"kind":"match","first":true,"platform":"mac","app":"0.2.1 (468)")j"));
    CHECK(Holds(report, R"("model":"MacBookAir10,1","cpu":"Apple M1","performanceCores":4,"efficiencyCores":4)"));
    CHECK(Holds(report, R"("gpuCores":7,"memoryGb":8,"system":"26.5")"));
    CHECK(Holds(report, R"("p50":16.50,"p95":40.50,"p99":40.50,"worst":40.00)"));
    CHECK(Holds(report, R"("moviesBehind":0,"weatherThinnedMinutes":0.00,"weatherLeast":1.00)"));
    CHECK(Holds(report, R"("thermal":2,"battery":true,"lowPower":false)"));
    CHECK(Holds(report, R"("mission":"mc2mp_01","players":4,"server":true,"playersLost":1)"));
    CHECK(Holds(report, R"("settings":{"HDArt":)"));
    CHECK(!Holds(report, "Reports"));
    CHECK(reports.Log->PowerReads > 0);

    // Once one is taken, the next isn't a new player's first.
    reports.Reply(0, HttpOk);
    MCTelemetry::PlayLoading("mc2mp_02", true);
    MCTelemetry::PlayStarted(2, false);
    Play(130.0);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, R"("first":false)"));
}

/// <summary>
/// Port-only (Redux HD): a match's report has its network's part. The server's: the round trips to each guest (the
/// median, the slow end, the worst, how many), in the order of their figures, never who. A guest's: the round trips to
/// its host, its way there, and how long its move orders took to be answered and to be seen. What was sent before the
/// battle began isn't counted, nor what comes once a guest has taken the match over; a match with nothing measured says
/// nothing of it, and single player's report never does.
/// </summary>
TEST_CASE(
    "reports: a match's report has its round trips, its way to the host and its orders' times, and no player's ID")
{
    using std::chrono::milliseconds;
    constexpr double Seconds = 130.0;
    constexpr uint32_t FirstGuest = 0x0badcafe;
    constexpr uint32_t SecondGuest = 7;
    constexpr uint64_t NanosecondsPerSecond = 1'000'000'000;
    MCTestContextScope scope;
    MCManualClock& clock = scope.Context().SetClock(std::make_unique<MCManualClock>());
    MCFakeReports reports;
    StartReporting(reports);

    // The server's. A message from before the battle began, acknowledged in it, says how long a load took.
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(3, true);
    clock.Advance(2 * NanosecondsPerSecond);
    MCTelemetry::RoundTrip(FirstGuest, milliseconds(5), true);
    MCTelemetry::MatchBegan(true, MCTelemetry::MCMatchRoute::Unknown);
    clock.Advance(NanosecondsPerSecond);
    MCTelemetry::RoundTrip(FirstGuest, milliseconds(1500), true);
    clock.Advance(9 * NanosecondsPerSecond);

    // 1 to 100 ms, and one past the five seconds the histogram tells apart.
    for (int32_t took = 1; took <= 100; took++)
    {
        MCTelemetry::RoundTrip(FirstGuest, milliseconds(took), true);
    }

    MCTelemetry::RoundTrip(SecondGuest, milliseconds(40), true);
    MCTelemetry::RoundTrip(SecondGuest, milliseconds(7300), true);
    Play(Seconds);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second,
                R"("network":{"roundTrips":[{"count":100,"p50":50,"p95":95,"worst":100},)"
                R"({"count":2,"p50":40,"p95":7300,"worst":7300}]})"));
    CHECK(!Holds(reports.Log->Requests[0].second, std::to_string(FirstGuest)));

    // A guest's, the host's start coming before its own play began. Once it has taken the match over (its messages go to
    // guests), nothing more is counted.
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::MatchBegan(false, MCTelemetry::MCMatchRoute::Launcher);
    MCTelemetry::PlayStarted(3, false);
    clock.Advance(10 * NanosecondsPerSecond);
    MCTelemetry::RoundTrip(FirstGuest, milliseconds(212), false);
    MCTelemetry::RoundTrip(FirstGuest, milliseconds(230), false);
    MCTelemetry::RoundTrip(FirstGuest, milliseconds(208), false);
    MCTelemetry::RoundTrip(SecondGuest, milliseconds(12), true);
    MCTelemetry::OrderAnswered(milliseconds(390));
    MCTelemetry::OrderAnswered(milliseconds(420));
    MCTelemetry::OrderMoved(milliseconds(655));
    Play(Seconds);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second,
                R"("network":{"route":"launcher","roundTrips":[{"count":3,"p50":212,"p95":230,"worst":230}],)"
                R"("orderAnswers":{"count":2,"p50":390,"p95":420},"orderMoves":{"count":1,"p50":655,"p95":655}})"));

    // Nothing of the last match in the next, nor in one with nothing measured; and none in single player's.
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    MCTelemetry::MatchBegan(true, MCTelemetry::MCMatchRoute::Unknown);
    Play(Seconds);
    MCTelemetry::PlayEnded();
    MCTelemetry::PlayLoading("mc2_01", false);
    MCTelemetry::PlayStarted(1, false);
    MCTelemetry::MatchBegan(false, MCTelemetry::MCMatchRoute::Network);
    Play(Seconds);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{4});
    CHECK(!Holds(reports.Log->Requests[2].second, "network"));
    CHECK(!Holds(reports.Log->Requests[3].second, "network"));
}

TEST_CASE("reports: play is timed by the time awake, and the time the player sees no frame isn't counted")
{
    MCFakeReports reports;
    StartReporting(reports);
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    MCTelemetry::Frame();

    // 130 s of 16 ms frames by the time awake.
    constexpr std::chrono::milliseconds frame(16);
    constexpr int32_t frames = 130'000 / 16;
    constexpr int32_t asleep = 100;
    constexpr int32_t unseen = 200;

    for (int32_t i = 0; i < frames; i++)
    {
        if (i == asleep)
        {
            // The machine asleep through a frame: the wall clock runs on, the time awake doesn't.
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
        }

        reports.Log->Awake += frame;
        MCTelemetry::Frame();

        if (i == unseen)
        {
            // Half an hour of frames the player didn't see (the window minimized): the first seen after measures
            // nothing.
            for (int32_t hidden = 0; hidden < 100; hidden++)
            {
                reports.Log->Awake += std::chrono::seconds(18);
                MCTelemetry::Unseen();
            }

            MCTelemetry::Frame();
        }
    }

    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& report = reports.Log->Requests[0].second;
    CHECK(Holds(report, R"("minutes":2.17,)"));
    CHECK(Holds(report, R"("p50":16.50,"p95":16.50,"p99":16.50,"worst":16.00)"));
}

TEST_CASE("reports: a stretch says how long a frame log was being written, a mission's kept over a restart")
{
    constexpr std::chrono::milliseconds Frame(20);
    constexpr int32_t FramesAMinute = 3000;
    MCFakeReports reports;
    StartReporting(reports);
    // <minutes> of a mission's frames, by the game's own loop.
    const auto play = [&reports, Frame](int32_t minutes)
    {
        for (int32_t i = 0; i < minutes * FramesAMinute; i++)
        {
            reports.Log->Awake += Frame;
            MCTelemetry::Frame();
        }
    };

    const auto mission = [&play](bool logged)
    {
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);
        MCTelemetry::Frame();
        play(3);

        if (logged)
        {
            const MCScratchFolder folder("mc_tests_reports", "frame-log");
            REQUIRE(MCFrameLog::Open(folder.Path() / "frames.log"));
            play(1);
            MCFrameLog::Close();
        }

        MCTelemetry::PlayEnded();
    };

    mission(false);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second,
                R"("loggedMinutes":0.00,"workP50":20.50,"workP95":20.50,"loadSeconds")"));
    reports.Reply(0, HttpOk);

    mission(true);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, R"("play":{"count":1,"minutes":4.00,)"));
    CHECK(Holds(reports.Log->Requests[1].second,
                R"("loggedMinutes":1.00,"workP50":20.50,"workP95":20.50,"loadSeconds")"));
    reports.Reply(1, ServerError);

    reports.Restart();
    MCTelemetry::Start();
    mission(false);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":2,"minutes":7.00,)"));
    CHECK(Holds(reports.Log->Requests[0].second,
                R"("loggedMinutes":1.00,"workP50":20.50,"workP95":20.50,"loadSeconds")"));
}

TEST_CASE(
    "reports: a battle says the machine's memory available, on average and at the least, kept over a restart, and "
    "nothing where the system can't say")
{
    constexpr uint64_t Megabyte = uint64_t{1} << 20;
    // Just past 12 of the readings, which come every 5 s of play.
    constexpr double Stretch = 60.1;
    MCFakeReports reports;
    StartReporting(reports);
    const auto system = std::make_shared<MCFakeMemorySystem>();
    const MCFakeMemoryScope scope(system);
    // A mission with <first> MB available in its first half and <second> in its other.
    const auto mission = [&system](uint64_t first, uint64_t second)
    {
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);

        for (const uint64_t megabytes : {first, second})
        {
            system->Available = megabytes * Megabyte;
            PlayWeather(Stretch, 1.0f);
        }

        MCTelemetry::PlayEnded();
    };

    mission(3000, 1000);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("lowPower":false,"freeMemoryMb":2000,"leastFreeMemoryMb":1000})"));
    reports.Reply(0, ServerError);

    // Unsent, and the game started again: with the next mission's.
    reports.Restart();
    MCTelemetry::Start();
    mission(4000, 4000);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":2,)"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("lowPower":false,"freeMemoryMb":3000,"leastFreeMemoryMb":1000})"));
    reports.Reply(0, HttpOk);

    // A system that can't say (a Mac's): nothing, never a 0.
    MCTelemetry::PlayLoading("mis0101", false);
    MCTelemetry::PlayStarted(1, false);
    system->Available.reset();
    PlayWeather(2 * Stretch, 1.0f);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, R"("lowPower":false})"));
    CHECK(!Holds(reports.Log->Requests[1].second, "freeMemory"));
}

TEST_CASE("reports: Windows and Linux say the machine's memory available")
{
    const std::shared_ptr<MCMemoryRoom::MCSystem> system = MCMakeMemorySystem();
    REQUIRE(system != nullptr);
    const std::optional<uint64_t> available = system->AvailableBytes();
#if defined(_WIN32) || defined(__linux__)
    REQUIRE(available.has_value());
#endif

    if (available.has_value())
    {
        CHECK(*available > 0);
        CHECK(*available < system->TotalBytes());
    }
}

TEST_CASE("reports: an internet game's link is reported as it ends, with no address, and at most 32 a run")
{
    MCFakeReports reports;
    using MCTelemetry::MCLinkEnd;
    using std::chrono::milliseconds;

    // Nothing before the player has seen what the reports hold.
    MCTelemetry::LinkEnded({});
    CHECK(reports.Log->Requests.empty());

    StartReporting(reports);
    MCTelemetry::LinkEnded({.Guest = true,
                            .Opened = true,
                            .Path = MCIceLink::Path::Relay,
                            .Setup = milliseconds(840),
                            .Open = milliseconds(90'000),
                            .Carried = {.BytesSent = 123'456, .BytesReceived = 7'890, .RoundTrip = milliseconds(64)},
                            .Here = {.Host = true, .Reflexive = true},
                            .There = {.Host = true, .Reflexive = true, .Relay = true},
                            .End = MCLinkEnd::Closed});
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK_EQ(reports.Log->Requests[0].first, std::string("report"));
    const std::string& report = reports.Log->Requests[0].second;
    CHECK(report.starts_with(R"j({"v":1,"kind":"link","first":true,"platform":"mac","app":"0.2.1 (468)")j"));
    CHECK(Holds(report, R"("model":"MacBookAir10,1")"));
    CHECK(Holds(report, R"("link":{"role":"guest","opened":true,"path":"relay","setupMs":840,"openMinutes":1.50,)"
                        R"("bytesSent":123456,"bytesReceived":7890,"rttMs":64,"here":"host,srflx",)"
                        R"("there":"host,srflx,relay","end":"closed"}})"));
    CHECK(!Holds(report, R"("play")"));

    // A link that never opened has no path and no time open; no round trip measured, none said.
    MCTelemetry::LinkEnded({.Setup = milliseconds(15'000), .End = MCLinkEnd::NoPath});
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second,
                R"("link":{"role":"host","opened":false,"setupMs":15000,"openMinutes":0.00,"bytesSent":0,)"
                R"("bytesReceived":0,"here":"","there":"","end":"noPath"}})"));

    // A stranger with the game's code can open link after link: the reports stop at 32 a run.
    constexpr int32_t manyLinks = 40;
    constexpr size_t mostLinks = 32;

    for (int32_t i = 0; i < manyLinks; i++)
    {
        MCTelemetry::LinkEnded({.End = MCLinkEnd::GuestLeft});
    }

    CHECK_EQ(reports.Log->Requests.size(), mostLinks);
}

/// <summary>
/// Port-only (Redux HD): REPORTS turned on in Preferences sends nothing until ACCEPT (MCTelemetry::Chosen), whatever ends
/// or is refused meanwhile, a room's network going on under the screen. Red before: a link's end, a player kept out over
/// the game's data and a refused load each went, under no ID, and CANCEL couldn't take them back. Once accepted they go,
/// and at the next start with nothing asked again.
/// </summary>
TEST_CASE("reports: REPORTS turned on in Preferences sends nothing before ACCEPT, and everything after")
{
    const auto somethingOfEach = []
    {
        MCTelemetry::LinkEnded({.End = MCTelemetry::MCLinkEnd::GuestLeft});
        MCTelemetry::DataRefused({.Mission = "mc2mp_01"});
        MCTelemetry::LoadRefused({.Reason = MCTelemetry::MCLoadRefusal::BattleUnread, .Kind = "battle"});
    };

    constexpr size_t Each = 3;
    MCFakeReports reports;
    reports.Log->Countries = {"FR"};
    MCTelemetry::Start();
    MCTelemetry::Answered(false);

    // Turned on, and CANCEL.
    GReports = 1;
    CHECK(!MCTelemetry::Reporting());
    somethingOfEach();
    CHECK(reports.Log->Requests.empty());
    GReports = 0;
    somethingOfEach();
    CHECK(reports.Log->Requests.empty());

    // Turned on, and ACCEPT: all go from here, and none of what came before.
    GReports = 1;
    somethingOfEach();
    MCTelemetry::Chosen();
    CHECK(MCTelemetry::Reporting());
    CHECK(reports.Log->Requests.empty());
    somethingOfEach();
    REQUIRE_EQ(reports.Log->Requests.size(), Each);
    const std::string id = IdOf(reports.Log->Requests.front().second);
    CHECK(!id.empty());

    // Accepted by an earlier run: from the start.
    reports.Restart();
    MCTelemetry::Start();
    CHECK(MCTelemetry::Reporting());
    somethingOfEach();
    REQUIRE_EQ(reports.Log->Requests.size(), Each);

    for (const auto& [path, report] : reports.Log->Requests)
    {
        CHECK_EQ(IdOf(report), id);
    }
}

/// <summary>
/// Port-only (Redux HD): what hadn't gone yet as the player turned REPORTS off went after it all the same, a crash's report
/// too: on Linux behind a report the server was slow to answer, on the others while the server was being reached. It's
/// withdrawn as the no is accepted, not before (CANCEL takes it back), and what comes once REPORTS is on again goes.
/// </summary>
TEST_CASE("reports: what's still to go as REPORTS is turned off is withdrawn, a crash's report too")
{
    constexpr size_t Sent = 3;
    const MCTelemetry::MCLink link = {.End = MCTelemetry::MCLinkEnd::GuestLeft};
    MCFakeReports reports;
    StartReporting(reports);
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::OpeningScreenShown();
    MCTelemetry::LinkEnded(link);
    REQUIRE_EQ(reports.Log->Requests.size(), Sent);
    CHECK(Holds(reports.Log->Requests.front().second, R"("kind":"crash")"));
    const auto withdrawn = [&reports]
    { return std::ranges::count_if(reports.Log->Withdrawn, [](const auto& token) { return token.stop_requested(); }); };
    GReports = 0;
    CHECK_EQ(withdrawn(), 0);
    MCTelemetry::Chosen();
    CHECK_EQ(withdrawn(), static_cast<ptrdiff_t>(Sent));

    GReports = 1;
    MCTelemetry::Chosen();
    MCTelemetry::LinkEnded(link);
    REQUIRE_EQ(reports.Log->Requests.size(), Sent + 1);
    CHECK(!reports.Log->Withdrawn.back().stop_requested());
}

/// <summary>
/// Port-only (Redux HD): a battle's save refused says the build that made it, and where its battle didn't read, in the
/// save format's own names.
/// </summary>
TEST_CASE("reports: a refused battle's save says the build that made it and the part of its battle that didn't read")
{
    using MCTelemetry::MCLoadRefusal;
    MCFakeReports reports;
    StartReporting(reports);
    MCTelemetry::LoadRefused({.Reason = MCLoadRefusal::BattleUnread,
                              .Kind = "battle",
                              .Player = true,
                              .Save = {.Format = 1,
                                       .MadeVersion = "0.9.2",
                                       .MadeCommit = "46967488a",
                                       .Quick = false,
                                       .Fault = "doesntFit",
                                       .Section = "pilot 3",
                                       .Field = "MoveOrders.GlobalPath.0.GoalDoor"}});
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second,
                R"("load":{"reason":"battleUnread","file":"battle","player":true,"format":1,"made":"0.9.2",)"
                R"("commit":"46967488a","quick":false,"fault":"doesntFit","section":"pilot 3",)"
                R"("field":"MoveOrders.GlobalPath.0.GoalDoor"}})"));
}

/// <summary>
/// Port-only (Redux HD): a mission's ground the GPU's driver refused is reported as it happens, whether a later try put it
/// up or none did.
/// </summary>
TEST_CASE(
    "reports: a mission's ground the driver refused is reported, with its words, the tries and whether it went up")
{
    using MCTelemetry::MCLoadRefusal;
    MCFakeReports reports;
    StartReporting(reports);
    MCTelemetry::LoadRefused(
        {.Reason = MCLoadRefusal::Ground,
         .Driver = MCTelemetry::DriverError("the uploads: vkQueueSubmit VK_ERROR_OUT_OF_DEVICE_MEMORY"),
         .Tries = 2,
         .Up = true});
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second,
                R"("load":{"reason":"ground","file":"","player":false,)"
                R"("driver":"vkQueueSubmit VK_ERROR_OUT_OF_DEVICE_MEMORY","tries":2,"up":true}})"));
}

TEST_CASE("reports: a refused load is reported at once, saying why and what was read of it, and the black box notes it")
{
    using MCTelemetry::MCLoadRefusal;
    MCFakeReports reports;

    // Nothing before the player has seen what the reports hold.
    MCTelemetry::LoadRefused({.Reason = MCLoadRefusal::Unopened, .Kind = "sav", .Player = true});
    CHECK(reports.Log->Requests.empty());

    StartReporting(reports);
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV"};
    MCTelemetry::LoadRefused({.Reason = MCLoadRefusal::Components,
                              .Kind = "sav",
                              .Player = true,
                              .Bytes = 52'480,
                              .Packets = 31,
                              .Planet = 0,
                              .Mission = 7,
                              .Scenarios = 71,
                              .At = 37,
                              .Entries = 50});
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK_EQ(reports.Log->Requests[0].first, std::string("report"));
    const std::string& report = reports.Log->Requests[0].second;
    CHECK(report.starts_with(R"j({"v":1,"kind":"load","first":true,"platform":"mac","app":"0.2.1 (468)")j"));
    CHECK(Holds(report, R"("load":{"reason":"components","file":"sav","player":true,"bytes":52480,"packets":31,)"
                        R"("planet":0,"mission":7,"scenarios":71,"at":37,"entries":50}})"));

    // What wasn't read isn't said: a game's own file that wasn't there.
    MCTelemetry::LoadRefused({.Reason = MCLoadRefusal::Unopened, .Kind = "pkk"});
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, R"("load":{"reason":"unopened","file":"pkk","player":false}})"));

    // A loop of refusals: the reports stop at 10 a run.
    constexpr int32_t manyLoads = 15;
    constexpr size_t mostLoads = 10;

    for (int32_t i = 0; i < manyLoads; i++)
    {
        MCTelemetry::LoadRefused({.Reason = MCLoadRefusal::MissionPast, .Kind = "sav", .Player = true});
    }

    CHECK_EQ(reports.Log->Requests.size(), mostLoads);

    // The run then crashed: its black box says what the loads did.
    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& crash = reports.Log->Requests[0].second;
    CHECK(Holds(crash, R"("kind":"crash")"));
    CHECK(Holds(crash, " load refused: components\""));
    CHECK(Holds(crash, " load refused: unopened\""));
    CHECK(Holds(crash, " load refused: missionPast\""));
}

TEST_CASE("reports: each says the card the game draws on as the system says it then, and nothing of one it can't say")
{
    constexpr uint64_t QuarterGb = uint64_t{1} << 28;
    constexpr std::string_view DeviceName = "Test GPU";
    const MCTelemetry::MCRefusedLoad load{.Reason = MCTelemetry::MCLoadRefusal::Unopened, .Kind = "pkk"};
    MCFakeReports reports;
    StartReporting(reports);
    const auto system = std::make_shared<MCFakeMemorySystem>();
    const MCFakeMemoryScope scope(system);
    const std::vector<std::pair<std::string, std::string>>& sent = reports.Log->Requests;

    {
        // A card of its own (a PC's): its memory, and the budget DXGI gives the game there.
        system->Budget = 29 * QuarterGb;
        system->OwnBytes = 32 * QuarterGb;
        const MCMemoryRoom::MCReader renderer{std::string(DeviceName)};
        MCTelemetry::LoadRefused(load);
        REQUIRE_EQ(sent.size(), size_t{1});
        CHECK(Holds(sent[0].second, R"("system":"26.5","cardMemoryGb":8.00,"gpuBudgetGb":7.25,"sharedMemory":false})"));
        CHECK_EQ(system->AskedName, std::string(DeviceName));

        // Apple silicon's: the machine's memory, Metal's working set, and no memory of the card's own.
        system->SharesMemory = true;
        system->OwnBytes.reset();
        system->Budget = 21 * QuarterGb;
        MCTelemetry::LoadRefused(load);
        REQUIRE_EQ(sent.size(), size_t{2});
        CHECK(Holds(sent[1].second, R"("system":"26.5","gpuBudgetGb":5.25,"sharedMemory":true})"));

        // A card the system can't speak for (no answer, or a budget of 0): nothing of it, never a 0.
        system->Reports = false;
        MCTelemetry::LoadRefused(load);
        system->Reports = true;
        system->Budget = 0;
        MCTelemetry::LoadRefused(load);
        REQUIRE_EQ(sent.size(), size_t{4});
        CHECK(Holds(sent[2].second, R"("system":"26.5"})"));
        CHECK(Holds(sent[3].second, R"("system":"26.5"})"));
    }

    // The renderer gone (the CPU draws): its device is asked no more.
    system->Budget = 29 * QuarterGb;
    const int reads = system->CardReads;
    MCTelemetry::LoadRefused(load);
    REQUIRE_EQ(sent.size(), size_t{5});
    CHECK((system->CardReads == reads || system->AskedName != DeviceName));
}

namespace
{
    /// <summary>The content releases of the copy in the content's tests: release 8 installed, release 9's due.</summary>
    constexpr uint64_t InstalledRelease = 8;
    constexpr uint64_t DueRelease = 9;
    /// <summary>The program the copy runs (0.7.0, say), and a later one.</summary>
    constexpr uint64_t RunningProgram = 1001;
    constexpr uint64_t LaterProgram = 1002;

    /// <summary>
    /// A copy's game folder of the test's own, for its due note; its content left out of the reports again at the
    /// test's end.
    /// </summary>
    class MCReportedCopy
    {
    public:
        explicit MCReportedCopy(std::string_view name) : _Folder("reports-content", name) {}

        ~MCReportedCopy() { MCTelemetry::SetContent(std::nullopt); }

        MCReportedCopy(const MCReportedCopy&) = delete;
        MCReportedCopy& operator=(const MCReportedCopy&) = delete;

        /// <summary>
        /// <paramref name="release"/>'s content noted due to programs from <paramref name="lowestProgram"/> on, as a
        /// game that installed the program alone leaves it (0.6.8 installing 0.7.0).
        /// </summary>
        void NoteDue(uint64_t release, uint64_t lowestProgram)
        {
            REQUIRE(MCInstalled::NoteDue(*_Disk, _Folder.Path(), {.Release = release, .LowestProgram = lowestProgram})
                        .has_value());
        }

        /// <summary>
        /// The game started on the copy with <paramref name="release"/> installed (0: none, no record), of it
        /// <paramref name="sets"/>.
        /// </summary>
        void Start(uint64_t release, std::set<std::string, std::less<>> sets = {})
        {
            MCInstalled::MCRecord record;
            record.Release = release;
            record.Sets = std::move(sets);
            MCTelemetry::SetContent(MCTelemetry::ContentOf(*_Disk, _Folder.Path(), record, RunningProgram));
        }

    private:
        MCScratchFolder _Folder;
        std::unique_ptr<MCUpdateDisk> _Disk = MakeDisk();
    };

    /// <summary>A refused load's report, which goes at once.</summary>
    const MCTelemetry::MCRefusedLoad ContentLoad{.Reason = MCTelemetry::MCLoadRefusal::Unopened, .Kind = "pkk"};
}

TEST_CASE("reports: each says the copy's content release and the release due, while the game plays the art it has and "
          "the new art downloads")
{
    MCFakeReports reports;
    StartReporting(reports);
    const std::vector<std::pair<std::string, std::string>>& sent = reports.Log->Requests;
    MCReportedCopy copy("due");

    // 0.6.8 installed this program alone, noting release 9's content due to it: the game plays release 8's art.
    copy.NoteDue(DueRelease, RunningProgram);
    copy.Start(InstalledRelease);
    MCTelemetry::LoadRefused(ContentLoad);
    REQUIRE_EQ(sent.size(), size_t{1});
    CHECK(Holds(sent[0].second, R"(},"content":{"release":8,"due":9},"load":{)"));

    // A match's report says it too.
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    Play(130.0);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(sent.size(), size_t{2});
    CHECK(Holds(sent[1].second, R"("content":{"release":8,"due":9},"display":{)"));
}

TEST_CASE("reports: with no release due, each says the copy's content release alone")
{
    MCFakeReports reports;
    StartReporting(reports);
    const std::vector<std::pair<std::string, std::string>>& sent = reports.Log->Requests;
    MCReportedCopy copy("none-due");

    // No note.
    copy.Start(InstalledRelease);
    MCTelemetry::LoadRefused(ContentLoad);

    // A note for a later program, which this one isn't: it plays the files it has, and is offered the update again.
    copy.NoteDue(DueRelease, LaterProgram);
    copy.Start(InstalledRelease);
    MCTelemetry::LoadRefused(ContentLoad);

    // The release noted due installed.
    copy.NoteDue(DueRelease, RunningProgram);
    copy.Start(DueRelease);
    MCTelemetry::LoadRefused(ContentLoad);

    REQUIRE_EQ(sent.size(), size_t{3});
    CHECK(Holds(sent[0].second, R"("content":{"release":8},"load":{)"));
    CHECK(Holds(sent[1].second, R"("content":{"release":8},"load":{)"));
    CHECK(Holds(sent[2].second, R"("content":{"release":9},"load":{)"));
}

TEST_CASE("reports: each says the size of the HD art the copy has, and nothing of it without HD art")
{
    MCFakeReports reports;
    StartReporting(reports);
    const std::vector<std::pair<std::string, std::string>>& sent = reports.Log->Requests;
    MCReportedCopy copy("art-size");
    const std::string game(MCContentList::GameSet);
    const std::string full(MCContentList::HdSet);
    const std::string twoX(MCContentList::Hd2xSet);

    // The 2x set is the world's art over the full set's rest, so a copy with it has both.
    for (const auto& sets : std::vector<std::set<std::string, std::less<>>>{{game, full}, {game, full, twoX}, {game}})
    {
        copy.Start(InstalledRelease, sets);
        MCTelemetry::LoadRefused(ContentLoad);
    }

    REQUIRE_EQ(sent.size(), size_t{3});
    CHECK(Holds(sent[0].second, R"("content":{"release":8,"artScale":3},"load":{)"));
    CHECK(Holds(sent[1].second, R"("content":{"release":8,"artScale":2},"load":{)"));
    CHECK(Holds(sent[2].second, R"("content":{"release":8},"load":{)"));
}

TEST_CASE("reports: a copy with no installed record says nothing of its content")
{
    MCFakeReports reports;
    StartReporting(reports);
    const std::vector<std::pair<std::string, std::string>>& sent = reports.Log->Requests;
    MCReportedCopy copy("no-record");

    // Nothing installed (a first start's copy, or a build that updates no content), a note due or not.
    copy.Start(0);
    MCTelemetry::LoadRefused(ContentLoad);
    copy.NoteDue(DueRelease, RunningProgram);
    copy.Start(0);
    MCTelemetry::LoadRefused(ContentLoad);
    REQUIRE_EQ(sent.size(), size_t{2});

    for (const std::pair<std::string, std::string>& request : sent)
    {
        CHECK(Holds(request.second, R"(},"load":{)"));
        CHECK(!Holds(request.second, "content"));
    }
}

/// <summary>
/// The personal build: a report made with this platform's real backend (MCTelemetryMac.mm, MCTelemetryWin.cpp) and
/// memory system (MCMemorySystemMac.mm, MCMemorySystemWin.cpp) says the card SDL's GPU device runs on, as the system
/// says it; the report's computer printed, a sample of what this machine sends. Skipped without a GPU, or on Windows
/// where DXGI says nothing of the device (a build machine's, drawing in software).
/// </summary>
TEST_CASE_ISOLATED("reports: a report says the card SDL's GPU device runs on, as this platform says it")
{
    constexpr std::string_view UnusedServer = "https://reports.invalid";
    constexpr std::string_view MachineKey = R"("machine":{)";

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        MCTest::ReportSkip(std::format("no video: {}", SDL_GetError()));
        return;
    }

    std::shared_ptr<SDL_GPUDevice> device =
        MCGpuLimits::MakeDevice(MCVulkanShaders::Format, MCVulkanShaders::Driver, MCGpuLimits::MCDevices::Any);

    if (device == nullptr)
    {
        MCTest::ReportSkip(std::format("no GPU device: {}", SDL_GetError()));
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return;
    }

    const char* const name =
        SDL_GetStringProperty(SDL_GetGPUDeviceProperties(device.get()), SDL_PROP_GPU_DEVICE_NAME_STRING, "");
    REQUIRE(name != nullptr);

    {
        MCMemoryRoom::SetSystem(MCMakeMemorySystem());
        const MCMemoryRoom::MCReader renderer{std::string(name)};
        const std::optional<MCMemoryRoom::MCCard> card = MCMemoryRoom::DrawnCard();
        MCFakeReports reports;
        const auto backend = MCMakeTelemetryBackend(MCFileSystem::UserRoot(), UnusedServer);
        REQUIRE(backend != nullptr);
        reports.Log->Machine = backend->Machine();
        StartReporting(reports);
        MCTelemetry::LoadRefused({.Reason = MCTelemetry::MCLoadRefusal::Unopened, .Kind = "pkk"});
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        const std::string& report = reports.Log->Requests[0].second;
        const size_t at = report.find(MachineKey);
        REQUIRE(at != std::string::npos);
        std::cout << std::format("  {}: {}\n", name, report.substr(at, report.find('}', at) - at + 1));

#ifdef _WIN32
        if (!card.has_value())
        {
            std::cout << std::format("  (skipped: DXGI says nothing of {})\n", name);
        }
#endif

#if defined(__APPLE__) && defined(__aarch64__)
        // Apple silicon: the machine's memory, Metal's working set, and nothing of a card's own.
        REQUIRE(card.has_value());
        CHECK(Holds(report, R"("sharedMemory":true})"));
        CHECK(!Holds(report, "cardMemoryGb"));
#endif

        if (card.has_value())
        {
            CHECK(card->Budget > 0);
            CHECK(Holds(report, R"("gpuBudgetGb":)"));
            CHECK(Holds(report, card->SharesMemory ? R"("sharedMemory":true)" : R"("sharedMemory":false)"));
            CHECK_EQ(Holds(report, R"("cardMemoryGb":)"), card->OwnBytes.has_value());
        }
        else
        {
            CHECK(!Holds(report, "gpuBudgetGb"));
        }
    }

    MCMemoryRoom::SetSystem(nullptr);
    device.reset();
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

TEST_CASE("reports: each qualifying mission is reported, with unsent play recovered after a restart")
{
    MCFakeReports reports;
    StartReporting(reports);
    // A mission of 130 s, the HD weather thrown at <weather> in its first 30.
    const auto mission = [](float weather = 1.0f)
    {
        constexpr double weatherSeconds = 30.0;
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);
        PlayWeather(weatherSeconds, weather);
        Play(100.0);
        MCTelemetry::PlayEnded();
    };

    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("kind":"missions")"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":1,)"));
    CHECK(!Holds(reports.Log->Requests[0].second, "mis0101"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("weatherThinnedMinutes":0.00,"weatherLeast":1.00)"));
    reports.Reply(0, HttpOk);

    constexpr float thinned = 0.6f;
    mission(thinned);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, R"("play":{"count":1,)"));
    CHECK(Holds(reports.Log->Requests[1].second, R"("weatherThinnedMinutes":0.50,"weatherLeast":0.60)"));
    reports.Reply(1, ServerError);

    reports.Restart();
    MCTelemetry::Start();
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":2,)"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("weatherThinnedMinutes":0.50,"weatherLeast":0.60)"));

    // The newer mission is acknowledged first. Quit before the earlier two get a reply.
    mission();
    reports.Reply(1, HttpOk);
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Start();
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":3,)"));
    GReports = 0;
    MCTelemetry::Chosen();
    GReports = 1;
    MCTelemetry::Chosen();
    reports.Reply(0, ServerError);
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, R"("play":{"count":1,)"));
}

TEST_CASE("reports: re-enabling a disabled legacy install starts with a fresh identity and no old missions")
{
    // Older builds could keep a weekly tally, or just a movie stutter from before the first mission.
    for (const std::string_view pending : {"b FirstSent=True\r\nl Missions=1\r\nf Seconds=140", "l MoviesBehind=1"})
    {
        MCFakeReports reports;
        WriteLegacyState(pending);
        MCTelemetry::Start();
        REQUIRE(!MCTelemetry::Reporting());
        GReports = 1;
        MCTelemetry::Chosen();
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);
        Play(130.0);
        MCTelemetry::PlayEnded();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        const std::string& report = reports.Log->Requests.front().second;
        CHECK(Holds(report, R"("first":true)"));
        CHECK(Holds(report, R"("play":{"count":1,)"));
        CHECK(Holds(report, R"("moviesBehind":0)"));
    }
}

TEST_CASE("reports: the first mission after an update sends the play before it under its version, then its own")
{
    MCFakeReports reports;
    StartReporting(reports);
    constexpr double missionSeconds = 130.0;
    const auto mission = []
    {
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);
        Play(missionSeconds);
        MCTelemetry::PlayEnded();
    };

    const auto sent = [&](size_t index, std::string_view app, int32_t count)
    {
        const std::string& report = reports.Log->Requests[index].second;
        CHECK(Holds(report, std::format(R"("app":"{}")", app)));
        CHECK(Holds(report, std::format(R"("play":{{"count":{},)", count)));
    };

    constexpr std::string_view before = "0.2.1 (468)";
    constexpr std::string_view after = "0.2.2 (470)";

    // The second mission fails to send and is still pending at the update.
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Reply(0, HttpOk);
    reports.Log->Now += SecondsPerDay;
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    reports.Reply(1, ServerError);

    // Updated: the game starts again as a later version, and its first mission, a day on, sends the kept one under the
    // version it was played on, then its own.
    reports.Log->AppVersion = std::string(after);
    reports.Restart();
    MCTelemetry::Start();
    reports.Log->Now += SecondsPerDay;
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    sent(0, before, 1);
    sent(1, after, 1);

    // A failed old-version report never contributes minutes to the new version.
    reports.Reply(0, ServerError);
    reports.Reply(1, HttpOk);
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{3});
    sent(2, after, 1);
}

TEST_CASE("reports: each holds the copy's random ID, the same after a restart; REPORTS off drops it, on makes another")
{
    constexpr size_t idDigits = 32;
    MCFakeReports reports;
    StartReporting(reports);
    const auto matchId = [&reports]
    {
        MCTelemetry::PlayLoading("mc2mp_01", true);
        MCTelemetry::PlayStarted(2, true);
        Play(130.0);
        MCTelemetry::PlayEnded();
        REQUIRE(!reports.Log->Requests.empty());
        return IdOf(reports.Log->Requests.back().second);
    };

    const std::string first = matchId();
    CHECK_EQ(first.size(), idDigits);
    CHECK(std::ranges::all_of(first, [](char digit) { return std::isxdigit(digit) && !std::isupper(digit); }));

    reports.Restart();
    MCTelemetry::Start();
    CHECK_EQ(matchId(), first);

    GReports = 0;
    MCTelemetry::Chosen();
    GReports = 1;
    MCTelemetry::Chosen();
    const std::string next = matchId();
    CHECK_EQ(next.size(), idDigits);
    CHECK(next != first);
}

TEST_CASE("reports: the last run's crash is sent at the next start with its black box; a clean quit leaves none")
{
    MCFakeReports reports;
    StartReporting(reports);
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV",
                                              .Frames = {"MechCommander Redux +0x1a2b MCMover::Update + 52"}};
    MCTelemetry::PlayLoading("mc2mp_03", true);
    MCTelemetry::PlayStarted(3, false);
    MCTelemetry::MessageIn(22, 64);
    constexpr int32_t updates = 3;

    for (int32_t i = 0; i < updates; i++)
    {
        MCTelemetry::MessageOut(25, 100);
        MCTelemetry::MessageIn(31, 20);
    }

    MCTelemetry::PlayerLost();
    Play(30.0);

    // The game crashed: the next start sends it.
    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& report = reports.Log->Requests[0].second;
    CHECK(Holds(report, R"("kind":"crash")"));
    CHECK(Holds(report, R"j("app":"0.2.1 (468)")j"));
    CHECK(Holds(report,
                R"("what":"EXC_BAD_ACCESS SIGSEGV","frames":["MechCommander Redux +0x1a2b MCMover::Update + 52"])"));
    CHECK(Holds(report, R"("phase":"match","mission":"mc2mp_03","players":3,"server":false,"playersLost":1)"));
    CHECK(Holds(report, " in 22 x1 64B\""));
    CHECK(Holds(report, " out 25 x3 300B\""));
    CHECK(Holds(report, " in 31 x3 60B\""));
    CHECK(Holds(report, " player lost\""));

    // A clean quit: no crash at the next start, whatever the system's reports hold.
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());

    // Reports off: a crash isn't sent.
    GReports = 0;
    reports.Restart();
    MCTelemetry::Start();
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());
}

/// <summary>
/// Port-only (Redux HD): a game that ends on an error box of its own leaves the system no crash to record. The next start
/// reports it: the error's code and where in the game's code it came from, never its words, which name the player's
/// folders and files.
/// </summary>
TEST_CASE(
    "reports: a game ended by its own error box is sent at the next start, by its code and place, never its words")
{
    constexpr int32_t code = 0x1f;
    constexpr std::string_view words = R"(Error reading 'C:\Users\Jane Doe\my save.sav')";
    MCFakeReports reports;
    StartReporting(reports);
    MCTelemetry::PlayLoading("mc2mp_03", false);
    const int line = __LINE__ + 1;
    StopsOn([&] { Fatal(code, words, words); });

    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string report = reports.Log->Requests[0].second;
    CHECK(Holds(report, R"("kind":"crash")"));
    const std::string what =
        std::format(R"j("what":"The game's own error box (code 0000001F)","frames":["TelemetryTests:{}"])j", line);
    CHECK(Holds(report, what));
    CHECK(Holds(report, R"("phase":"loading","mission":"mc2mp_03")"));

    for (const std::string_view kept : {"Jane", "save", "Users", ".cpp", "tests/", "Error reading"})
    {
        const MCTest::Scope scope(kept);
        CHECK(!Holds(report, kept));
    }

    // Sent once: the run that sent it ends as it should.
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());

    // The errors with no code: in a mission, and with the copy's repair.
    for (const auto& [error, at] : {std::pair{std::function<void()>([&] { FatalMsg(words); }), __LINE__},
                                    std::pair{std::function<void()>([&] { GeneralMsg(words); }), __LINE__},
                                    std::pair{std::function<void()>([&] { MCRmlFlow::Broken(words); }), __LINE__}})
    {
        const MCTest::Scope scope(std::to_string(at));
        StopsOn(error);
        reports.Restart();
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK(Holds(reports.Log->Requests[0].second,
                    std::format(R"("what":"The game's own error box","frames":["TelemetryTests:{}"])", at)));
        CHECK(!Holds(reports.Log->Requests[0].second, "Jane"));
    }
}

/// <summary>
/// Port-only (Redux HD): an error box's report has the calls that led to it after its place, the innermost first, and the
/// graphics driver's own error out of its words, nothing else of them.
/// </summary>
TEST_CASE("reports: an error box is sent with the calls that led to it and the graphics driver's own error")
{
    constexpr std::string_view words =
        R"(a movie frame of C:\Users\Jane Doe\intro.smk can't be uploaded: vkAllocateMemory VK_ERROR_OUT_OF_DEVICE_MEMORY)";
    MCFakeReports reports;
    StartReporting(reports);
    reports.Log->Stack = {"MCRedux +0x1a2b", "MCRedux +0x3c4d"};
    const int line = __LINE__ + 1;
    StopsOn([&] { FatalMsg(words); });
    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string report = reports.Log->Requests[0].second;
    CHECK(Holds(report,
                std::format(R"("frames":["TelemetryTests:{}"],"calls":["MCRedux +0x1a2b","MCRedux +0x3c4d"],"driver":)"
                            R"("vkAllocateMemory VK_ERROR_OUT_OF_DEVICE_MEMORY"}})",
                            line)));
    CHECK(!Holds(report, "Jane"));
    CHECK(!Holds(report, "movie"));

    // More calls than fit, each named longer than a report sends: twenty of them, whole as sent.
    constexpr size_t CallLength = 900;
    constexpr size_t SentLength = 200;
    constexpr size_t CallsKept = 20;
    constexpr size_t MostFrames = 40;
    const std::string sentCall(SentLength, 'x');
    reports.Log->Stack.assign(MostFrames, std::string(CallLength, 'x'));
    StopsOn([&] { FatalMsg(words); });
    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    std::string calls;

    for (size_t at = 0; at < CallsKept; ++at)
    {
        calls += std::format(R"({}"{}")", at == 0 ? "" : ",", sentCall);
    }

    CHECK(Holds(reports.Log->Requests[0].second, std::format(R"("calls":[{}],"driver")", calls)));

    // A crash of the system's own has no error box's calls.
    reports.Log->Stack.clear();
    reports.Restart();
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {"MCRedux +0x5e6f"}};
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("frames":["MCRedux +0x5e6f"]})"));
}

/// <summary>
/// Port-only (Redux HD): a crash's report has the last driver's error the crashed thread met, as SDL keeps it, and nothing
/// of any other error's words; an error box's own is kept over a crash's as the game ends after it.
/// </summary>
TEST_CASE("reports: a crash is sent with the crashed thread's last graphics driver's error, never SDL's other words")
{
    constexpr std::string_view frames = R"("frames":["MCRedux +0x5e6f"])";
    MCFakeReports reports;
    StartReporting(reports);
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "Crash: exception 0xc0000005", .Frames = {"MCRedux +0x5e6f"}};

    // What the next start sends of a crash whose thread's last SDL error was this.
    const auto sent = [&reports](const char* error)
    {
        SDL_SetError("%s", error);
        MCTelemetry::GameCrashed(SDL_GetError());
        reports.Restart();
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        return reports.Log->Requests[0].second;
    };

    CHECK(Holds(sent("vkAllocateCommandBuffers VK_ERROR_OUT_OF_DEVICE_MEMORY"),
                std::format(R"({},"driver":"vkAllocateCommandBuffers VK_ERROR_OUT_OF_DEVICE_MEMORY"}})", frames)));

    for (const char* const error : {"", R"(Couldn't open C:\Users\Jane Doe\my save.sav)"})
    {
        const MCTest::Scope scope(error);
        const std::string report = sent(error);
        CHECK(Holds(report, std::format("{}}}", frames)));
        CHECK(!Holds(report, "Jane"));
    }

    // The game's own error box, with a driver's error and without, then a crash as the game ends.
    for (const auto& [words, driver] : {std::pair{"no picture: vkQueueSubmit VK_ERROR_DEVICE_LOST",
                                                  R"("driver":"vkQueueSubmit VK_ERROR_DEVICE_LOST")"},
                                        std::pair{"no mission", ""}})
    {
        const MCTest::Scope scope(words);
        StopsOn([&] { FatalMsg(words); });
        const std::string report = sent("vkAllocateCommandBuffers VK_ERROR_OUT_OF_DEVICE_MEMORY");
        CHECK(Holds(report, R"("what":"The game's own error box")"));
        CHECK(Holds(report, driver));
        CHECK(!Holds(report, "vkAllocateCommandBuffers"));
    }

    SDL_ClearError();
}

/// <summary>
/// Port-only (Redux HD): a Vulkan error is the call and its result as SDL words them, or SDL's sentence for no memory
/// left, found anywhere in the words; a result without its call, or a call without its result, is none.
/// </summary>
TEST_CASE("reports: the graphics driver's error is its call and result alone, out of any words")
{
    CHECK_EQ(MCTelemetry::DriverError("no ground: vkQueueSubmit VK_ERROR_DEVICE_LOST"),
             std::string("vkQueueSubmit VK_ERROR_DEVICE_LOST"));
    CHECK_EQ(MCTelemetry::DriverError("(vkCreateImage VK_ERROR_OUT_OF_HOST_MEMORY), says the driver"),
             std::string("vkCreateImage VK_ERROR_OUT_OF_HOST_MEMORY"));
    CHECK_EQ(MCTelemetry::DriverError(R"(C:\My VK_FILES\a: vkMapMemory VK_ERROR_MEMORY_MAP_FAILED)"),
             std::string("vkMapMemory VK_ERROR_MEMORY_MAP_FAILED"));
    CHECK_EQ(MCTelemetry::DriverError("vkGetFenceStatus: VK_ERROR_DEVICE_LOST"),
             std::string("vkGetFenceStatus VK_ERROR_DEVICE_LOST"));
    // SDL 3.4.22 names this one call in quotes.
    CHECK_EQ(MCTelemetry::DriverError(R"(a movie's picture: "vkCreateImageView" VK_ERROR_OUT_OF_DEVICE_MEMORY)"),
             std::string("vkCreateImageView VK_ERROR_OUT_OF_DEVICE_MEMORY"));
    CHECK_EQ(MCTelemetry::DriverError("Jane's ground: Unable to bind memory for texture! (4096 x 16384)"),
             std::string("Unable to bind memory for texture!"));

    for (const std::string_view none : {"", "vkQueueSubmit", "VK_ERROR_DEVICE_LOST", " VK_ERROR_DEVICE_LOST",
                                        "my VK_ERROR_DEVICE_LOST", "can't read C:\\save.sav"})
    {
        const MCTest::Scope scope(none);
        CHECK_EQ(MCTelemetry::DriverError(none), std::string());
    }
}

/// <summary>
/// Port-only (Redux HD): a crash's report says the campaign whose data plays, a package by its id only when the release
/// lists it (a folder the player made can be named for anything), and in the menus the screen shown.
/// </summary>
TEST_CASE("reports: a crash says its campaign, a package only by an id the release lists, and the menus' screen")
{
    constexpr size_t layoutAt = 4;
    constexpr uint32_t errorBoxLayout = 2;
    constexpr std::string_view listed = "xray-dsc";
    constexpr std::string_view screenName = "a test's screen";
    MCFakeReports reports;

    struct MCPlaceKept
    {
        ~MCPlaceKept()
        {
            MCFanCampaign::Play(std::nullopt);
            MCTelemetry::SetContent(std::nullopt);
            MCScreenFlow::Clear();
        }
    };

    const MCPlaceKept kept;
    MCScreenFlow::Clear();
    StartReporting(reports);
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    MCTelemetry::SetContent(MCTelemetry::MCContent{.Release = 23, .Campaigns = {std::string(listed)}});
    // The game's next start after a crash in the frame just played: the report it sends.
    const auto crash = [&reports]
    {
        MCTelemetry::Frame(0.0);
        reports.Restart();
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        return reports.Log->Requests[0].second;
    };

    const MCScratchFolder folder("reports-campaign", "its saves");
    const auto play = [&folder](std::string_view id)
    {
        MCFanCampaign::MCPlayed played;
        played.Id = id;
        played.Writes = folder.Path();
        MCFanCampaign::Play(std::move(played));
    };

    {
        const MCTest::Scope scope("no campaign and no screen");
        const std::string report = crash();
        CHECK(!Holds(report, "campaign"));
        CHECK(!Holds(report, "screen"));
    }

    MCScreenFlow::NoteShown(MCScreenFlow::Register({.Name = std::string(screenName)}));

    {
        const MCTest::Scope scope("the release's");
        play(listed);
        CHECK(Holds(crash(), std::format(R"(,"campaign":"{}","screen":"{}"}})", listed, screenName)));
    }

    {
        const MCTest::Scope scope("the player's own");
        play("janes-own");
        const std::string report = crash();
        CHECK(Holds(report, R"("campaign":"another")"));
        CHECK(!Holds(report, "janes"));
    }

    {
        const MCTest::Scope scope("in a mission");
        MCTelemetry::PlayLoading("mc2mp_03", false);
        const std::string report = crash();
        CHECK(Holds(report, R"("phase":"loading")"));
        CHECK(Holds(report, R"("campaign":"another"})"));
    }

    {
        const MCTest::Scope scope("the game's own, in a mission, which lets logistics go");
        MCTestContextScope context;
        const int32_t planet = std::exchange(CurPlanet, 1);
        MCFanCampaign::Play(std::nullopt);
        const auto logistics = std::make_shared<MCLogistics>();
        logistics->CurrentMission = 1;
        SetGlobalLog(logistics);
        MCTelemetry::Frame(0.0);
        SetGlobalLog({});
        MCTelemetry::PlayLoading("mc2mp_03", false);
        CHECK(Holds(crash(), R"("campaign":"expansion"})"));

        // Its results, which have no logistics either (red before: no campaign), until the mission is let go.
        SetGlobalLog(logistics);
        MCTelemetry::Frame(0.0);
        SetGlobalLog({});
        const auto end = []
        {
            MCTelemetry::PlayLoading("mc2mp_03", false);
            MCTelemetry::PlayStarted(1, true);
            MCTelemetry::PlayEnded();
        };

        end();
        const std::string results = crash();
        CHECK(Holds(results, R"("phase":"results")"));
        CHECK(Holds(results, R"("campaign":"expansion")"));
        SetGlobalLog(logistics);
        MCTelemetry::Frame(0.0);
        SetGlobalLog({});
        end();
        MCTelemetry::Frame(0.0);
        MCTelemetry::PlayEnded();
        CHECK(!Holds(crash(), R"("campaign")"));
        CurPlanet = 0;
        SetGlobalLog(logistics);
        CHECK(Holds(crash(), R"("campaign":"original")"));
        // The main menu again: no campaign loaded, then no logistics either.
        logistics->CurrentMission = -1;
        CHECK(!Holds(crash(), R"("campaign")"));
        logistics->CurrentMission = 1;
        MCTelemetry::Frame(0.0);
        SetGlobalLog({});
        CHECK(!Holds(crash(), R"("campaign")"));
        CurPlanet = planet;
        play(listed);
    }

    {
        const MCTest::Scope scope("0.9.5's black box, over one of this version's");
        MCTelemetry::Frame(0.0);
        std::memcpy(reports.Log->BlackBox->data() + layoutAt, &errorBoxLayout, sizeof(errorBoxLayout));
        reports.Restart();
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK(!Holds(reports.Log->Requests[0].second, "campaign"));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mods.md, "Reports"): the mods the game's data are played with, as
/// MCFanCampaign says them: how many and their fingerprints, in each report of play and a crash's.
/// </summary>
TEST_CASE("reports: the mods on are counted and told by their fingerprints alone, in each report of play and a crash's")
{
    constexpr size_t layoutAt = 4;
    constexpr uint32_t noModsLayout = 3;
    constexpr size_t most = 16;
    constexpr double longEnough = 130.0;
    constexpr std::string_view sent = R"("mods":{"on":2,"prints":["00c1f05e9ab34d72","ffee000011112222"]})";
    const std::vector<std::string> two = {"00c1f05e9ab34d72", "ffee000011112222"};

    struct MCNoModsAfter
    {
        ~MCNoModsAfter() { MCTelemetry::ModsPlayed({}); }
    };

    MCFakeReports reports;
    const MCNoModsAfter after;
    StartReporting(reports);
    const auto mission = [&reports, longEnough](bool isMatch = false)
    {
        MCTelemetry::PlayLoading("mis0101", isMatch);
        MCTelemetry::PlayStarted(1, isMatch);
        Play(longEnough);
        MCTelemetry::PlayEnded();
        REQUIRE(!reports.Log->Requests.empty());
        return reports.Log->Requests.back().second;
    };

    CHECK(!Holds(mission(), R"("mods")"));
    MCTelemetry::ModsPlayed(two);
    CHECK(Holds(mission(), sent));
    const std::string match = mission(true);
    CHECK(Holds(match, R"("kind":"match")"));
    CHECK(Holds(match, sent));
    MCTelemetry::LoadRefused({.Reason = MCTelemetry::MCLoadRefusal::Unopened, .Kind = "sav", .Player = true});
    CHECK(Holds(reports.Log->Requests.back().second, R"("kind":"load")"));
    CHECK(Holds(reports.Log->Requests.back().second, sent));
    MCTelemetry::ModsPlayed({});
    CHECK(!Holds(mission(), R"("mods")"));

    // A save loaded over a mission: its data, without mods, come before the mission's end.
    MCTelemetry::ModsPlayed(two);
    MCTelemetry::PlayLoading("mis0101", false);
    MCTelemetry::PlayStarted(1, false);
    Play(longEnough);
    MCTelemetry::ModsPlayed({});
    MCTelemetry::PlayEnded();
    CHECK(Holds(reports.Log->Requests.back().second, sent));

    // A crash's, in the very load that lays them, with no frame after it: the run after says them, once.
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    const auto crash = [&reports]
    {
        reports.Restart();
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        return reports.Log->Requests[0].second;
    };

    MCTelemetry::ModsPlayed(two);
    CHECK(Holds(crash(), sent));
    CHECK(!Holds(crash(), R"("mods")"));

    // More than a report tells: all counted, the top of the list told.
    MCTelemetry::ModsPlayed(std::vector<std::string>(40, two.front()));
    const std::string many = crash();
    CHECK(Holds(many, R"("mods":{"on":40,"prints":[)"));
    size_t told = 0;

    for (size_t at = many.find(two.front()); at != std::string::npos; at = many.find(two.front(), at + 1))
    {
        told++;
    }

    CHECK_EQ(told, most);

    // The version before's box, over one of this version's: it didn't say.
    MCTelemetry::ModsPlayed(two);
    std::memcpy(reports.Log->BlackBox->data() + layoutAt, &noModsLayout, sizeof(noModsLayout));
    CHECK(!Holds(crash(), R"("mods")"));
}

/// <summary>
/// Port-only (Redux HD): menus no frame can draw say so and quit as a game the player closes does (gui/MCUpdateDisplay):
/// that end is reported too.
/// </summary>
TEST_CASE("reports: menus that can't be drawn are reported at the next start, though the game quits as it should")
{
    MCFakeReports reports;
    StartReporting(reports);
    const int line = __LINE__ + 1;
    MCSayFatal("The menus can't be drawn: no memory");
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, std::format(R"("frames":["TelemetryTests:{}"])", line)));
    CHECK(!Holds(reports.Log->Requests[0].second, "no memory"));

    // REPORTS off: it isn't sent.
    MCSayFatal("The menus can't be drawn: no memory");
    GReports = 0;
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());
}

/// <summary>
/// Port-only (Redux HD): the black box an earlier version left (its layout 1, without the error box's place at its end)
/// still gives its crash at the first start of this one, never an error box read out of bytes that version didn't write; a
/// layout not known gives nothing.
/// </summary>
/// <summary>
/// Port-only (Redux HD): Windows ends a program whose heap broke, or that fails fast, with no crash for the game to
/// record, as any system does one it's told to end. The heartbeat tells the next start such a run from one that quit, and
/// a frozen one from one that ended at once.
/// </summary>
TEST_CASE(
    "reports: a run that ended with no crash recorded is sent at the next start: ended at once, frozen, or as the "
    "system has it; never one that quit, or that the computer's shutdown ended")
{
    constexpr std::chrono::seconds frozenFor{42};
    constexpr std::chrono::seconds loading{4};
    MCFakeReports reports;
    StartReporting(reports);
    const auto playAndEnd = [&reports](std::chrono::seconds still)
    {
        MCTelemetry::PlayLoading("mc2mp_03", true);
        MCTelemetry::PlayStarted(3, false);
        MCTelemetry::Beat();
        // It goes round again after a while: what it stood still before counts for nothing.
        reports.Log->Awake += std::chrono::minutes(1);
        MCTelemetry::Frame(16.0);
        MCTelemetry::Beat();
        reports.Log->Awake += still;
        MCTelemetry::Beat();
        reports.Restart();
        MCTelemetry::Start();
        // The system's answer comes in with a frame.
        MCTelemetry::Frame(16.0);
    };

    const auto sent = [&reports]
    {
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        return reports.Log->Requests[0].second;
    };

    playAndEnd(loading);
    CHECK(Holds(sent(), R"("kind":"crash")"));
    CHECK(Holds(sent(), R"("what":"No crash record: ended at once","frames":[])"));
    CHECK(Holds(sent(), R"("phase":"match","mission":"mc2mp_03","players":3)"));
    CHECK(Holds(sent(), R"("still":4)"));
    REQUIRE_EQ(reports.Log->EndingsAsked.size(), size_t{1});
    CHECK_EQ(reports.Log->EndingsAsked[0].Process, reports.Log->Process);
    CHECK_EQ(reports.Log->EndingsAsked[0].Started, reports.Log->Now);
    CHECK_EQ(reports.Log->EndingsAsked[0].Alive, reports.Log->Now);

    playAndEnd(frozenFor);
    CHECK(Holds(sent(), R"("what":"No crash record: frozen")"));
    CHECK(Holds(sent(), R"("still":42)"));

    // The system's own record of it.
    reports.Log->Ending = {
        .Record = MCTelemetry::MCCrash{.What = "Windows: exception 0xc0000409", .Frames = {"nvoglv64 +0x1a2b"}}};
    playAndEnd(loading);
    CHECK(Holds(sent(), R"("what":"Windows: exception 0xc0000409","frames":["nvoglv64 +0x1a2b"])"));

    // The computer shut down with the game open: no fault, unless the game was frozen by then.
    reports.Log->Ending = {.ComputerEnded = true};
    playAndEnd(loading);
    CHECK(reports.Log->Requests.empty());
    playAndEnd(frozenFor);
    CHECK(Holds(sent(), R"("what":"No crash record: frozen")"));
    reports.Log->Ending = {};

    // Waiting for the player, another window in front, is no freeze, however long.
    MCTelemetry::Beat();
    {
        const MCTelemetry::MCRest rest;
        reports.Log->Awake += std::chrono::hours(1);
        MCTelemetry::Beat();
    }

    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::Frame(16.0);
    CHECK(Holds(sent(), R"("what":"No crash record: ended at once")"));
    CHECK(Holds(sent(), R"("still":0)"));

    // Nor is a long load.
    MCTelemetry::PlayLoading("mc2mp_03", true);
    MCTelemetry::Beat();
    reports.Log->Awake += frozenFor;
    MCTelemetry::Beat();
    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::Frame(16.0);
    CHECK(Holds(sent(), R"("what":"No crash record: ended at once")"));
    CHECK(Holds(sent(), R"("still":42)"));

    // A crash with its record is that crash alone, and the system isn't asked.
    reports.Log->EndingsAsked.clear();
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    playAndEnd(loading);
    CHECK(Holds(sent(), R"("what":"EXC_BAD_ACCESS SIGSEGV")"));
    CHECK(reports.Log->EndingsAsked.empty());
    reports.Log->Crash.reset();

    // REPORTS turned off while the system is asked: what it says goes nowhere, on again or not.
    MCTelemetry::Beat();
    reports.Restart();
    MCTelemetry::SendLastRun();
    GReports = 0;
    MCTelemetry::Chosen();
    GReports = 1;
    MCTelemetry::Chosen();
    MCTelemetry::Frame(16.0);
    CHECK(std::ranges::none_of(reports.Log->Requests,
                               [](const auto& request) { return Holds(request.second, R"("kind":"crash")"); }));

    // A clean quit, and a run without a heartbeat (an older version's).
    MCTelemetry::Beat();
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Start();
    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::Frame(16.0);
    CHECK(reports.Log->Requests.empty());

    // REPORTS off.
    reports.Log->EndingsAsked.clear();
    GReports = 0;
    playAndEnd(loading);
    CHECK(reports.Log->Requests.empty());
    CHECK(reports.Log->EndingsAsked.empty());
}

/// <summary>
/// Port-only (Redux HD): a frozen game's report says what it was in: looked at once it counts as frozen, then now and again,
/// so the last is where it was at its end.
/// </summary>
TEST_CASE("reports: a frozen game's report has the calls it was in, as last looked at; one that went on again has none")
{
    MCFakeReports reports;
    StartReporting(reports);
    const auto stand = [&reports](std::chrono::seconds time)
    {
        for (std::chrono::seconds stood{0}; stood < time; stood++)
        {
            reports.Log->Awake += std::chrono::seconds(1);
            MCTelemetry::Beat();
        }
    };

    const auto endAndSend = [&reports]
    {
        reports.Restart();
        MCTelemetry::Start();
        MCTelemetry::Frame(16.0);
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        return reports.Log->Requests[0].second;
    };

    // Going well: never looked at.
    MCTelemetry::Beat();
    stand(std::chrono::seconds(4));
    CHECK_EQ(reports.Log->GameStackLooks, 0);

    reports.Log->GameStack = {"ntdll +0x9d9a4", "MCRedux +0x1a2b"};
    stand(std::chrono::seconds(6));
    CHECK_EQ(reports.Log->GameStackLooks, 1);
    reports.Log->GameStack = {"MCRedux +0x3c4d"};
    stand(std::chrono::seconds(6));
    CHECK_EQ(reports.Log->GameStackLooks, 2);
    // A look that says nothing leaves the last.
    reports.Log->GameStack.clear();
    stand(std::chrono::seconds(10));
    CHECK_EQ(reports.Log->GameStackLooks, 3);
    CHECK(Holds(endAndSend(), R"("what":"No crash record: frozen","frames":["MCRedux +0x3c4d"])"));

    // Windows' word that it stopped answering says no calls of its own.
    reports.Log->GameStack = {"MCRedux +0x3c4d"};
    MCTelemetry::Beat();
    stand(std::chrono::seconds(6));
    reports.Log->Ending = {.Record = MCTelemetry::MCCrash{.What = "Windows: it stopped answering", .Frames = {}}};
    CHECK(Holds(endAndSend(), R"("what":"Windows: it stopped answering","frames":["MCRedux +0x3c4d"])"));
    reports.Log->Ending = {};

    // A start that held what the look waits for, so that the heartbeat stood still with it: frozen, at whatever time.
    reports.Log->EndsInLook = true;
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Beat();
    stand(std::chrono::seconds(6));
    *reports.Log->BlackBox = reports.Log->BlackBoxInLook;
    reports.Log->EndsInLook = false;
    CHECK(Holds(endAndSend(), R"("what":"No crash record: frozen","frames":[])"));

    // It went on again, and ended some other way.
    reports.Log->GameStack = {"MCRedux +0x3c4d"};
    MCTelemetry::Beat();
    stand(std::chrono::seconds(6));
    MCTelemetry::Frame(16.0);
    MCTelemetry::Beat();
    CHECK(Holds(endAndSend(), R"("what":"No crash record: ended at once","frames":[])"));
}

/// <summary>
/// Port-only (Redux HD): MechCommander Online's launcher ends its players' games as the host's link goes, with no word to
/// them: a game that was well then didn't crash.
/// </summary>
TEST_CASE("reports: a well game its launcher closed is no crash; one that froze, or whose crash was recorded, still is")
{
    constexpr std::chrono::seconds frozenFor{42};
    MCFakeReports reports;
    StartReporting(reports);
    const auto playAndEnd = [&reports](std::chrono::seconds still)
    {
        MCTelemetry::Beat();
        reports.Log->Awake += still;
        MCTelemetry::Beat();
        reports.Restart();
        MCTelemetry::Start();
        MCTelemetry::Frame(16.0);
    };

    // By the words it was started with, then by the group of programs it was started in.
    for (const bool group : {false, true})
    {
        reports.Log->EndsWithStarter = group;
        reports.Restart();
        MCTelemetry::Start();

        if (!group)
        {
            MCTelemetry::LauncherStarted();
        }

        playAndEnd(std::chrono::seconds(1));
        CHECK(reports.Log->Requests.empty());

        if (!group)
        {
            MCTelemetry::LauncherStarted();
        }

        playAndEnd(frozenFor);
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK(Holds(reports.Log->Requests[0].second, R"("what":"No crash record: frozen")"));

        if (!group)
        {
            MCTelemetry::LauncherStarted();
        }

        reports.Log->Ending = {.Record = MCTelemetry::MCCrash{.What = "Windows: exception 0xc0000374", .Frames = {}}};
        playAndEnd(std::chrono::seconds(1));
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK(Holds(reports.Log->Requests[0].second, R"("what":"Windows: exception 0xc0000374")"));
        reports.Log->Ending = {};
    }

    // One that hung in its load, its launcher giving up on it; a load that was only slow is no fault.
    for (const auto& [still, sent] : {std::pair(std::chrono::seconds(40), size_t{1}), {std::chrono::seconds(20), 0}})
    {
        MCTelemetry::PlayLoading("mc2mp_03", true);
        playAndEnd(still);
        CHECK_EQ(reports.Log->Requests.size(), sent);
    }

    // The next run is the player's own.
    reports.Log->EndsWithStarter = false;
    reports.Restart();
    MCTelemetry::Start();
    playAndEnd(std::chrono::seconds(1));
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("what":"No crash record: ended at once")"));
}

/// <summary>
/// Port-only (Redux HD): the words a launcher starts the game with say it may close it; the menus' own room, come back to
/// after an update, is nobody's but the player's.
/// </summary>
TEST_CASE("reports: a game started into a match is its launcher's to close, one started into the menus' room isn't")
{
    struct LobbyScope
    {
        MCLobbyLaunchArgs Args = LobbyLaunchArgs;
        bool Launched = LaunchedFromLobby;

        ~LobbyScope()
        {
            LobbyLaunchArgs = Args;
            LaunchedFromLobby = Launched;
        }
    };

    MCFakeReports reports;
    StartReporting(reports);

    for (const auto& [words, launchers] :
         {std::pair("-join 127.0.0.1 -player WREN", true), std::pair("-join 127.0.0.1 -player WREN -menus", false)})
    {
        const MCTest::Scope at(words);
        const LobbyScope scope;
        reports.Restart();
        LobbyLaunchArgs = {};
        ParseCommandLine(words);
        MCTelemetry::Start();
        MCTelemetry::Beat();
        reports.Restart();
        MCTelemetry::Start();
        MCTelemetry::Frame(16.0);
        CHECK_EQ(reports.Log->Requests.size(), size_t{launchers ? 0U : 1U});
    }
}

/// <summary>
/// Port-only (Redux HD): a start that ends with no crash recorded, before the main menu, may end so each time: the next
/// sends it as soon as the settings are read, once.
/// </summary>
TEST_CASE("reports: a start that ended with no crash recorded is sent before the main menu, once")
{
    MCFakeReports reports;
    StartReporting(reports);
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Beat();
    reports.Restart();
    reports.Log->AnswerAtOnce = HttpOk;
    MCTelemetry::SendLastRun();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("what":"No crash record: ended at once")"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("phase":"starting")"));
    // Looked for no longer than the start waits; another run's for longer, and an old one's no more.
    MCTelemetry::MCRunEnd run = reports.Log->EndingsAsked.back();
    CHECK(run.Starting);
    CHECK_EQ(run.Looks(run.Alive), MCTelemetry::StartLooks);
    run.Starting = false;
    CHECK_EQ(run.Looks(run.Alive), MCTelemetry::RecordLooks);
    CHECK_EQ(run.Looks(run.Alive + MCTelemetry::RecentEnd.count() + 1), 0);
    MCTelemetry::Start();
    MCTelemetry::Frame(16.0);
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});
}

TEST_CASE("reports: the black box an earlier version left is still read, and one of a layout not known is dropped")
{
    constexpr size_t layoutAt = 4;
    constexpr size_t runningAt = 8;
    constexpr size_t firstLayoutBytes = 2152;
    MCFakeReports reports;
    StartReporting(reports);
    const auto put = [&reports](size_t at, uint32_t value)
    { std::memcpy(reports.Log->BlackBox->data() + at, &value, sizeof(value)); };

    // 0.9.3's crash in a match.
    MCTelemetry::PlayLoading("mc2mp_03", true);
    MCTelemetry::PlayStarted(3, false);
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    put(layoutAt, 1);
    reports.Log->BlackBox = std::make_shared<std::vector<std::byte>>(reports.Log->BlackBox->begin(),
                                                                     reports.Log->BlackBox->begin() + firstLayoutBytes);
    reports.Restart();
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("what":"EXC_BAD_ACCESS SIGSEGV")"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("phase":"match","mission":"mc2mp_03","players":3)"));

    // 0.9.3 played again over this version's box, which had an error box's place at its end, and quit as it should.
    reports.Log->Crash.reset();
    StopsOn([] { Fatal(1); });
    put(layoutAt, 1);
    put(runningAt, 0);
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());

    constexpr uint32_t laterLayout = 99;
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    put(layoutAt, laterLayout);
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());
}

/// <summary>
/// Port-only (Redux HD): the black box is the run's from before the game opens its display, so a crash on the way to the
/// main menu (a graphics driver's, a bad file's) goes with the next start's reports as its own run's, not the one before.
/// </summary>
TEST_CASE("reports: a crash before the main menu is sent by the next start that reaches it, as a crash while starting")
{
    MCFakeReports reports;
    StartReporting(reports);
    MCTelemetry::PlayLoading("mc2mp_03", true);
    MCTelemetry::Quit();

    // A start that crashes opening its display, long before the main menu.
    reports.Restart();
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {"MCRedux +0x1a2b"}};
    reports.Restart();
    reports.Log->AnswerAtOnce = HttpOk;
    MCTelemetry::Start();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("what":"EXC_BAD_ACCESS SIGSEGV","frames":["MCRedux +0x1a2b"])"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("phase":"starting","mission":"")"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("events":["0.0s starting"])"));

    // One that quits before the main menu, as a player's can, is no crash.
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Quit();
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());

    // REPORTS off: a start's crash isn't sent.
    GReports = 0;
    reports.Restart();
    reports.Restart();
    MCTelemetry::Start();
    CHECK(reports.Log->Requests.empty());
}

/// <summary>
/// Port-only (Redux HD): the last run's crash goes as soon as the settings are read (MCTelemetry::SendLastRun), the
/// main menu not reached: once, only when reports go, looked for again at the main menu when the system hasn't recorded
/// it yet, and a start whose report no one answers goes on.
/// </summary>
TEST_CASE("reports: the last run's crash is sent before the main menu when reports go, and holds a start up a moment "
          "at most")
{
    constexpr std::chrono::seconds longestStart{10};
    const MCTelemetry::MCCrash crash = {.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    MCFakeReports reports;
    StartReporting(reports);
    reports.Log->Crash = crash;
    reports.Restart();
    MCTelemetry::SendLastRun();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("kind":"crash")"));
    MCTelemetry::SendLastRun();
    MCTelemetry::Start();
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});

    // A crash while starting, the service unreachable: the start goes on without its answer.
    reports.Restart();
    reports.Restart();
    const auto start = std::chrono::steady_clock::now();
    MCTelemetry::SendLastRun();
    CHECK(std::chrono::steady_clock::now() - start < longestStart);
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});

    // Its record comes after the settings are read.
    reports.Log->Crash.reset();
    reports.Restart();
    MCTelemetry::SendLastRun();
    CHECK(reports.Log->Requests.empty());
    reports.Log->Crash = crash;
    MCTelemetry::Start();
    CHECK_EQ(reports.Log->Requests.size(), size_t{1});

    GReports = 0;
    reports.Restart();
    MCTelemetry::SendLastRun();
    CHECK(reports.Log->Requests.empty());

    // A copy whose reports went before there were IDs, and which never reaches the main menu, gets its ID here.
    GReports = 1;
    WriteLegacyState();
    reports.Restart();
    MCTelemetry::SendLastRun();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("kind":"crash")"));
    CHECK(!IdOf(reports.Log->Requests[0].second).empty());
}

TEST_CASE("reports: frame-time percentiles, and who's asked first")
{
    std::vector<uint32_t> histogram(501);
    histogram[32] = 90;
    histogram[80] = 9;
    histogram[500] = 1;
    CHECK_EQ(MCTelemetry::Percentile(histogram, 0.5), 16.5);
    CHECK_EQ(MCTelemetry::Percentile(histogram, 0.95), 40.5);
    CHECK_EQ(MCTelemetry::Percentile(histogram, 1.0), 250.5);
    CHECK_EQ(MCTelemetry::Percentile(std::vector<uint32_t>(501), 0.5), 0.0);

    const int64_t day = std::chrono::sys_days{std::chrono::year{2027} / 1 / 15}.time_since_epoch().count();
    const int64_t indiaDay = std::chrono::sys_days{std::chrono::year{2027} / 5 / 13}.time_since_epoch().count();
    CHECK(MCTelemetry::AskFirst("DE", day));
    CHECK(MCTelemetry::AskFirst("NO", day));
    CHECK(MCTelemetry::AskFirst("KR", day));
    CHECK(MCTelemetry::AskFirst("XX", day));
    CHECK(MCTelemetry::AskFirst("", day));
    CHECK(!MCTelemetry::AskFirst("US", day));
    CHECK(!MCTelemetry::AskFirst("GB", day));
    CHECK(!MCTelemetry::AskFirst("CH", day));
    CHECK(!MCTelemetry::AskFirst("IN", indiaDay - 1));
    CHECK(MCTelemetry::AskFirst("IN", indiaDay));
}

/// <summary>
/// Port-only (Redux HD): the frames in the menus (the main menu, logistics, the rooms, a mission's results) while reports
/// go, in the next report of this version's play, as its "menus": the same frame times as its play's; a load's frames,
/// a battle's, and those before reports go never; a report not taken leaves them for the next.
/// </summary>
TEST_CASE("reports: the menus' frame times go with the next match or missions report, and a load's or a battle's never")
{
    constexpr double MenuFrame = 8.0;
    constexpr int32_t MenuFrames = 2500;
    constexpr double Stall = 150.0;
    constexpr double LoadFrame = 500.0;
    constexpr int32_t LoadFrames = 3;
    constexpr double UnreportedFrame = 200.0;
    constexpr int32_t UnreportedFrames = 10;
    constexpr double ResultsFrame = 12.0;
    constexpr int32_t ResultsFrames = 1000;
    constexpr std::string_view MenusKey = R"("menus":{)";
    // 2500 frames of 8 ms and one of 150: 20.15 s.
    constexpr std::string_view Menus =
        R"("menus":{"minutes":0.34,"p50":8.50,"p95":8.50,"p99":8.50,"worst":150.00,"over33":1,"over100":1,)"
        R"("freezes":{"ms":150.00,"showMs":0.00,"slices":[1,0,0,0,0,0,0,0,0,0,0,0],"bursts":1},)"
        R"("late":{"count":1,"slices":[1,0,0,0,0,0,0,0,0,0,0,0]},"loggedMinutes":0.00,"workP50":8.50,"workP95":8.50})";
    // 2000 frames of 12 ms, the results' and the menus' after them: 24 s.
    constexpr std::string_view Results =
        R"("menus":{"minutes":0.40,"p50":12.50,"p95":12.50,"p99":12.50,"worst":12.00,"over33":0,"over100":0,)"
        R"("freezes":{"ms":0.00,"showMs":0.00,"slices":[0,0,0,0,0,0,0,0,0,0,0,0],"bursts":0},)"
        R"("late":{"count":0,"slices":[0,0,0,0,0,0,0,0,0,0,0,0]},"loggedMinutes":0.00,"workP50":12.50,"workP95":12.50})";
    const auto frames = [](int32_t count, double milliseconds)
    {
        for (int32_t i = 0; i < count; i++)
        {
            MCTelemetry::Frame(milliseconds);
        }
    };

    // A match's load (its frames), then 130 s of its play, and its end.
    const auto match = [&frames](std::string_view mission)
    {
        MCTelemetry::PlayLoading(mission, true);
        frames(LoadFrames, LoadFrame);
        MCTelemetry::PlayStarted(2, true);
        Play(130.0);
        MCTelemetry::PlayEnded();
    };

    MCFakeReports reports;
    // The menus before the reports go: not measured.
    frames(UnreportedFrames, UnreportedFrame);
    StartReporting(reports);
    frames(MenuFrames, MenuFrame);
    MCTelemetry::Frame(Stall);
    match("mc2mp_01");
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& first = reports.Log->Requests[0].second;
    CHECK(first.ends_with(std::string(Menus) + "}"));
    CHECK(Holds(first, R"("play":{"count":1,"minutes":2.17,"p50":16.50,"p95":40.50,"p99":40.50,"worst":40.00,)"));

    // Not taken: the next report has them, though its match came straight after the last (nothing more of the menus).
    reports.Reply(0, ServerError);
    match("mc2mp_02");
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, Menus));

    // Taken: a match straight after has a battle's frames and a load's alone, and no menus.
    reports.Reply(1, HttpOk);
    match("mc2mp_03");
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{3});
    CHECK(!Holds(reports.Log->Requests[2].second, MenusKey));
    CHECK(Holds(reports.Log->Requests[2].second, R"("play":{"count":1,)"));

    // The results, then the menus after them (the mission's world taken down): a mission's report has them.
    reports.Reply(2, HttpOk);
    frames(ResultsFrames, ResultsFrame);
    MCTelemetry::PlayEnded();
    frames(ResultsFrames, ResultsFrame);
    MCTelemetry::PlayLoading("mis0101", false);
    MCTelemetry::PlayStarted(1, false);
    Play(130.0);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{4});
    CHECK(Holds(reports.Log->Requests[3].second, R"("kind":"missions")"));
    CHECK(Holds(reports.Log->Requests[3].second, Results));

    // REPORTS off: the menus' frames since are dropped with the copy's ID, and none are measured while it's off, nor
    // while the switch is on and not yet kept.
    reports.Reply(3, HttpOk);
    frames(MenuFrames, MenuFrame);
    GReports = 0;
    MCTelemetry::Chosen();
    frames(MenuFrames, MenuFrame);
    GReports = 1;
    frames(MenuFrames, MenuFrame);
    MCTelemetry::Chosen();
    match("mc2mp_04");
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{5});
    CHECK(!Holds(reports.Log->Requests[4].second, MenusKey));
}

namespace
{
    using Milliseconds = std::chrono::duration<double, std::milli>;

    std::chrono::nanoseconds Nanoseconds(double milliseconds)
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Milliseconds(milliseconds));
    }

    /// <summary>The processor time used in a frame (ms): the game's thread's, and the whole computer's busy and in all.</summary>
    MCTelemetry::MCProcessorTimes UsedIn(double thread, double busy, double capacity)
    {
        return {.Thread = Nanoseconds(thread),
                .Computer = MCTelemetry::MCProcessorTimes::MCComputer{.Busy = Nanoseconds(busy),
                                                                      .Capacity = Nanoseconds(capacity)}};
    }

    /// <summary>Plays <paramref name="seconds"/> of 10 ms frames, none of them late.</summary>
    void PlaySteadily(double seconds)
    {
        constexpr double Steady = 10.0;

        for (double played = 0.0; played < seconds; played += Steady / 1000.0)
        {
            MCTelemetry::Frame(Steady);
        }
    }

    /// <summary>The last report's text from <paramref name="key"/> on (its first: the play's, before the menus').</summary>
    std::string From(const MCFakeReports& reports, std::string_view key)
    {
        REQUIRE(!reports.Log->Requests.empty());
        const std::string& body = reports.Log->Requests.back().second;
        const size_t at = body.find(key);
        return at == std::string::npos ? std::string() : body.substr(at);
    }

    /// <summary>A match of <see cref="PlaySteadily"/>'s frames, then <paramref name="rest"/>, reported and taken.</summary>
    void ReportMatch(MCFakeReports& reports, const std::function<void()>& rest)
    {
        MCTelemetry::PlayLoading("mc2mp_01", true);
        MCTelemetry::PlayStarted(2, true);
        PlaySteadily(130.0);
        rest();
        MCTelemetry::PlayEnded();
        reports.Reply(reports.Log->Requests.size() - 1, HttpOk);
    }
}

/// <summary>
/// Port-only (Redux HD): REPORTS turned off is a promise that what's played meanwhile isn't sent: a battle it was off for,
/// whole or in part, is never reported, nor is any of it with the next.
/// </summary>
TEST_CASE("reports: a battle is reported only when reports went all through it, under one ID")
{
    MCFakeReports reports;
    StartReporting(reports);
    const auto choose = [](int on)
    {
        GReports = on;
        MCTelemetry::Chosen();
    };

    const auto battle = [](bool match, const std::function<void()>& between)
    {
        MCTelemetry::PlayLoading(match ? "mc2mp_01" : "mis0101", match);
        MCTelemetry::PlayStarted(1, false);
        PlaySteadily(130.0);
        between();
        PlaySteadily(130.0);
        MCTelemetry::PlayEnded();
    };

    for (const bool match : {true, false})
    {
        // Off and on again within it, off to its end, and on only from its middle.
        battle(match,
               [&choose]
               {
                   choose(0);
                   MCTelemetry::Frame(500.0);
                   choose(1);
               });
        CHECK(reports.Log->Requests.empty());
        battle(match, [&choose] { choose(0); });
        CHECK(reports.Log->Requests.empty());
        battle(match, [&choose] { choose(1); });
        CHECK(reports.Log->Requests.empty());

        // Changed on the page and put back, never kept: reports went all through it.
        battle(match,
               []
               {
                   GReports = 0;
                   GReports = 1;
               });
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":1,"minutes":4.33,)"));
        CHECK(Holds(reports.Log->Requests[0].second, R"("over100":0,)"));
        reports.Reply(0, HttpOk);
        reports.Log->Requests.clear();
        reports.Log->Replies.clear();
    }
}

/// <summary>Port-only (Redux HD): a frame's clocks are read only where a report can come of it.</summary>
TEST_CASE("reports: with REPORTS off, or no answer yet, no frame's clocks are read")
{
    int32_t waitReads = 0;
    MCFrameLog::SetClockForTests([&waitReads] { return static_cast<uint64_t>(++waitReads); });
    MCFakeReports reports;
    // Frames of the menus and of a battle, each with a wait to be shown and a hold: the clocks read in them.
    const auto reads = [&reports, &waitReads]
    {
        const auto frames = []
        {
            for (int32_t frame = 0; frame < 3; frame++)
            {
                MCTelemetry::Frame();
                {
                    const MCFrameLog::ShowScope show("present.show");
                }

                const MCFrameLog::HoldScope held;
            }
        };

        waitReads = 0;
        reports.Log->ClockReads = 0;
        frames();
        MCTelemetry::PlayLoading("mis0101", false);
        frames();
        MCTelemetry::PlayStarted(1, false);
        frames();
        MCTelemetry::PlayEnded();
        return std::pair(reports.Log->ClockReads, waitReads);
    };

    constexpr std::pair None{0, 0};
    // The menus' three frames and the battle's three: the time awake and the processor's once each, a wait's and a hold's
    // clock twice each. The load's own aren't read.
    constexpr std::pair Read{2 * 3 * 2, 2 * 3 * 4};
    MCTelemetry::Start();
    CHECK(reads() == None);
    reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
    MCTelemetry::Answered(true);
    CHECK(reads() == Read);
    GReports = 0;
    MCTelemetry::Chosen();
    CHECK(reads() == None);
    MCFrameLog::SetClockForTests(nullptr);
}

/// <summary>
/// Port-only (Redux HD): a report's "freezes", the frames of 100 ms or more in a battle and in the menus: their time in
/// all, how much of it was the wait to show them, and how many ended in each 5 s of the clock's minute.
/// </summary>
TEST_CASE("reports: the freezes of a battle and of the menus say their time, their wait to be shown and their place in "
          "the clock's minute")
{
    constexpr double PlaySeconds = 130.0;
    MCFakeReports reports;
    StartReporting(reports);
    const int64_t minute = reports.Log->Now - reports.Log->Now % 60;
    // A freeze that ends <second> into the clock's minute.
    const auto freeze = [&reports, minute](int64_t second, double milliseconds, double showMilliseconds)
    {
        reports.Log->Now = minute + second;
        MCTelemetry::Frame(
            milliseconds,
            {.ShowMilliseconds = showMilliseconds, .WaitTimeouts = std::nullopt, .HeldMilliseconds = 0.0, .Used = {}});
    };

    // In the menus: one, none of it the wait to show it.
    freeze(59, 250.0, 0.0);
    MCTelemetry::PlayLoading("mc2mp_01", true);
    // The load's own frames are nobody's.
    freeze(30, 900.0, 900.0);
    MCTelemetry::PlayStarted(2, true);
    Play(PlaySeconds);
    // In the battle: two as the minute turns, one either side of a slice's end; a frame just short of a freeze says
    // nothing, nor its wait; and a wait never longer than its frame, however the clocks differ.
    freeze(0, 300.0, 280.5);
    freeze(4, 100.0, 60.25);
    freeze(5, 120.0, 0.0);
    freeze(20, 99.5, 99.5);
    freeze(60 + 59, 500.0, 750.0);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& match = reports.Log->Requests[0].second;
    CHECK(Holds(match, R"("over100":4,"freezes":{"ms":1020.00,"showMs":840.75,"slices":[2,1,0,0,0,0,0,0,0,0,0,1],)"
                       R"("bursts":1},)"));
    CHECK(Holds(match, R"("over100":1,"freezes":{"ms":250.00,"showMs":0.00,"slices":[0,0,0,0,0,0,0,0,0,0,0,1],)"
                       R"("bursts":1},)"));

    // Without any, it says so.
    reports.Reply(0, HttpOk);
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    Play(PlaySeconds);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second,
                R"("over100":0,"freezes":{"ms":0.00,"showMs":0.00,"slices":[0,0,0,0,0,0,0,0,0,0,0,0],"bursts":0},)"));

    // A clock set before 1970 is a place in its minute too.
    reports.Reply(1, HttpOk);
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    Play(PlaySeconds);
    reports.Log->Now = -1;
    MCTelemetry::Frame(100.0);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{3});
    CHECK(Holds(reports.Log->Requests[2].second, R"("slices":[0,0,0,0,0,0,0,0,0,0,0,1])"));
}

TEST_CASE("reports: a freeze that goes on within 250 ms of its last frame is one, and time not measured parts them")
{
    MCFakeReports reports;
    StartReporting(reports);
    ReportMatch(reports,
                []
                {
                    // Two frames of one, a third 250 ms after them; then another, a little later than that.
                    MCTelemetry::Frame(300.0);
                    MCTelemetry::Frame(100.0);
                    MCTelemetry::Frame(90.0);
                    MCTelemetry::Frame(90.0);
                    MCTelemetry::Frame(70.0);
                    MCTelemetry::Frame(120.0);
                    MCTelemetry::Frame(90.0);
                    MCTelemetry::Frame(90.0);
                    MCTelemetry::Frame(70.5);
                    MCTelemetry::Frame(100.0);
                    // The player didn't see what came between: another.
                    MCTelemetry::Unseen();
                    MCTelemetry::Frame(100.0);
                });
    CHECK(From(reports, R"("over100":)").starts_with(R"("over100":5,"freezes":{"ms":720.00,)"));
    CHECK(From(reports, R"("bursts":)").starts_with(R"("bursts":3},)"));

    // A battle that begins as the menus freeze, and the menus after it, have their own.
    const auto menus = [&reports] { return From(reports, R"("menus":)"); };
    MCTelemetry::Frame(150.0);
    ReportMatch(reports, [] { MCTelemetry::Frame(150.0); });
    CHECK(From(reports, R"("bursts":)").starts_with(R"("bursts":1},)"));
    CHECK(menus().contains(R"("bursts":1},)"));
    MCTelemetry::Frame(150.0);
    ReportMatch(reports, [] {});
    CHECK(From(reports, R"("bursts":)").starts_with(R"("bursts":0},)"));
    CHECK(menus().contains(R"("bursts":1},)"));
}

/// <summary>
/// Port-only (Redux HD): the processor time over the freezes, the game's thread's and the whole computer's, by the
/// backend's readings at each frame's start: none of the other frames', and left out where it can't be said.
/// </summary>
TEST_CASE("reports: the freezes say the processor time used in them, none when there were none, and nothing when it "
          "can't be said")
{
    MCFakeReports reports;
    StartReporting(reports);
    // A frame of the game's loop, and the processor time used in it.
    const auto frame = [&reports](double milliseconds, double thread, double busy)
    {
        constexpr double Processors = 4.0;
        MCTelemetry::MCProcessorTimes& used = reports.Log->Used;
        reports.Log->Awake += Nanoseconds(milliseconds);
        used.Thread = used.Thread.value_or(std::chrono::nanoseconds{}) + Nanoseconds(thread);
        auto computer = used.Computer.value_or(MCTelemetry::MCProcessorTimes::MCComputer{});
        computer.Busy += Nanoseconds(busy);
        computer.Capacity += Nanoseconds(milliseconds * Processors);
        used.Computer = computer;
        MCTelemetry::Frame();
    };

    const auto freezes = [&reports] { return From(reports, R"("bursts":)"); };

    // No backend's word of it: nothing said, with freezes or without.
    ReportMatch(reports, [] { MCTelemetry::Frame(100.0); });
    CHECK(freezes().starts_with(R"("bursts":1},)"));
    ReportMatch(reports, [] {});
    CHECK(freezes().starts_with(R"("bursts":0},)"));

    // Readings from the first frame on: the two freezes' alone.
    ReportMatch(reports,
                [&frame]
                {
                    MCTelemetry::Unseen();
                    frame(500.0, 400.0, 2000.0);
                    frame(20.0, 16.0, 40.0);
                    frame(200.0, 15.5, 700.0);
                    frame(20.0, 16.0, 40.0);
                    frame(100.0, 90.0, 95.25);
                });
    CHECK(freezes().starts_with(R"("bursts":1,"cpuMs":105.50,"busyMs":795.25,"capacityMs":1200.00},)"));

    // Measured, and none.
    ReportMatch(reports,
                [&frame]
                {
                    MCTelemetry::Unseen();
                    frame(20.0, 16.0, 40.0);
                    frame(20.0, 16.0, 40.0);
                });
    CHECK(freezes().starts_with(R"("bursts":0,"cpuMs":0.00,"busyMs":0.00,"capacityMs":0.00},)"));

    // One freeze whose thread's time can't be read: half of them isn't said as all; the computer's still is.
    ReportMatch(reports,
                [&reports, &frame]
                {
                    MCTelemetry::Unseen();
                    frame(20.0, 16.0, 40.0);
                    frame(100.0, 50.0, 200.0);
                    reports.Log->Used.Thread.reset();
                    reports.Log->Awake += std::chrono::milliseconds(100);
                    MCTelemetry::Frame();
                });
    CHECK(freezes().starts_with(R"("bursts":1,"busyMs":200.00,"capacityMs":400.00},)"));
}

TEST_CASE("reports: the waits for the screen that timed out are a stretch's own, and none are said where none is made")
{
    MCFakeReports reports;
    StartReporting(reports);
    const auto freezes = [&reports] { return From(reports, R"("bursts":)"); };
    const auto waits = [&reports](uint32_t timeouts)
    {
        MCFrameLog::NoteScreenWaits(timeouts);
        reports.Log->Awake += std::chrono::milliseconds(20);
        MCTelemetry::Frame();
    };

    ReportMatch(reports, [] {});
    CHECK(freezes().starts_with(R"("bursts":0},)"));
    ReportMatch(reports,
                [&waits]
                {
                    MCTelemetry::Unseen();
                    waits(0);
                    waits(0);
                });
    CHECK(freezes().starts_with(R"("bursts":0,"waitTimeouts":0},)"));
    // One in a frame the player didn't see isn't play's; two waits in a frame count both.
    ReportMatch(reports,
                [&waits]
                {
                    MCFrameLog::NoteScreenWaits(1);
                    MCTelemetry::Unseen();
                    waits(0);
                    MCFrameLog::NoteScreenWaits(1);
                    waits(1);
                    waits(1);
                });
    CHECK(freezes().starts_with(R"("bursts":0,"waitTimeouts":3},)"));
}

TEST_CASE(
    "reports: a late frame is 20 ms or more and half as long again as its stretch's median, by the clock's minute")
{
    MCFakeReports reports;
    StartReporting(reports);
    const int64_t minute = reports.Log->Now - reports.Log->Now % 60;
    const auto late = [&reports] { return From(reports, R"("late":)"); };
    const auto at = [&reports, minute](int64_t second, double milliseconds)
    {
        reports.Log->Now = minute + second;
        MCTelemetry::Frame(milliseconds);
    };

    // Over frames of 10 ms, 20 is the least; a freeze is late too.
    ReportMatch(reports,
                [&at]
                {
                    at(0, 19.5);
                    at(0, 20.0);
                    at(4, 25.0);
                    at(59, 400.0);
                });
    CHECK(late().starts_with(R"("late":{"count":3,"slices":[2,0,0,0,0,0,0,0,0,0,0,1]},)"));

    // At 30 frames a second, a frame as long as its fellows isn't, nor is one short of half as long again (the median
    // is 33.5, as the reports give it); and a stretch's first second says nothing, having no median yet.
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    at(30, 90.0);

    for (int32_t frame = 0; frame < 4000; frame++)
    {
        at(30, 33.0);
    }

    at(30, 50.0);
    at(30, 50.5);
    MCTelemetry::PlayEnded();
    CHECK(late().starts_with(R"("late":{"count":1,"slices":[0,0,0,0,0,0,1,0,0,0,0,0]},)"));
}

TEST_CASE("reports: a freeze's wait to be shown is its own frame's, and the menus' work is their frames' without their "
          "waits, timed with no frame log open")
{
    using std::chrono::microseconds;
    using std::chrono::milliseconds;
    CHECK(!MCFrameLog::Enabled());
    // No mission is played, whatever ran before.
    MCFirstUses::PlayEnded();

    struct MCFrameLogClock
    {
        MCFrameLogClock()
        {
            MCFrameLog::SetClockForTests([this] { return Ticks; });
        }

        ~MCFrameLogClock() { MCFrameLog::SetClockForTests(nullptr); }
        MCFrameLogClock(const MCFrameLogClock&) = delete;
        MCFrameLogClock& operator=(const MCFrameLogClock&) = delete;

        /// <summary>The clock moves on by <paramref name="time"/>.</summary>
        void Pass(std::chrono::microseconds time)
        {
            Ticks += static_cast<uint64_t>(time.count()) * SDL_GetPerformanceFrequency() / std::micro::den;
        }

        uint64_t Ticks = 0;
    } clock;

    MCFakeReports reports;
    StartReporting(reports);
    // A frame of the game's loop: its work, then its wait to be shown.
    const auto frame = [&reports, &clock](microseconds work, microseconds show)
    {
        {
            const MCFrameLog::ShowScope wait("present.show");
            clock.Pass(show);
        }

        reports.Log->Awake += work + show;
    };

    // The part of a frame's work that waits on the graphics chip's driver.
    const auto driver = [&clock](milliseconds time)
    {
        const MCFrameLog::GraphicsScope wait;
        clock.Pass(time);
    };

    MCTelemetry::PlayLoading("mc2mp_01", true);
    // The load's pictures wait for the screen too: not the first frame's, nor are those the player doesn't see.
    frame(milliseconds(0), milliseconds(700));
    MCTelemetry::PlayStarted(2, true);
    MCTelemetry::Frame();
    frame(milliseconds(10), milliseconds(190));
    driver(milliseconds(5));
    MCTelemetry::Frame();
    frame(milliseconds(0), milliseconds(400));
    driver(milliseconds(300));
    MCTelemetry::Unseen();
    MCTelemetry::Frame();
    frame(milliseconds(120), milliseconds(3));
    driver(milliseconds(40));
    // Another thread's is its own.
    std::jthread(driver, milliseconds(70)).join();
    MCTelemetry::Frame();
    // A freeze that waits on nothing of the driver's says so.
    frame(milliseconds(110), milliseconds(0));
    MCTelemetry::Frame();
    Play(130.0);
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("over100":3,"freezes":{"ms":433.00,"showMs":193.00,)"));
    // Two freezes to the player, the last two frames one. The waits on files aren't known, with no mission playing here.
    CHECK(Holds(reports.Log->Requests[0].second, R"("bursts":2,"graphicsMs":45.00},)"));

    // The results and the menus after it: 32.25 ms a frame, 10.25 of them work, one frame in ten 14.25; the rest the wait
    // to show it, and every other frame 5 ms of the game's own hold.
    constexpr microseconds Whole{32250};
    constexpr microseconds Work{10250};
    constexpr microseconds LongWork{14250};
    constexpr microseconds Hold{5000};
    reports.Reply(0, HttpOk);
    MCTelemetry::Frame();

    for (int32_t shown = 0; shown < 100; shown++)
    {
        const microseconds work = shown % 10 == 0 ? LongWork : Work;
        const microseconds hold = shown % 2 == 0 ? Hold : microseconds{};
        {
            const MCFrameLog::HoldScope held;
            clock.Pass(hold);
        }

        reports.Log->Awake += hold;
        frame(work, Whole - work - hold);
        MCTelemetry::Frame();
    }

    ReportMatch(reports, [] {});
    const std::string menus = From(reports, R"("menus":)");
    CHECK(menus.contains(R"("p50":32.50,"p95":32.50,)"));
    CHECK(menus.contains(R"("workP50":10.50,"workP95":14.50})"));
}

TEST_CASE("reports: a freeze's wait on files is its own frame's, as the game's thread reads in play")
{
    static constexpr std::chrono::milliseconds Read{20};
    constexpr double Freeze = 150.0;
    MCFakeReports reports;
    StartReporting(reports);
    // A frame of the game's loop that reads a file, or doesn't, as long as it takes to be a freeze.
    const auto frame = [&reports](bool reads)
    {
        if (reads)
        {
            const MCFirstUseScope use(MCFirstUseKind::Read);
            std::this_thread::sleep_for(Read);
        }

        reports.Log->Awake += std::chrono::milliseconds(static_cast<int64_t>(Freeze));
        MCTelemetry::Frame();
    };

    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);
    MCFirstUses::PlayStarted();
    MCTelemetry::Frame();
    frame(true);
    frame(false);
    Play(130.0);
    MCTelemetry::PlayEnded();
    MCFirstUses::PlayEnded();
    static_cast<void>(MCFirstUses::Take());
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string freezes = From(reports, R"("freezes":)");
    CHECK(freezes.starts_with(R"("freezes":{"ms":300.00,)"));
    constexpr std::string_view Key = R"("filesMs":)";
    const size_t at = freezes.find(Key);
    REQUIRE(at != std::string::npos);
    const double files = std::strtod(freezes.c_str() + at + Key.size(), nullptr);
    // The one read, however late the sleep woke, and never more than its frame.
    constexpr double OneRead = std::chrono::duration<double, std::milli>(Read).count();
    CHECK(files >= OneRead);
    CHECK(files <= Freeze);
}

TEST_CASE("reports: a mission's freezes are kept over a restart, and play an older build kept says no frame times")
{
    constexpr double PlaySeconds = 130.0;
    constexpr std::string_view Kept =
        R"("freezes":{"ms":150.50,"showMs":120.25,"slices":[1,0,0,0,0,0,0,0,0,0,0,0],"bursts":1,"waitTimeouts":1,)"
        R"("cpuMs":31.25,"busyMs":300.00,"capacityMs":602.00,"graphicsMs":4.50,"filesMs":10.25},)"
        R"("late":{"count":1,"slices":[1,0,0,0,0,0,0,0,0,0,0,0]})";
    constexpr std::string_view Both =
        R"("freezes":{"ms":301.00,"showMs":240.50,"slices":[2,0,0,0,0,0,0,0,0,0,0,0],"bursts":2,"waitTimeouts":2,)"
        R"("cpuMs":62.50,"busyMs":600.00,"capacityMs":1204.00,"graphicsMs":9.00,"filesMs":20.50},)"
        R"("late":{"count":2,"slices":[2,0,0,0,0,0,0,0,0,0,0,0]})";
    const auto mission = []
    {
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);
        PlaySteadily(PlaySeconds);
        MCTelemetry::Frame(150.5, {.ShowMilliseconds = 120.25,
                                   .WaitTimeouts = 1,
                                   .HeldMilliseconds = 0.0,
                                   .GraphicsMilliseconds = 4.5,
                                   .FilesMilliseconds = 10.25,
                                   .Used = UsedIn(31.25, 300.0, 602.0)});
        MCTelemetry::PlayEnded();
    };

    MCFakeReports reports;
    StartReporting(reports);
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, Kept));

    // Not taken, and the game started again: the next mission's report has both.
    reports.Reply(0, ServerError);
    reports.Restart();
    MCTelemetry::Start();
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, Both));
    reports.Reply(0, ServerError);

    // The same file as 0.9.4 leaves it: no freezes, and the histogram on one line, which never reads back right.
    const std::filesystem::path path = MCTest::SettingsFolder() / StateFile;
    std::string older;
    {
        std::ifstream file(path, std::ios::binary);

        for (std::string line; std::getline(file, line);)
        {
            if (line.contains("Freezes") || line.contains("Late"))
            {
                continue;
            }

            // The array's next line goes on from its last: its line end is taken off.
            if (!line.empty() && std::isdigit(static_cast<unsigned char>(line.front())) != 0)
            {
                older.resize(older.size() - std::string_view("\r\n").size());
            }

            older += line + "\n";
        }
    }

    const size_t histogram = older.find("l[501] Histogram=");
    REQUIRE(histogram != std::string::npos);
    CHECK(older.find("\r\n", histogram) - histogram > size_t{1000});
    REQUIRE(std::ofstream(path, std::ios::binary | std::ios::trunc) << older);

    // Its minutes and worst frame are said, with this build's mission; no percentile, hitch or freeze of either. And as
    // this build keeps them in turn, not taken.
    for (const std::string_view minutes :
         {R"("play":{"count":3,"minutes":6.51,)", R"("play":{"count":4,"minutes":8.68,)"})
    {
        reports.Restart();
        MCTelemetry::Start();
        mission();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        CHECK(From(reports, R"("play":)").starts_with(std::format(R"({}"worst":150.50,"loadSeconds":)", minutes)));
        reports.Reply(0, ServerError);
    }

    reports.Restart();
    MCTelemetry::Start();
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});

    // Taken: the play after it is this build's alone, and says them.
    reports.Reply(0, HttpOk);
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{2});
    CHECK(Holds(reports.Log->Requests[1].second, Kept));
}

/// <summary>
/// Port-only (Redux HD): a battle's report says its frames' work beside their times, so a wait for the screen tells from
/// long work; kept over a restart, and not said of play a build before it kept, whose frames don't say theirs.
/// </summary>
TEST_CASE("reports: a mission's frames say their work alone, unless some of the play is an older build's")
{
    constexpr int32_t Frames = 5000;
    // 27 ms a frame, 15 of it the wait to show it.
    constexpr std::string_view Times = R"("p50":27.50,"p95":27.50,"p99":27.50,)";
    constexpr std::string_view Work = R"("workP50":12.50,"workP95":12.50,"loadSeconds")";
    const auto mission = []
    {
        MCTelemetry::PlayLoading("mis0101", false);
        MCTelemetry::PlayStarted(1, false);

        for (int32_t i = 0; i < Frames; i++)
        {
            MCTelemetry::Frame(27.0, {.ShowMilliseconds = 15.0});
        }

        MCTelemetry::PlayEnded();
    };

    MCFakeReports reports;
    StartReporting(reports);
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, Work));
    reports.Reply(0, ServerError);

    reports.Restart();
    MCTelemetry::Start();
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":2,)"));
    CHECK(Holds(reports.Log->Requests[0].second, Work));
    reports.Reply(0, ServerError);

    // The same file without the work, as 0.9.5 leaves it.
    const std::filesystem::path path = MCTest::SettingsFolder() / StateFile;
    std::string kept;
    {
        std::ifstream file(path, std::ios::binary);
        kept.assign(std::istreambuf_iterator<char>(file), {});
    }

    constexpr std::string_view Key = "] Work=";
    const size_t at = kept.find(Key);
    REQUIRE(at != std::string::npos);
    kept.replace(at, Key.size(), "] Past=");
    REQUIRE(std::ofstream(path, std::ios::binary | std::ios::trunc) << kept);

    reports.Restart();
    MCTelemetry::Start();
    mission();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("play":{"count":3,)"));
    CHECK(Holds(reports.Log->Requests[0].second, Times));
    CHECK(!Holds(reports.Log->Requests[0].second, "workP50"));
}

namespace
{
    /// <summary>Frames for the menus to lay a new window out and draw it whole.</summary>
    void SettleMenusWindow()
    {
        constexpr int32_t SettleFrames = 4;

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / 60.0f);
        }
    }

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 6): the reports' notice remade, on top of the menus: its title and sentences,
    /// OK alone; null when it doesn't show.
    /// </summary>
    std::shared_ptr<MCRmlScreen> RemadeNotice()
    {
        std::shared_ptr<MCRmlScreen> notice = MCRemadeTest::OnTop<MCRmlScreen>();

        if (notice == nullptr || MCRemadeTest::Words(*notice, "heading") != "Reports")
        {
            return nullptr;
        }

        CHECK_EQ(MCRemadeTest::Words(*notice, "ask"),
                 std::string("MechCommander Redux sends anonymous reports of your computer, frame rates, settings and "
                             "crashes to help it run better."));
        CHECK_EQ(MCRemadeTest::Words(*notice, "kept"), std::string("Turn this off under Reports in Preferences."));
        CHECK_EQ(MCRemadeTest::Words(*notice, "yes"), std::string("OK"));
        CHECK(!MCRemadeTest::Visible(*notice, "no"));
        return notice;
    }

    /// <summary>Whether <paramref name="screen"/>'s document has the keys (the menus' focus is in it).</summary>
    bool HasKeys(const MCRmlScreen& screen)
    {
        const MCOptionalRef<Rml::ElementDocument> document = screen.Document();
        Rml::Context* context = document.has_value() ? document->get().GetContext() : nullptr;
        const Rml::Element* focus = context != nullptr ? context->GetFocusElement() : nullptr;
        return focus != nullptr && focus->GetOwnerDocument() == &document->get();
    }

    /// <summary>
    /// A lobby's game hosting on <paramref name="port"/> as BOB, the reports' region answered: its remade room with the
    /// notice over it, the keys the notice's (not the room's chat box).
    /// </summary>
    std::shared_ptr<MCRmlScreen> NoticeOverLobbyRoom(std::string_view port, MCFakeReports& reports)
    {
        REQUIRE(MCTestGame::StartLobby(std::format("-host -port {} -player BOB", port)));
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
        MCTestGuest::Settle();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Room());
        CHECK(RoomScreenShown());
        CHECK(!GlobalLog()->Message->IsShowing());
        std::shared_ptr<MCRmlScreen> notice = RemadeNotice();
        REQUIRE(notice != nullptr);
        CHECK(HasKeys(*notice));
        return notice;
    }

    /// <summary>The notice over a lobby's room answered: gone, the room on top with the keys, REPORTS on.</summary>
    void NoticeAnsweredOverRoom()
    {
        CHECK(RemadeNotice() == nullptr);
        const std::shared_ptr<MCRoomScreen> room = MCRemadeTest::OnTop<MCRoomScreen>();
        REQUIRE(room != nullptr);
        CHECK(HasKeys(*room));
        CHECK_EQ(GReports, 1);
        CHECK(MCTelemetry::Reporting());
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's stage 7): over the remade main menu the notice is stage 6's remade dialog (the 1998 one
/// would show under it), drawn on the software renderer at the recorded frames' windows; its OK turns REPORTS on.
/// </summary>
TEST_CASE_ISOLATED("game: the main menu shows the reports' notice once, and its OK turns REPORTS on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    // The saves pinned (none): the menu under the dialog the same whatever earlier tests left.
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    MCTestGame::RunFrame(1.0f / 15.0f);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
    MCTestGame::RunFrame(1.0f / 15.0f);
    MCMenuDialog& dialog = *GlobalLog()->Message;
    CHECK(!dialog.IsShowing());
    const std::shared_ptr<MCRmlScreen> notice = RemadeNotice();
    REQUIRE(notice != nullptr);
    MCScreenInput::SaveWindowShot("reports notice");
    // Port-only (stage 7): over the remade main menu, at the recorded frames' windows.
    MCScreenInput::RealMove(0, 0);
    MCMenusPictures::CheckWindowFrames(*MCInput::Display(), "main_menu_reports_notice",
                                       {0x2766a7a3, 0xd9e6ad4b, 0x6f57768a}, SettleMenusWindow);
    REQUIRE(MCRemadeTest::Press(*notice, "yes"));
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK(MCMainMenuScreens::MainOnTop());
    CHECK_EQ(GReports, 1);
    CHECK(MCTelemetry::Reporting());
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK(MCMainMenuScreens::MainOnTop());
}

/// <summary>
/// Port-only (Redux HD): a new install with no driver for its graphics card has both notices due: the reports' shows
/// first, the driver's once it's answered (logistics/MCDriverNotice.h).
/// </summary>
TEST_CASE_ISOLATED("game: the graphics driver notice waits for the reports' notice to be answered")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float FlowFrame = 1.0f / 60.0f;
    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
    GraphicsDriverNoticeSeen = false;
    MCDriverNotice::SetProbe([] { return true; });
    MCTestGame::RunWhileChanging(FlowFrame);
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCRmlScreen> notice = RemadeNotice();
    REQUIRE(notice != nullptr);
    CHECK(!MCRmlDialogs::Shown());

    REQUIRE(MCRemadeTest::Press(*notice, "yes"));
    MCTestGame::RunWhileChanging(FlowFrame);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCDriverNotice::Text));
    MCDriverNotice::SetProbe(nullptr);
}

/// <summary>
/// Port-only (Redux HD): a battle that stands still isn't play for the reports: paused, or (a match's wait for the
/// others) behind its loading screen. What the loop asks of each frame.
/// </summary>
TEST_CASE_ISOLATED("game: the reports count no frame of a battle paused or behind its loading screen")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Frames = 13000;
    constexpr std::chrono::milliseconds Steady{10};
    constexpr std::chrono::milliseconds Long{400};
    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    REQUIRE(MCTestGame::StartMission(1));
    StartReporting(reports);
    // The mission's own start came before reports went: another's, in its battle.
    MCTelemetry::PlayLoading("mis0101", false);
    MCTelemetry::PlayStarted(1, false);
    const auto frame = [&reports](std::chrono::milliseconds time)
    {
        GuiSystem().ReportFrame();
        reports.Log->Awake += time;
    };

    for (int32_t shown = 0; shown < Frames; shown++)
    {
        frame(Steady);
    }

    for (bool* const still : {&GamePaused, &LoadingScreenUp})
    {
        REQUIRE(!*still);
        *still = true;
        frame(Long);
        frame(Long);
        frame(Long);
        *still = false;
        frame(Steady);
    }

    frame(std::chrono::milliseconds(150));
    GuiSystem().ReportFrame();
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(Holds(reports.Log->Requests[0].second, R"("worst":150.00,"over33":1,"over100":1,"freezes":{"ms":150.00,)"));
}

/// <summary>
/// Port-only (Redux HD): the CPU draws, so the renderer's name says no graphics chip: a report names the adapter that
/// drives the primary display, where the system says it, and leaves it out where it doesn't.
/// </summary>
TEST_CASE_ISOLATED("game: a report of a game the CPU draws names the primary display's graphics adapter")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    // After the game's start, which reads REPORTS off from PREFS and starts the reports itself.
    StartReporting(reports);
    const auto display = [&reports]
    {
        ReportMatch(reports, [] {});
        const std::string from = From(reports, R"("display":)");
        return from.substr(0, from.find('}'));
    };

    CHECK(display().contains(R"("renderer":"software ()"));
    CHECK(!display().contains(R"("adapter")"));
    reports.Log->Adapter = "Intel(R) HD Graphics 4400";
    CHECK(display().ends_with(R"(,"adapter":"Intel(R) HD Graphics 4400")"));
}

/// <summary>
/// Port-only (Redux HD): a game whose archives or display never open never reaches the main menu, where the reports
/// start: the start after a crash sends it once the settings are read, before either opens.
/// </summary>
TEST_CASE_ISOLATED("game: a start's crash is sent by the next start before its archives and display open, and once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    StartReporting(reports);
    MCTelemetry::Quit();
    // The start that crashes opening its display, then the next, which reads REPORTS on from PREFS.
    reports.Restart();
    reports.Log->Crash = MCTelemetry::MCCrash{.What = "EXC_BAD_ACCESS SIGSEGV", .Frames = {}};
    reports.Restart();
    reports.Log->AnswerAtOnce = HttpOk;
    {
        MCFitIniFile file;
        REQUIRE_EQ(file.Create(MCFileSystem::SettingsToWrite(PrefsFile)), 0);
        file.WriteBlock(PrefsBlock);
        file.WriteIdLong("PrefsVersion", PrefsVersion);
        file.WriteIdBoolean("Reports", true);
    }

    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(!reports.Log->Requests.empty());
    CHECK(Holds(reports.Log->Requests[0].second, R"("kind":"crash")"));
    CHECK(Holds(reports.Log->Requests[0].second, R"("phase":"starting")"));
    CHECK(!reports.Log->DisplayOpen[0]);
    CHECK(!reports.Log->ArchivesOpen[0]);
    const auto crashes = std::ranges::count_if(reports.Log->Requests, [](const auto& request)
                                               { return Holds(request.second, R"("kind":"crash")"); });
    CHECK_EQ(crashes, 1);
    CHECK(MCTelemetry::Reporting());
}

/// <summary>
/// A game a lobby starts never shows the main menu: its room (the session screen) shows the reports' notice instead,
/// once: not again each frame while it shows, nor as the room is shown again for a player who joins. Over the remade
/// room (stage 4) the notice has the keys, a guest's join leaving it on top; Escape closes it, as seen.
/// </summary>
TEST_CASE_ISOLATED("game: a lobby's session screen shows the reports' notice once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    MCTestGuest::Guest guest("ANN");
    const std::shared_ptr<MCRmlScreen> notice = NoticeOverLobbyRoom("29825", reports);
    MCScreenInput::SaveWindowShot("reports notice session screen");

    // A guest joins while it shows: still the one notice on top, with the keys.
    REQUIRE(guest.Join(*MultiPlayer()->SessionManager->DirectPlay, "127.0.0.1:29825"));
    REQUIRE(MCTestGuest::SettleUntil([&] { return MCTestGuest::RoomShows(guest.Id()); }));
    MCTestGuest::Settle();
    CHECK(RemadeNotice() == notice);
    CHECK(HasKeys(*notice));

    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGuest::Settle();
    NoticeAnsweredOverRoom();
    CHECK(!GlobalLog()->Message->IsShowing());
}

/// <summary>The reports' notice over a lobby's remade room: Enter, as OK.</summary>
TEST_CASE_ISOLATED("game: Enter closes the reports' notice over a lobby's room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    REQUIRE(NoticeOverLobbyRoom("28892", reports) != nullptr);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGuest::Settle();
    NoticeAnsweredOverRoom();
}

/// <summary>The reports' notice over a lobby's remade room: OK clicked (the mouse reaches it too).</summary>
TEST_CASE_ISOLATED("game: OK closes the reports' notice over a lobby's room")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    const std::shared_ptr<MCRmlScreen> notice = NoticeOverLobbyRoom("28896", reports);
    Rml::Element* ok = MCRemadeTest::Find(*notice, "yes");
    REQUIRE(ok != nullptr);
    MCTestGuest::RealClickOn(*ok);
    MCTestGuest::Settle();
    NoticeAnsweredOverRoom();
}

TEST_CASE_ISOLATED("game: where the law wants consent the main menu asks, and CANCEL leaves REPORTS off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    reports.Log->Countries = {"DE"};
    GRenderer = static_cast<int>(MCRendererKind::Software);
    // The saves pinned (none): the menu under the dialog the same whatever earlier tests left.
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK(reports.Log->Requests.empty());
    // Port-only (SPEC-menus.md's stage 6): the question remade, a dialog over the main menu, SEND with the focus.
    CHECK(!GlobalLog()->Question->IsShowing());
    const std::shared_ptr<MCRmlScreen> question = MCRemadeTest::OnTop<MCRmlScreen>();
    REQUIRE(question != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*question, "heading"), std::string("Send reports?"));
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
    REQUIRE(menus.has_value());
    CHECK(menus->get().Menus().Context().GetFocusElement() == MCRemadeTest::Find(*question, "yes"));
    CHECK(MCRemadeTest::Visible(*question, "no"));
    CHECK_EQ(MCRemadeTest::Words(*question, "ask"),
             std::string("Send reports of your computer, frame rates, settings and crashes, under a random ID, to help "
                         "MechCommander Redux run better?"));
    CHECK_EQ(MCRemadeTest::Words(*question, "kept"), std::string("No name or IP address is kept."));
    MCScreenInput::SaveWindowShot("reports question");
    // Port-only (stage 7): over the remade main menu, at the recorded frames' windows.
    MCScreenInput::RealMove(0, 0);
    MCMenusPictures::CheckWindowFrames(*MCInput::Display(), "main_menu_reports_question",
                                       {0xcda41240, 0xde18752d, 0xb3878e7f}, SettleMenusWindow);
    REQUIRE(MCRemadeTest::Press(*question, "no"));
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK(MCRemadeTest::OnTop<MCRmlScreen>() != question);
    CHECK(MCMainMenuScreens::MainOnTop());
    CHECK_EQ(GReports, 0);
    CHECK(!MCTelemetry::Reporting());
    CHECK(MCTelemetry::Prompt() == MCPrompt::None);
}

namespace
{
    /// <summary>
    /// Copies save <paramref name="from"/> as <paramref name="to"/>, its settings' text (its first packet) with
    /// <paramref name="was"/> made <paramref name="becomes"/>, as a damaged save's might be.
    /// </summary>
    void CopySaveChanged(std::string_view from, std::string_view to, std::string_view was, std::string_view becomes)
    {
        MCPacketFile in;
        REQUIRE_EQ(in.Open(GamePath(SavePath, from, ".sav")), 0);
        std::vector<std::vector<uint8_t>> packets;

        for (int32_t packet = 0; packet < in.GetNumPackets(); packet++)
        {
            REQUIRE_EQ(in.SeekPacket(packet), 0);
            std::vector<uint8_t>& data = packets.emplace_back(static_cast<size_t>(in.GetPacketSize()));
            REQUIRE_EQ(in.ReadPacket(packet, data), in.GetPacketSize());
        }

        in.Close();
        std::string settings(packets[0].begin(), packets[0].end());
        const size_t at = settings.find(was);
        REQUIRE(at != std::string::npos);
        settings.replace(at, was.size(), becomes);
        packets[0].assign(settings.begin(), settings.end());
        MCPacketFile out;
        REQUIRE_EQ(out.Create(GamePath(SavePath, to, ".sav")), 0);
        out.Reserve(static_cast<int32_t>(packets.size()));

        for (size_t packet = 0; packet < packets.size(); packet++)
        {
            out.WritePacket(static_cast<int32_t>(packet), packets[packet], MCPacketStorage::Nul);
        }

        out.Close();
    }

    /// <summary>The bytes and packets of save <paramref name="name"/>, as its report gives them.</summary>
    std::string FileJson(std::string_view name)
    {
        MCPacketFile file;
        REQUIRE_EQ(file.Open(GamePath(SavePath, name, ".sav")), 0);
        return std::format(R"("bytes":{},"packets":{})", file.FileSize(), file.GetNumPackets());
    }
}

/// <summary>
/// Each file the campaign's load refuses is reported at once, saying why, with what was read of it and never its name:
/// a save naming a mission past the campaign, one naming its end, one with a component entry gone, a save that isn't
/// there, and a start file of the game's that isn't.
/// </summary>
TEST_CASE_ISOLATED("game: each refused load is reported at once, saying why and what was read of the file")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t damagedEntry = 37;
    constexpr int32_t componentEntries = 50;
    const MCTestGame::KeepPrefs prefs;
    MCFakeReports reports;
    // Its saves in a folder of its own, gone with it whatever its result: a refused one left behind would be the next
    // test's to read.
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    MCTestGame::RunFrame(1.0f / 15.0f);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
    MCTestGame::RunFrame(1.0f / 15.0f);
    std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCRmlScreen> notice = RemadeNotice();
    REQUIRE(notice != nullptr);
    REQUIRE(MCRemadeTest::Press(*notice, "yes"));
    MCTestGame::RunFrame(1.0f / 15.0f);
    REQUIRE(MCTelemetry::Reporting());
    NewCampaign();
    REQUIRE(MCTestGame::FinishChanges());
    const int32_t good = logistics->CurrentMission;
    REQUIRE(good >= 0);
    const auto scenarios = static_cast<int32_t>(Mission()->Scenarios.size());
    REQUIRE_EQ(logistics->SaveCampaign("p3reported"), 0);
    const std::string mission = std::format("l MissionNumber={}\r\n", good);
    CopySaveChanged("p3reported", "p3past", mission, std::format("l MissionNumber={}\r\n", scenarios + 1));
    CopySaveChanged("p3reported", "p3end", mission, std::format("l MissionNumber={}\r\n", scenarios));
    CopySaveChanged("p3reported", "p3damaged", std::format("[Componant{}]", damagedEntry), "[Xomponant]");
    reports.Log->Requests.clear();

    // Loads <name> as the player (or the game) does: refused, and its report sent at once, without the name.
    const auto refused = [&](std::string_view name, std::string_view extension, bool player)
    {
        MCTest::Scope scope(name);
        const size_t before = reports.Log->Requests.size();
        CHECK(logistics->LoadCampaign(name, extension, false, player) != 0);
        CHECK_EQ(logistics->CurrentMission, -1);
        REQUIRE_EQ(reports.Log->Requests.size(), before + 1);
        const std::string report = reports.Log->Requests.back().second;
        CHECK(Holds(report, R"("kind":"load")"));
        CHECK(!Holds(report, name));
        return report;
    };

    const std::string read = std::format(R"("planet":0,"mission":{},"scenarios":{})", good, scenarios);
    CHECK(Holds(refused("p3past", ".sav", true),
                std::format(R"("load":{{"reason":"missionPast","file":"sav","player":true,{},"planet":0,)"
                            R"("mission":{},"scenarios":{}}}}})",
                            FileJson("p3past"), scenarios + 1, scenarios)));
    CHECK(Holds(refused("p3end", ".sav", true),
                std::format(R"("load":{{"reason":"campaignEnd","file":"sav","player":true,{},"planet":0,)"
                            R"("mission":{},"scenarios":{}}}}})",
                            FileJson("p3end"), scenarios, scenarios)));
    CHECK(Holds(refused("p3damaged", ".sav", true),
                std::format(R"("load":{{"reason":"components","file":"sav","player":true,{},{},"at":{},)"
                            R"("entries":{}}}}})",
                            FileJson("p3damaged"), read, damagedEntry, componentEntries)));

    {
        MCTest::ExpectAssert missing("campaign file NOT Valid", 2);
        CHECK(Holds(refused("p3missing", ".sav", true), R"("load":{"reason":"unopened","file":"sav","player":true}})"));
        CHECK(
            Holds(refused("p3missing", ".pkk", false), R"("load":{"reason":"unopened","file":"pkk","player":false}})"));
    }

    // The good save loads, and says nothing.
    const size_t reported = reports.Log->Requests.size();
    CHECK_EQ(logistics->LoadCampaign("p3reported", ".sav", false, true), 0);
    CHECK_EQ(logistics->CurrentMission, good);
    CHECK_EQ(reports.Log->Requests.size(), reported);
}
