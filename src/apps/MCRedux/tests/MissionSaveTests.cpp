#include "stdafx.h"
#include "BattleState.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "SavedPlay.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "gui/MCGuiSystem.h"
#include "main/MCGameContext.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCForces.h"
#include "object/MCMover.h"
#include "object/MCTeam.h"
#include "platform/MCFileSystem.h"
#include "platform/MCUtf8Path.h"
#include "save/MCBattleSave.h"
#include "save/MCMissionSaveFile.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <set>

// Port-only (the workspace's SPEC-mission-save.md, "Tests"): a battle saved and loaded goes on as if it had never been
// saved. The states compared are read from the live game by BattleState, never by the save's own code.

namespace
{
    using namespace MCBusyBattle;
    using MCSavedPlay::ClockPhase;
    using MCSavedPlay::Listings;
    using MCSavedPlay::MCListings;
    using MCSavedPlay::MoveClockTo;
    using MCSavedPlay::ShowDifferences;

    /// <summary>Each turn's state after a save, a hash a part.</summary>
    using MCPlayed = std::vector<MCTestGame::MCPartHashes>;

    void ShowParts(std::string_view when, const MCTestGame::MCPartHashes& wanted, const MCTestGame::MCPartHashes& got)
    {
        for (size_t part = 0; part < wanted.size(); part++)
        {
            if (wanted[part] != got[part])
            {
                std::cout << std::format("  {}: {} differ\n", when, MCTestGame::StatePartNames[part]);
            }
        }
    }

    constexpr int32_t TurnsASecond = 15;

    /// <summary>The battle a check plays, the same each time.</summary>
    struct MCPlay
    {
        int32_t Segment = StageSegment;
        /// <summary>A turn's orders, from the turn and the battle alone.</summary>
        std::function<void(int32_t)> Orders;
        /// <summary>Where the camera looks.</summary>
        std::function<MCVector3D(int32_t)> Looks;
        /// <summary>A turn's length in seconds.</summary>
        std::function<float(int32_t)> Seconds = [](int32_t) { return TurnSeconds; };

        void Turn(int32_t turn) const
        {
            Orders(turn);
            MCVector3D looksAt = Looks(turn);
            ActiveMainCamera()->SetPosition(looksAt);
            MCTestGame::RunFrame(Seconds(turn));
        }
    };

    /// <summary>A save, what the live game held then, and the whole battle <c>After</c> turns later.</summary>
    struct MCSavedAt
    {
        int32_t Turn = 0;
        /// <summary>How long the game's thread took over it.</summary>
        double WriteMs = 0.0;
        std::string Saved;
        uint64_t ClockPhase = 0;
        MCTestGame::MCPartHashes Then{};
        MCListings Listed;
        std::string Later;
    };

    bool InBattle()
    {
        return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario;
    }

    /// <summary>The mission's name in its campaign's list.</summary>
    std::string MissionUp()
    {
        return Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)];
    }

    /// <summary>
    /// The battle put back over the one up, its picture dark first: a load's fade on the tests' clock is 256 frames on
    /// the screen, most of its three seconds.
    /// </summary>
    std::expected<void, std::string> RestoreInTheDark(const std::string& mission, std::string_view battle)
    {
        std::ranges::fill(GuiSystem().CurrentPalette, MCVfxRgb{});
        return Mission()->RestoreBattle(mission, battle);
    }

    /// <summary>
    /// The save loaded over the mission loaded afresh: the battle it holds is the one that was saved, both as the save
    /// writes it and as the live game holds it. Whether it is.
    /// </summary>
    bool LoadsAsSaved(const std::string& mission, const MCSavedAt& save)
    {
        const std::expected<void, std::string> restored = RestoreInTheDark(mission, save.Saved);
        // A load waits here and there, which moves the clock.
        MoveClockTo(save.ClockPhase);

        if (!restored.has_value())
        {
            std::cout << std::format("  saved at turn {}: {}\n", save.Turn, restored.error());
        }

        REQUIRE(restored.has_value());
        const std::string again = MCBattleSave::Write();
        const bool same = save.Saved == again && MCTestGame::PartHashes() == save.Then;

        if (!same)
        {
            std::cout << std::format("  saved at turn {}:\n", save.Turn);
            ShowDifferences("the save", save.Saved, again);
            ShowDifferences(save.Listed, Listings());
        }

        CHECK(same);
        return same;
    }

    /// <summary>
    /// The battle as a save writes it, without what only its picture goes by: where on a unit its smoke comes out (the
    /// effects' own dice pick that, and start again at a load), and the box its pictures so far fill.
    /// </summary>
    std::string WholeBattle()
    {
        constexpr std::array<std::string_view, 2> PicturesOwn = {"SmokeHotSpot=", "Appearance.Shape"};
        std::istringstream lines(MCBattleSave::Write());
        std::string whole;

        for (std::string line; std::getline(lines, line);)
        {
            if (std::ranges::none_of(PicturesOwn, [&line](std::string_view own) { return line.starts_with(own); }))
            {
                whole += line;
                whole += '\n';
            }
        }

        return whole;
    }

    MCSavedAt SaveNow(int32_t turn)
    {
        const auto start = std::chrono::steady_clock::now();
        std::string saved = MCBattleSave::Write();
        const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
        return {.Turn = turn,
                .WriteMs = took.count(),
                .Saved = std::move(saved),
                .ClockPhase = ClockPhase(),
                .Then = MCTestGame::PartHashes(),
                .Listed = Listings(),
                .Later = {}};
    }

    /// <summary>
    /// The battle played once without a break, saved after each of <paramref name="savesAt"/> (in order); then each save
    /// loaded and the <paramref name="after"/> turns that followed it played again, each turn's state the same, and the
    /// whole battle at their end. A battle that ends on the way is compared as far as it went.
    /// </summary>
    void GoesOnTheSame(const MCPlay& play, const std::vector<int32_t>& savesAt, int32_t after)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        REQUIRE(!savesAt.empty());
        REQUIRE(MCTestGame::StartMission(play.Segment));
        const std::string mission = MissionUp();
        std::vector<MCSavedAt> saves;
        MCPlayed unbroken;
        // --battle-turn <turn>: that turn's fields shown where the two differ, to find the first value they part on.
        int32_t listedTurn = -1;
        MCListings listedThen;

        if (const std::optional<std::string_view> turn = MCTest::Option("battle-turn"); turn.has_value())
        {
            std::from_chars(turn->data(), turn->data() + turn->size(), listedTurn);
        }

        for (int32_t turn = 0; turn <= savesAt.back() + after && InBattle(); turn++)
        {
            play.Turn(turn);

            if (!InBattle())
            {
                std::cout << std::format("  the battle ended at turn {}\n", turn);
                break;
            }

            unbroken.push_back(MCTestGame::PartHashes());

            if (std::ranges::contains(savesAt, turn))
            {
                saves.push_back(SaveNow(turn));
            }

            for (MCSavedAt& save : saves)
            {
                if (turn == save.Turn + after)
                {
                    save.Later = WholeBattle();
                }
            }

            if (turn == listedTurn)
            {
                listedThen = Listings();
            }
        }

        for (const MCSavedAt& save : saves)
        {
            if (!LoadsAsSaved(mission, save))
            {
                continue;
            }

            const int32_t last = std::min(save.Turn + after, static_cast<int32_t>(unbroken.size()) - 1);
            bool same = true;

            for (int32_t turn = save.Turn + 1; turn <= last && same; turn++)
            {
                play.Turn(turn);
                const MCTestGame::MCPartHashes now = MCTestGame::PartHashes();
                const MCTestGame::MCPartHashes& wanted = unbroken[static_cast<size_t>(turn)];
                same = now == wanted;

                if (turn == listedTurn)
                {
                    ShowDifferences(listedThen, Listings());
                }

                if (!same)
                {
                    ShowParts(std::format("saved at turn {}, turn {}", save.Turn, turn), wanted, now);
                }
            }

            CHECK(same);

            if (same && !save.Later.empty())
            {
                const std::string later = WholeBattle();
                ShowDifferences(std::format("saved at turn {}, {} turns on", save.Turn, after), save.Later, later);
                CHECK(later == save.Later);

                // --mission-save-text <folder>: both saves there where they differ, to read.
                if (const std::optional<std::string_view> folder = MCTest::Option("mission-save-text");
                    folder.has_value() && later != save.Later)
                {
                    const std::filesystem::path to = MCFileSystem::FromUtf8(*folder);
                    std::ofstream(to / std::format("{}-unbroken.txt", save.Turn)) << save.Later;
                    std::ofstream(to / std::format("{}-loaded.txt", save.Turn)) << later;
                }
            }
        }

        // What a save costs: the game's thread stops for its text, and the file is made of it off the thread.
        const auto slowest = std::ranges::max_element(saves, {}, &MCSavedAt::WriteMs);
        MCMissionSaveFile file{.Header = mission, .Parts = {}, .Damaged = {}};
        file.Add("battle", slowest->Saved);
        const std::expected<std::vector<uint8_t>, std::string> packed = file.Pack();
        REQUIRE(packed.has_value());
        std::cout << std::format(
            "  {}: {} saves loaded, {} turns after each; the slowest {:.1f} ms to write, {} bytes, {} in its file\n",
            mission, saves.size(), after, slowest->WriteMs, slowest->Saved.size(), packed->size());
    }

    const MCPlay BusyPlay{.Orders = Stage, .Looks = InView};

    /// <summary>A mission's battle under orders made from the battle itself, the camera on the first unit still up.</summary>
    MCPlay AnyMission(int32_t segment)
    {
        const auto looks = [](int32_t) -> MCVector3D
        {
            for (const std::shared_ptr<MCMover>& mover : HomeTeam()->GetRoster())
            {
                if (mover != nullptr && mover->IsDisabled() == 0)
                {
                    return mover->GetPosition();
                }
            }

            return ActiveMainCamera()->GetPosition();
        };

        return {.Segment = segment, .Orders = SendInto, .Looks = looks};
    }

    /// <summary>
    /// A battle played in frames of other lengths than a turn's: each of its turns' orders given in the frame that
    /// reaches that turn's time, so the fight is the same one however fast it's drawn. A frame's length and orders come
    /// from its number alone, so one replayed after a load is the one played before.
    /// </summary>
    struct MCPace
    {
        /// <summary>Each frame's length in seconds, and how many turns have come due by its start.</summary>
        std::vector<float> Seconds;
        std::vector<int32_t> Due;

        /// <summary><paramref name="turns"/> turns in frames of <paramref name="length"/>'s milliseconds each.</summary>
        MCPace(int32_t turns, const std::function<double(int32_t)>& length)
        {
            constexpr double TurnMs = 1000.0 / TurnsASecond;
            // A frame that ends on a turn's time to within this reaches it, whatever the sum's rounding.
            constexpr double Near = 1e-6;

            for (double at = 0.0; Due.empty() || Due.back() <= turns;)
            {
                const double ms = length(static_cast<int32_t>(Seconds.size()));
                Seconds.push_back(static_cast<float>(ms / 1000.0));
                Due.push_back(static_cast<int32_t>(std::floor(at / TurnMs + Near)) + 1);
                at += ms;
            }
        }

        /// <summary>The frame that gives turn <paramref name="turn"/>'s orders.</summary>
        int32_t FrameOf(int32_t turn) const
        {
            return static_cast<int32_t>(std::ranges::upper_bound(Due, turn) - Due.begin());
        }

        MCPlay Of(const MCPlay& play) const
        {
            const auto orders = [this, play](int32_t frame)
            {
                const auto at = static_cast<size_t>(frame);

                for (int32_t turn = frame == 0 ? 0 : Due[at - 1]; turn < Due[at]; turn++)
                {
                    play.Orders(turn);
                }
            };

            return {.Segment = play.Segment,
                    .Orders = orders,
                    .Looks = [this, play](int32_t frame) { return play.Looks(Due[static_cast<size_t>(frame)] - 1); },
                    .Seconds = [this](int32_t frame) { return Seconds[static_cast<size_t>(frame)]; }};
        }
    };

    /// <summary>A frame's milliseconds at <paramref name="rate"/> a second.</summary>
    std::function<double(int32_t)> Steady(int32_t rate)
    {
        return [ms = 1000.0 / rate](int32_t) { return ms; };
    }

    /// <summary>
    /// A frame's milliseconds on a machine that can't keep one rate: 60 to 240 a second, now and then a frame of a tenth
    /// of a second or more.
    /// </summary>
    double Uneven(int32_t frame)
    {
        constexpr int32_t SlowEvery = 37;
        std::mt19937 dice(static_cast<uint32_t>(frame));
        return frame % SlowEvery == SlowEvery - 1 ? std::uniform_real_distribution(60.0, 220.0)(dice)
                                                  : std::uniform_real_distribution(1000.0 / 240.0, 1000.0 / 60.0)(dice);
    }

    /// <summary>
    /// <paramref name="play"/> in frames of <paramref name="length"/>'s milliseconds, saved after the frames that reach
    /// <paramref name="savesAt"/>'s turns and played <paramref name="after"/> turns on from each.
    /// </summary>
    void GoesOnTheSameAt(const std::function<double(int32_t)>& length, const MCPlay& play,
                         const std::vector<int32_t>& savesAt, int32_t after)
    {
        // (The last save's frames on can outrun its turns by one slow frame's.)
        const MCPace pace(savesAt.back() + 2 * after + 1, length);
        std::vector<int32_t> frames;

        for (const int32_t turn : savesAt)
        {
            frames.push_back(pace.FrameOf(turn));
        }

        GoesOnTheSame(pace.Of(play), frames, pace.FrameOf(savesAt.front() + after) - frames.front());
    }

    int32_t Number(std::string_view option, int32_t otherwise)
    {
        int32_t number = otherwise;

        if (const std::optional<std::string_view> text = MCTest::Option(option); text.has_value())
        {
            std::from_chars(text->data(), text->data() + text->size(), number);
        }

        return number;
    }
}

/// <summary>
/// Saved with a mech in the air, fires burning and a strike on its way (55), units walking and withdrawing (80), a gate
/// blown open and a turret rising (203), a jump from the second lance (305), the player's unit leaving (405) and crews
/// bailed out (455).
/// </summary>
TEST_CASE_ISOLATED("mission save: a busy battle saved at six moments goes on the same from each once loaded")
{
    GoesOnTheSame(BusyPlay, {55, 80, 203, 305, 405, 455}, 120);
}

/// <summary>The same battle drawn unevenly, as on a machine that can't keep a rate.</summary>
TEST_CASE_ISOLATED("mission save: a busy battle in frames of every length goes on the same once loaded")
{
    GoesOnTheSameAt(Uneven, BusyPlay, {55, 305}, 45);
}

/// <summary>
/// Tool (Port-only; SPEC-mission-save.md, "Every mission"): <c>--mission-save-check &lt;segment&gt;</c> plays that
/// mission of the campaign, saves it at <c>--mission-save-count</c> turns (10) picked by <c>--mission-save-seed</c> (1)
/// of the first <c>--mission-save-turns</c> (3000: 200 seconds), and loads each and plays <c>--mission-save-after</c>
/// (150) more: every turn the same as the unbroken battle.
/// </summary>
TEST_CASE_ISOLATED("tool: --mission-save-check saves a mission at random turns and each goes on the same once loaded")
{
    const int32_t segment = Number("mission-save-check", 0);

    if (segment == 0)
    {
        return;
    }

    std::mt19937 dice(static_cast<uint32_t>(Number("mission-save-seed", 1)));
    std::uniform_int_distribution<int32_t> turns(1, Number("mission-save-turns", 3000));
    std::set<int32_t> picked;

    while (std::cmp_less(picked.size(), Number("mission-save-count", 10)))
    {
        picked.insert(turns(dice));
    }

    const std::vector<int32_t> savesAt(picked.begin(), picked.end());
    const int32_t after = Number("mission-save-after", 150);
    // --mission-save-rate <n>: in frames of n a second (the turns above stay fifteenths); 0, uneven ones.
    const int32_t rate = Number("mission-save-rate", TurnsASecond);

    if (rate == TurnsASecond)
    {
        GoesOnTheSame(AnyMission(segment), savesAt, after);
        return;
    }

    GoesOnTheSameAt(rate == 0 ? std::function<double(int32_t)>(Uneven) : Steady(rate), AnyMission(segment), savesAt,
                    after);
}

/// <summary>
/// A save of another release (SPEC-mission-save.md, "After a new release"): what this one doesn't know is skipped, what
/// the save lacks stays as the mission starts it, and the battle plays on; a script's variable of another size, or a
/// mission with other units, isn't restored.
/// </summary>
TEST_CASE_ISOLATED("mission save: another release's save loads what it can, and is refused where the mission changed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SavedTurn = 120;
    constexpr int32_t After = 60;
    REQUIRE(MCTestGame::StartMission(BusyPlay.Segment));
    const std::string mission = MissionUp();

    for (int32_t turn = 0; turn <= SavedTurn; turn++)
    {
        BusyPlay.Turn(turn);
    }

    const MCSavedAt save = SaveNow(SavedTurn);
    // The save with the first line that begins so and all after it in its section changed by <c>change</c>.
    const auto changed = [&save](std::string_view section, std::string_view name,
                                 const std::function<std::string(std::string_view)>& change)
    {
        std::string text = save.Saved;
        const size_t head = text.find(std::format("[{}", section));
        REQUIRE(head != std::string::npos);
        const size_t from = text.find(std::format("\n{}", name), head) + 1;
        REQUIRE(from != std::string::npos + 1);
        const size_t end = text.find('\n', from);
        text.replace(from, end - from, change(std::string_view(text).substr(from, end - from)));
        return text;
    };

    const auto refused = [&mission](const std::string& text, std::string_view why)
    {
        const std::expected<void, std::string> restored = RestoreInTheDark(mission, text);
        REQUIRE(!restored.has_value());
        std::cout << std::format("  refused: {}\n", restored.error());
        CHECK(restored.error().contains(why));
    };

    // Values and whole sections this release has never heard of: the battle goes on as saved.
    const std::string later = changed("battle]", "Turn=", [](std::string_view line)
                                      { return std::format("{}\nMorale=12 high\nWeather.Wind=0x3f800000", line); }) +
                              "[weather fronts]\nFront.0=rain 4\n";
    REQUIRE(RestoreInTheDark(mission, later).has_value());
    MoveClockTo(save.ClockPhase);
    CHECK(MCTestGame::PartHashes() == save.Then);

    // Without a section it would have had: as the mission starts it, and it plays on.
    const std::string older = [&save]
    {
        std::string text = save.Saved;
        const size_t from = text.find("[craters]");
        REQUIRE(from != std::string::npos);
        text.erase(from, text.find("\n[", from) + 1 - from);
        return text;
    }();
    REQUIRE(RestoreInTheDark(mission, older).has_value());

    for (int32_t turn = SavedTurn + 1; turn <= SavedTurn + After; turn++)
    {
        BusyPlay.Turn(turn);
        REQUIRE(InBattle());
    }

    refused(
        changed("mission's own]", "Units=", [](std::string_view line) { return std::format("{} 9/extra/9", line); }),
        "other units");
    // A script's variable that is a list of two now, and a line with more on it than its value.
    refused(changed("script mission]", "Static.",
                    [](std::string_view line) { return std::format("{}=2 0 0", line.substr(0, line.find('='))); }),
            "another size");
    refused(changed("battle]", "Turn=", [](std::string_view line) { return std::format("{} 1", line); }), "Turn");
}

namespace
{
    /// <summary>The tools' battle: the mission <c>--mission-save-check</c> names, or the busy battle.</summary>
    MCPlay PlayAsked()
    {
        const int32_t segment = Number("mission-save-check", 0);
        return segment == 0 ? BusyPlay : AnyMission(segment);
    }

    /// <summary>A line of a save's text with its numbers left out: the same value of every unit, shot or group.</summary>
    std::string KindOf(std::string_view text)
    {
        std::string kind;

        for (const char c : text)
        {
            if (std::isdigit(static_cast<unsigned char>(c)) == 0)
            {
                kind += c;
            }
            else if (kind.empty() || kind.back() != '#')
            {
                kind += '#';
            }
        }

        // (An object's part is in hex: letters too.)
        for (const std::string_view object : {"part:", "[part:"})
        {
            if (kind.starts_with(object))
            {
                return std::string(object);
            }
        }

        return kind;
    }

    /// <summary>A save's text a line at a time, each with the kind of value it holds (none for a section's head).</summary>
    struct MCSavedLine
    {
        std::string Text;
        std::string Kind;
    };

    std::vector<MCSavedLine> LinesOf(const std::string& saved)
    {
        std::vector<MCSavedLine> lines;
        std::istringstream text(saved);
        std::string section;

        for (std::string line; std::getline(text, line);)
        {
            const size_t equals = line.find('=');

            if (line.starts_with('['))
            {
                section = KindOf(line);
                lines.push_back({.Text = std::move(line), .Kind = {}});
                continue;
            }

            lines.push_back({.Text = line, .Kind = std::format("{} {}", section, KindOf(line.substr(0, equals)))});
        }

        return lines;
    }
}

/// <summary>
/// Tool (Port-only; SPEC-mission-save.md; Factorio's heavy mode): <c>--mission-save-heavy &lt;turns&gt;</c> plays the busy
/// battle (or <c>--mission-save-check &lt;segment&gt;</c>'s mission) for that many turns, then again from its start, saved
/// and loaded after every turn of it: each time the save written again the same, and the battle the unbroken one's.
/// </summary>
TEST_CASE_ISOLATED("tool: --mission-save-heavy saves and loads a battle after every turn, and it plays the same")
{
    const int32_t turns = Number("mission-save-heavy", 0);

    if (turns == 0 || !MCTestGame::Available())
    {
        return;
    }

    const MCPlay play = PlayAsked();
    REQUIRE(MCTestGame::StartMission(play.Segment));
    const std::string mission = MissionUp();
    play.Turn(0);
    const MCSavedAt start = SaveNow(0);
    MCPlayed unbroken{MCTestGame::PartHashes()};

    for (int32_t turn = 1; turn <= turns && InBattle(); turn++)
    {
        play.Turn(turn);

        if (InBattle())
        {
            unbroken.push_back(MCTestGame::PartHashes());
        }
    }

    REQUIRE(LoadsAsSaved(mission, start));
    int32_t loads = 1;

    for (int32_t turn = 1; turn < static_cast<int32_t>(unbroken.size()); turn++, loads++)
    {
        play.Turn(turn);
        const MCTestGame::MCPartHashes& wanted = unbroken[static_cast<size_t>(turn)];
        const MCTestGame::MCPartHashes now = MCTestGame::PartHashes();
        ShowParts(std::format("turn {}, the {}th since a load each", turn, loads), wanted, now);
        REQUIRE(now == wanted);
        REQUIRE(LoadsAsSaved(mission, SaveNow(turn)));
    }

    std::cout << std::format("  {}: {} turns, saved and loaded after every one\n", mission, loads);
}

/// <summary>
/// Tool (Port-only; SPEC-mission-save.md, "The tests can fail"): <c>--mission-save-drops &lt;part&gt;</c> of
/// <c>--mission-save-parts &lt;n&gt;</c> saves the busy battle at turn <c>--mission-save-turn</c> (305), and loads it once
/// for each kind of value the save holds, with that kind left out, as if its routine had forgotten it. A line a kind:
/// <c>seen</c>, the live game's state parted at the load or in the turns after (<c>--mission-save-after</c>, 60);
/// <c>same</c>, the load gives that value itself in this battle; <c>UNSEEN</c>, the battle holds another value and no
/// comparison parted. <c>--mission-save-first &lt;k&gt;</c> starts at the k-th kind, after one that ended the run.
/// </summary>
TEST_CASE_ISOLATED(
    "tool: --mission-save-drops loads a save with each of its values left out, and says which are missed")
{
    const int32_t part = Number("mission-save-drops", 0);

    if (part == 0 || !MCTestGame::Available())
    {
        return;
    }

    const int32_t parts = Number("mission-save-parts", 1);
    const int32_t savedTurn = Number("mission-save-turn", 305);
    const int32_t after = Number("mission-save-after", 60);
    const MCPlay play = PlayAsked();
    REQUIRE(MCTestGame::StartMission(play.Segment));
    const std::string mission = MissionUp();

    for (int32_t turn = 0; turn <= savedTurn; turn++)
    {
        play.Turn(turn);
    }

    const MCSavedAt save = SaveNow(savedTurn);
    MCPlayed unbroken;

    for (int32_t turn = savedTurn + 1; turn <= savedTurn + after; turn++)
    {
        play.Turn(turn);
        REQUIRE(InBattle());
        unbroken.push_back(MCTestGame::PartHashes());
    }

    const std::vector<MCSavedLine> lines = LinesOf(save.Saved);
    std::set<std::string> kinds;

    for (const MCSavedLine& line : lines)
    {
        if (!line.Kind.empty())
        {
            kinds.insert(line.Kind);
        }
    }

    const std::vector<std::string> all(kinds.begin(), kinds.end());
    std::cout << std::format("  {}: {} kinds of value in the save\n", mission, all.size());

    for (size_t at = static_cast<size_t>(Number("mission-save-first", part - 1)); at < all.size();
         at += static_cast<size_t>(parts))
    {
        std::string without;

        for (const MCSavedLine& line : lines)
        {
            if (line.Kind != all[at])
            {
                without += line.Text;
                without += '\n';
            }
        }

        // (Flushed: a value whose lack ends the run is the last named.)
        std::cout << std::format("  {} {}: ", at, all[at]) << std::flush;
        const std::expected<void, std::string> restored = RestoreInTheDark(mission, without);
        MoveClockTo(save.ClockPhase);

        if (!restored.has_value())
        {
            std::cout << std::format("seen, refused ({})\n", restored.error());
            continue;
        }

        if (MCTestGame::PartHashes() != save.Then)
        {
            std::cout << "seen, at the load\n";
            continue;
        }

        if (MCBattleSave::Write() == save.Saved)
        {
            std::cout << "same\n";
            continue;
        }

        std::optional<size_t> parted;

        for (size_t turn = 0; turn < unbroken.size() && !parted.has_value(); turn++)
        {
            play.Turn(savedTurn + 1 + static_cast<int32_t>(turn));

            if (!InBattle() || MCTestGame::PartHashes() != unbroken[turn])
            {
                parted = turn + 1;
            }
        }

        std::cout << (parted.has_value() ? std::format("seen, {} turns on\n", *parted) : std::string("UNSEEN\n"));
    }
}
