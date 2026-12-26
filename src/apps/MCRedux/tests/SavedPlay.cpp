#include "stdafx.h"
#include "SavedPlay.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "platform/MCManualClock.h"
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
#include "save/MCBattleSave.h"
#include "save/MCMissionSave.h"
#include "save/MCSaveArchive.h"

#include <fstream>
#include <map>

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

    constexpr std::string_view SaveExtension = ".sav";
    constexpr std::string_view KeptExtension = ".txt";

    /// <summary>A battle's values by section and name, a name there again by its number.</summary>
    std::map<std::string, std::string> ValuesOf(std::string_view battle)
    {
        std::map<std::string, std::string> values;
        std::istringstream lines{std::string(battle)};
        std::string section;

        for (std::string line; std::getline(lines, line);)
        {
            if (line.starts_with('['))
            {
                section = line;
                continue;
            }

            const size_t equals = line.find('=');

            if (equals == std::string::npos)
            {
                continue;
            }

            const std::string name = std::format("{} {}", section, line.substr(0, equals));
            std::string key = name;

            for (int32_t again = 2; values.contains(key); again++)
            {
                key = std::format("{} ({})", name, again);
            }

            values.emplace(std::move(key), line.substr(equals + 1));
        }

        return values;
    }

    /// <summary>
    /// Whether every value <paramref name="file"/> and <paramref name="game"/> both name is the same; how many each
    /// names that the other doesn't (a build's own) is said.
    /// </summary>
    bool SameValues(std::string_view label, std::string_view file, std::string_view game)
    {
        const std::map<std::string, std::string> then = ValuesOf(file);
        const std::map<std::string, std::string> now = ValuesOf(game);
        size_t differ = 0;
        size_t gone = 0;

        for (const auto& [name, value] : then)
        {
            const auto found = now.find(name);

            if (found == now.end())
            {
                gone++;
            }
            else if (found->second != value && differ++ < MostShownLines)
            {
                std::cout << std::format("    {} {}: {} | {}\n", label, name, value.substr(0, 100),
                                         found->second.substr(0, 100));
            }
        }

        const size_t added = now.size() - (then.size() - gone);

        if (differ + gone + added > 0)
        {
            std::cout << std::format("    {}: of {} values {} differ, {} are the save's alone, {} this build's alone\n",
                                     label, then.size(), differ, gone, added);
        }

        return differ == 0;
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

auto MCSavedPlay::Fits(const MCBattleSave::MCWritten& written, std::string_view when) -> bool
{
    for (const std::string& misfit : written.Misfits)
    {
        std::cout << std::format("  {}: its save would be refused, {}\n", when, misfit);
    }

    return written.Misfits.empty();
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
    MCMissionSave::Play(name, MCFanCampaign::InPlayId(), MCMissionSave::MCComesIn::Paused);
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

auto MCSavedPlay::WriteKept(const std::filesystem::path& path, const MCKept& kept) -> void
{
    std::ofstream file(path, std::ios::binary);
    file << std::format("rate {}\nframe {}\nclock {}\n{}\n", kept.Rate, kept.Frame, kept.ClockPhase, kept.Cause);

    for (const MCTestGame::MCPartHashes& state : kept.States)
    {
        for (const uint32_t part : state)
        {
            file << std::format("{:08x} ", part);
        }

        file << '\n';
    }

    REQUIRE(file.good());
}

auto MCSavedPlay::ReadKept(const std::filesystem::path& path) -> std::optional<MCKept>
{
    std::ifstream file(path, std::ios::binary);
    MCKept kept;
    std::string name;

    if (!(file >> name >> kept.Rate >> name >> kept.Frame >> name >> kept.ClockPhase >> std::ws) ||
        !std::getline(file, kept.Cause) || kept.Rate <= 0)
    {
        return std::nullopt;
    }

    file >> std::hex;

    for (MCTestGame::MCPartHashes state{}; file >> state[0];)
    {
        for (size_t part = 1; part < state.size(); part++)
        {
            file >> state[part];
        }

        kept.States.push_back(state);
    }

    return kept.States.empty() ? std::nullopt : std::optional(std::move(kept));
}

auto MCSavedPlay::LoadKept(const std::filesystem::path& path, const std::function<void(int32_t, int32_t)>& frame)
    -> MCKeptLoad
{
    const std::string label = MCFileSystem::ToUtf8(path.stem());
    const std::optional<MCKept> kept = ReadKept(std::filesystem::path(path).replace_extension(KeptExtension));
    REQUIRE(kept.has_value());
    std::ifstream bytes(path, std::ios::binary);
    const std::expected<MCMissionSaveFile, std::string> file =
        MCMissionSaveFile::Read(label, {std::istreambuf_iterator<char>(bytes), {}});
    REQUIRE(file.has_value());

    if (const std::expected<void, MCMissionSave::MCRefused> loaded = MCMissionSave::Load(*file); !loaded.has_value())
    {
        std::cout << std::format("  {}: not loaded: {}\n", label, loaded.error().Why);
        return {};
    }

    MoveClockTo(kept->ClockPhase);
    MCKeptLoad is{.Loaded = true,
                  .ValuesSame = SameValues(label, file->Text("battle").value_or(""), MCBattleSave::Write()),
                  .PlayedSame = true};
    size_t played = 0;

    // The state at the save, then each frame's.
    for (; played < kept->States.size() && is.PlayedSame; played++)
    {
        if (played > 0)
        {
            frame(kept->Rate, kept->Frame + static_cast<int32_t>(played));
        }

        is.PlayedSame = InBattle() && MCTestGame::PartHashes() == kept->States[played];
    }

    std::cout << std::format("  {}: saved at {}, its values {}, played {} frames on: {}\n", label, kept->Cause,
                             is.ValuesSame ? "the same" : "NOT THE SAME", played - 1,
                             is.PlayedSame ? "the same" : "PARTED");

    if (!is.PlayedSame && InBattle())
    {
        const MCTestGame::MCPartHashes now = MCTestGame::PartHashes();

        for (size_t part = 0; part < now.size(); part++)
        {
            if (now[part] != kept->States[played - 1][part])
            {
                std::cout << std::format("    {} differ\n", MCTestGame::StatePartNames[part]);
            }
        }
    }

    return is;
}

auto MCSavedPlay::MCMoments::KeepIn(std::filesystem::path folder, std::string name, int32_t rate) -> void
{
    _KeepFolder = std::move(folder);
    _KeepName = std::move(name);
    _Rate = rate;
}

auto MCSavedPlay::MCMoments::Keep(const MCMoment& moment, size_t at) const -> void
{
    const auto first = _States.begin() + moment.Frame;
    const auto frames = std::min<std::ptrdiff_t>(_After + 1, _States.end() - first);
    const std::string name = std::format("{} {}", _KeepName, at);
    std::filesystem::create_directories(_KeepFolder);
    std::filesystem::copy_file(PathOf(moment.Name), _KeepFolder / (name + std::string(SaveExtension)),
                               std::filesystem::copy_options::overwrite_existing);
    WriteKept(_KeepFolder / (name + std::string(KeptExtension)), {.Rate = _Rate,
                                                                  .Frame = moment.Frame,
                                                                  .ClockPhase = moment.ClockPhase,
                                                                  .Cause = moment.Cause,
                                                                  .States = {first, first + frames}});
}

auto MCSavedPlay::MCMoments::Replay(std::string_view label) -> bool
{
    bool allSame = true;
    const auto last = static_cast<int32_t>(_States.size()) - 1;

    for (size_t at = 0; !_KeepFolder.empty() && at < _Moments.size(); at++)
    {
        Keep(_Moments[at], at);
    }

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
