#include "stdafx.h"
#include "SavedPlay.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCManualClock.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPauseScreen.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCForces.h"
#include "object/MCTeam.h"
#include "platform/MCFileSystem.h"
#include "save/MCMissionSave.h"

namespace
{
    constexpr uint64_t Millisecond = 1'000'000;
    /// <summary>The longest a load or a change of screen takes, in frames.</summary>
    constexpr int32_t MostWait = 3000;
    /// <summary>The most saves one play takes: a mission whose objectives flicker isn't saved at each.</summary>
    constexpr size_t MostMoments = 8;
    constexpr size_t MostShownLines = 12;

    MCManualClock& TestClock()
    {
        return dynamic_cast<MCManualClock&>(MCGameContext::Current().Clock());
    }

    bool InBattle()
    {
        return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario;
    }

    std::vector<int32_t> ObjectivesNow()
    {
        const MCObjectiveList& objectives = Scenario()->Objectives;
        std::vector<int32_t> statuses;

        for (int32_t at = 0; at < objectives.Count(); ++at)
        {
            statuses.push_back(static_cast<int32_t>(objectives[at].Status));
        }

        return statuses;
    }
}

auto MCSavedPlay::ClockPhase() -> uint64_t
{
    return TestClock().Nanoseconds() % Millisecond;
}

auto MCSavedPlay::MoveClockTo(uint64_t phase) -> void
{
    // (A move back wraps the count round, as the clock's sum then does.)
    TestClock().Advance(phase - ClockPhase());
}

auto MCSavedPlay::Listings() -> MCListings
{
    MCListings listings;

    for (size_t part = 0; part < listings.size(); part++)
    {
        listings[part] = MCTestGame::PartListing(static_cast<MCTestGame::MCStatePart>(part));
    }

    return listings;
}

auto MCSavedPlay::ShowDifferences(std::string_view name, const std::string& before, const std::string& after) -> void
{
    std::istringstream first(before);
    std::istringstream second(after);
    std::string a;
    std::string b;
    std::string section;
    size_t shown = 0;

    while (shown < MostShownLines)
    {
        const bool hasA = static_cast<bool>(std::getline(first, a));
        const bool hasB = static_cast<bool>(std::getline(second, b));

        if (!hasA && !hasB)
        {
            break;
        }

        if (hasA && a.starts_with('['))
        {
            section = a;
        }

        if (!hasA || !hasB || a != b)
        {
            std::cout << std::format("  {} {}: {} | {}\n", name, section, hasA ? a.substr(0, 160) : "(end)",
                                     hasB ? b.substr(0, 160) : "(end)");
            shown++;
        }
    }
}

auto MCSavedPlay::ShowDifferences(const MCListings& before, const MCListings& after) -> void
{
    for (size_t part = 0; part < before.size(); part++)
    {
        ShowDifferences(MCTestGame::StatePartNames[part], before[part], after[part]);
    }
}

auto MCSavedPlay::CampaignText() -> std::string
{
    constexpr std::array<std::string_view, 2> Clocks = {"LastScenarioTime", "LastLogisticsTime"};
    const std::expected<MCMissionLogisticsBridge::MCSaveParts, int32_t> parts =
        MCMissionLogisticsBridge::PackSaveGame("compared");
    REQUIRE(parts.has_value());
    std::string whole;

    for (const std::vector<uint8_t>& packet : parts->Packets)
    {
        std::istringstream lines(std::string(packet.begin(), packet.end()));

        for (std::string line; std::getline(lines, line);)
        {
            if (std::ranges::none_of(Clocks, [&line](std::string_view clock) { return line.contains(clock); }))
            {
                whole += line + '\n';
            }
        }
    }

    return whole;
}

auto MCSavedPlay::WaitFor(const std::function<bool()>& done) -> bool
{
    for (int32_t frame = 0; frame < MostWait && !done(); ++frame)
    {
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    }

    return done();
}

auto MCSavedPlay::Press(SDL_Scancode key) -> void
{
    MCScreenInput::SendKeyEvent(key, true);
    MCScreenInput::SendKeyEvent(key, false);
}

auto MCSavedPlay::PathOf(std::string_view name) -> std::filesystem::path
{
    return MCFileSystem::ResolveWrite(GamePath(SavePath, name, ".sav"));
}

auto MCSavedPlay::LoadAsAPlayer(const std::string& name) -> void
{
    MCMissionSave::Play(name, MCFanCampaign::InPlayId());
    REQUIRE(MCScreenChange::Running());
    REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
    REQUIRE(InBattle());
    REQUIRE(MCPauseScreen::Shows());
    REQUIRE(GamePaused);
}

auto MCSavedPlay::Resume() -> void
{
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(!MCPauseScreen::Shows());
    REQUIRE(!GamePaused);
}

MCSavedPlay::MCMoments::MCMoments(std::function<void(int32_t)> frame, int32_t frames, int32_t after)
    : _Frame(std::move(frame)), _Frames(frames), _After(after)
{
}

auto MCSavedPlay::MCMoments::CauseNow(int32_t frame) -> std::string
{
    std::string cause;

    if (_States.size() == 1)
    {
        cause = "the start";
    }
    else if (!_Met && HomeTeam() != nullptr && HomeTeam()->NumSensorContacts() > 0)
    {
        _Met = true;
        cause = "first contact";
    }
    else if (frame == _Frames / 2)
    {
        cause = "halfway";
    }

    if (std::vector<int32_t> now = ObjectivesNow(); now != _Objectives)
    {
        if (cause.empty() && !_Objectives.empty())
        {
            cause = "an objective";
        }

        _Objectives = std::move(now);
    }

    return cause;
}

auto MCSavedPlay::MCMoments::Played(int32_t frame) -> void
{
    if (!InBattle())
    {
        return;
    }

    _States.push_back(MCTestGame::PartHashes());

    if (_KeepsListings)
    {
        _Listings.push_back(Listings());
    }

    if (std::string cause = CauseNow(frame);
        !cause.empty() && _Moments.size() < MostMoments && MCMissionSave::CanSave())
    {
        Save(frame, std::move(cause));
    }
}

auto MCSavedPlay::MCMoments::Save(int32_t frame, std::string cause) -> void
{
    const std::string name = std::format("walk {}", _Moments.size());
    REQUIRE(MCMissionSave::Take().Write(PathOf(name)));
    _Moments.push_back(
        {.Frame = frame, .Cause = std::move(cause), .Name = name, .ClockPhase = ClockPhase(), .Listed = Listings()});
}

auto MCSavedPlay::MCMoments::Replay(std::string_view label) -> bool
{
    bool allSame = true;
    const auto last = static_cast<int32_t>(_States.size()) - 1;

    for (const MCMoment& moment : _Moments)
    {
        LoadAsAPlayer(moment.Name);
        Resume();
        MoveClockTo(moment.ClockPhase);
        bool same = MCTestGame::PartHashes() == _States[static_cast<size_t>(moment.Frame)];
        const bool toTheEnd = &moment == &_Moments.back();
        const int32_t until = toTheEnd ? last : std::min(moment.Frame + _After, last);
        int32_t frame = moment.Frame;

        if (!same)
        {
            ShowDifferences(moment.Listed, Listings());
        }

        while (same && frame < until)
        {
            _Frame(++frame);
            same = InBattle() && MCTestGame::PartHashes() == _States[static_cast<size_t>(frame)];
        }

        std::cout << std::format("  {}: saved at {} (frame {}), loaded and played {} frames on: {}\n", label,
                                 moment.Cause, moment.Frame, frame - moment.Frame, same ? "the same" : "PARTED");

        if (!same && InBattle())
        {
            const MCTestGame::MCPartHashes now = MCTestGame::PartHashes();

            for (size_t part = 0; part < now.size(); ++part)
            {
                if (now[part] != _States[static_cast<size_t>(frame)][part])
                {
                    std::cout << std::format("    {} differ\n", MCTestGame::StatePartNames[part]);
                }
            }

            if (_KeepsListings)
            {
                ShowDifferences(_Listings[static_cast<size_t>(frame)], Listings());
            }
        }

        allSame = allSame && same;
        std::error_code ignored;
        std::filesystem::remove(PathOf(moment.Name), ignored);
    }

    return allSame;
}
