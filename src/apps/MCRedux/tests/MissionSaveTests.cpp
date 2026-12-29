#include "stdafx.h"
#include "BattleState.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "SavedPlay.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "camera/MCMainWindow.h"
#include "camera/MCViewWindow.h"
#include "engine/MCCraterManager.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleModel.h"
#include "iface/MCMechBar.h"
#include "iface/MCOrderSink.h"
#include "iface/MCTacticalInterface.h"
#include "logistics/MCPauseScreen.h"
#include "logistics/MCSaves.h"
#include "main/MCGameContext.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
#include "object/MCBullet.h"
#include "object/MCBuilding.h"
#include "object/MCBuildingMarines.h"
#include "object/MCCommander.h"
#include "object/MCBattleMech.h"
#include "object/MCDebris.h"
#include "object/MCExplosion.h"
#include "object/MCForces.h"
#include "object/MCGate.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectType.h"
#include "object/MCGroupMoves.h"
#include "object/MCGroundVehicle.h"
#include "object/MCTeam.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "platform/MCFileSystem.h"
#include "platform/MCUtf8Path.h"
#include "save/MCBattleSave.h"
#include "save/MCMissionSave.h"
#include "save/MCMissionSaveFile.h"
#include "save/MCQuickSave.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTacticalMapLayout.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>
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
    using MCSavedPlay::WaitFor;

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
    std::expected<void, MCSaveFailure> RestoreInTheDark(const std::string& mission, std::string_view battle)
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
        const std::expected<void, MCSaveFailure> restored = RestoreInTheDark(mission, save.Saved);
        // A load waits here and there, which moves the clock.
        MoveClockTo(save.ClockPhase);

        if (!restored.has_value())
        {
            std::cout << std::format("  saved at turn {}: {}\n", save.Turn, restored.error().Why);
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
        MCBattleSave::MCWritten written = MCBattleSave::Written();
        const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
        CHECK(MCSavedPlay::Fits(written, std::format("turn {}", turn)));
        return {.Turn = turn,
                .WriteMs = took.count(),
                .Saved = std::move(written.Text),
                .ClockPhase = ClockPhase(),
                .Then = MCTestGame::PartHashes(),
                .Listed = Listings(),
                .Later = {}};
    }

    /// <summary>
    /// The battle up played from its first turn without a break, saved after each of <paramref name="savesAt"/> (in order); then each save
    /// loaded and the <paramref name="after"/> turns that followed it played again, each turn's state the same, and the
    /// whole battle at their end. A battle that ends on the way is compared as far as it went.
    /// </summary>
    void PlayedFrom(const MCPlay& play, const std::string& mission, const std::vector<int32_t>& savesAt, int32_t after)
    {
        REQUIRE(!savesAt.empty());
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

        if (saves.empty())
        {
            std::cout << std::format("  {}: over before its first save\n", mission);
            return;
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
        // The list reads no save longer (MCLogisticsCampaign's MostSaveFile), and a part is a packet.
        constexpr size_t MostSave = size_t{16} << 20;
        CHECK(packed->size() < MostSave);
        CHECK(slowest->Saved.size() < MostSave);
        std::cout << std::format(
            "  {}: {} saves loaded, {} turns after each; the slowest {:.1f} ms to write, {} bytes, {} in its file\n",
            mission, saves.size(), after, slowest->WriteMs, slowest->Saved.size(), packed->size());
    }

    /// <summary>The same for a mission of the campaign, from its start.</summary>
    void GoesOnTheSame(const MCPlay& play, const std::vector<int32_t>& savesAt, int32_t after)
    {
        if (MCTestGame::Available())
        {
            REQUIRE(MCTestGame::StartMission(play.Segment));
            PlayedFrom(play, MissionUp(), savesAt, after);
        }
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

    /// <summary>The frames a second the limits are tried at: a fast screen's, a mech's step caught part way.</summary>
    constexpr int32_t DrawnASecond = 120;

    /// <summary>
    /// The battle written after every frame at <paramref name="rate"/> a second: no limit a load holds a save's values
    /// to (MCSaveArchive::Expect) is broken by the battle itself.
    /// </summary>
    void EveryFrameLoads(const MCPlay& anyPlay, int32_t turns, int32_t rate)
    {
        REQUIRE(MCTestGame::StartMission(anyPlay.Segment));
        const MCPace pace(turns, Steady(rate));
        const MCPlay play = pace.Of(anyPlay);
        int32_t refused = 0;
        int32_t frame = 0;

        for (; std::cmp_less(frame, pace.Seconds.size()) && InBattle(); frame++)
        {
            play.Turn(frame);

            if (InBattle() && !MCSavedPlay::Fits(MCBattleSave::Written(), std::format("frame {}", frame)))
            {
                refused++;
            }
        }

        std::cout << std::format("  {} frames, {} would be refused\n", frame, refused);
        CHECK_EQ(refused, 0);
    }
}

/// <summary>
/// However fast it's drawn, a battle is never saved at a moment a load would refuse: a mech's legs at the frame its next
/// gesture starts from were, as it stopped (a good save of mission 16 refused, 15 Dec).
/// </summary>
TEST_CASE_ISOLATED("mission save: a busy battle drawn fast can be loaded from any of its frames")
{
    if (MCTestGame::Available())
    {
        constexpr int32_t Turns = 320;
        EveryFrameLoads(BusyPlay, Turns, DrawnASecond);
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

namespace
{
    /// <summary>Whether an object of the battle is of that class (and answers <paramref name="which"/>).</summary>
    bool HasObject(
        MCObjectClass objectClass, const std::function<bool(MCGameObject&)>& which = [](MCGameObject&) { return true; })
    {
        return ObjectList()->FindIf(
                   [&](MCBaseObject& object)
                   { return object.ObjectClass == objectClass && which(static_cast<MCGameObject&>(object)); }) !=
               nullptr;
    }

    bool HasUnit(const std::function<bool(MCMover&)>& which)
    {
        for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part); mover != nullptr && which(*mover))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>A kind of state a battle can be saved in, and whether the battle is in it now.</summary>
    struct MCKindOfState
    {
        std::string_view Name;
        std::function<bool()> Shows;
    };

    std::vector<MCKindOfState> KindsOfState()
    {
        return {
            {"a unit on its way",
             []
             {
                 return HasUnit(
                     [](MCMover& mover)
                     {
                         const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();
                         return pilot != nullptr &&
                                std::ranges::any_of(
                                    pilot->MoveOrders.Path, [](const std::unique_ptr<MCMovePath>& path)
                                    { return path != nullptr && path->CurStep > 0 && path->CurStep < path->NumSteps; });
                     });
             }},
            {"a path waiting to be found", [] { return PathManager().NumPathsInQueue() > 0; }},
            {"an order waiting its turn",
             []
             {
                 return HasUnit(
                     [](MCMover& mover)
                     { return mover.GetPilot() != nullptr && mover.GetPilot()->GetTacOrderQueueSize() > 0; });
             }},
            {"a 'Mech in the air", [] { return HasUnit([](MCMover& mover) { return mover.IsJumping() != 0; }); }},
            {"a unit withdrawing", [] { return HasUnit([](MCMover& mover) { return mover.IsWithdrawing() != 0; }); }},
            {"a shot in flight",
             [] { return HasObject(MCObjectClass::Bullet) || HasObject(MCObjectClass::ProjectileLaser); }},
            {"a strike on its way", [] { return HasObject(MCObjectClass::Artillery); }},
            {"a probe looking on", [] { return HasObject(MCObjectClass::CameraDrone); }},
            {"a mine's explosion",
             []
             {
                 return HasObject(MCObjectClass::Explosion, [](MCGameObject& object)
                                  { return object.GetObjectType()->ObjTypeNum == MineExplosion; });
             }},
            {"a building burning",
             []
             {
                 return HasObject(MCObjectClass::TreeBuilding, [](MCGameObject& object)
                                  { return static_cast<MCTreeBuilding&>(object).BurnTime > 0.0f; });
             }},
            {"a gate closing",
             []
             {
                 return HasObject(MCObjectClass::Gate,
                                  [](MCGameObject& object) { return static_cast<MCGate&>(object).IsClosing; });
             }},
            {"a turret up",
             []
             {
                 return HasObject(MCObjectClass::Turret, [](MCGameObject& object)
                                  { return static_cast<MCTurret&>(object).WeaponDeployed != 0; });
             }},
            {"a script's timer",
             [] { return GuiSystem().TimerManager->GetTimer(GuiSystem(), ScriptTimer) != nullptr; }},
            {"a crew bailed out", [] { return NumMarines > 0; }},
            {"an arm torn off, not yet flying",
             []
             {
                 return HasObject(MCObjectClass::Debris,
                                  [](MCGameObject& debris) { return static_cast<MCDebris&>(debris).JustCreated; });
             }},
        };
    }

    /// <summary>
    /// The busy battle with what it lacks: a mine under a unit, a gate let shut again, many orders in one turn and a way
    /// of several, a camera drone, an arm torn off.
    /// </summary>
    void StageEveryKind(int32_t turn)
    {
        constexpr int32_t OpensAt = 90;
        constexpr int32_t OpensFor = 15;
        constexpr int32_t MineAt = 100;
        constexpr int32_t OrdersAt = 110;
        constexpr int32_t ProbeAt = 130;
        constexpr int32_t ArmAt = 140;
        constexpr int32_t CameraDroneStrike = 3;
        constexpr float Ahead = 300.0f;
        Stage(turn);

        if (turn >= OpensAt && turn < OpensAt + OpensFor)
        {
            const std::shared_ptr<MCBaseObject> gate = ObjectList()->FindIf(
                [](MCBaseObject& object)
                { return object.ObjectClass == MCObjectClass::Gate && object.PartId != GatePart; });
            REQUIRE(gate != nullptr);
            static_cast<MCGate&>(*gate).OpenRequested = true;
        }

        if (turn == MineAt)
        {
            MCVector3D at = GetMoverFromPartId(PlayerPart + 2)->GetPosition();
            CreateExplosion(MineExplosion, at, MineSplashDamage, MineSplashRange * WorldUnitsPerMeter);
        }

        if (turn == OrdersAt)
        {
            AttackNearest(false, false);

            // One after another, as a player queues them.
            MCMover& unit = *GetMoverFromPartId(SecondLancePart);

            for (const float ahead : {Ahead, 2.0f * Ahead, 3.0f * Ahead})
            {
                MCWayPathPoint point;
                point.Location = unit.GetPosition() + MCVector3D(ahead, 0.0f, 0.0f);
                MCTacticalOrder order;
                order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
                order.InitWayPath(std::span(&point, 1));
                order.Pack();
                GameOrderSink().Queue(unit, order);
            }
        }

        if (turn == ProbeAt)
        {
            HomeCommander()->SetNumCameraDrones(1);
            CallArtillery(0, CameraDroneStrike, GetMoverFromPartId(EnemyPart)->GetPosition(), 1, 0);
        }

        if (turn == ArmAt)
        {
            MCMover& unit = *GetMoverFromPartId(SecondLancePart);
            REQUIRE(unit.ObjectClass == MCObjectClass::BattleMech);
            static_cast<MCBattleMech&>(unit).DestroyBodyLocation(MechLeftArm);
        }
    }
}

TEST_CASE_ISOLATED("walk route: a gate blown open, a way that wasn't there is looked for again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(StageSegment));
    MCTestGame::RunFrame(TurnSeconds);
    std::optional<MCGlobalMap::MCNoWay>& noWay = GlobalMoveMap().NoWay;
    noWay.emplace();
    MCTestGame::RunFrame(TurnSeconds);
    CHECK(noWay.has_value());
    ObjectOf<MCGate>(GatePart)->DestroyGate(false);
    CHECK(!noWay.has_value());
}

/// <summary>
/// Every kind of state a battle can be saved in (SPEC-mission-save.md, "In the suite"): the battle saved the first turn
/// it is in each, and going on the same from every one of them.
/// </summary>
TEST_CASE_ISOLATED("mission save: a battle saved in every kind of state goes on the same once loaded")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Turns = 480;
    constexpr int32_t After = 45;
    const MCPlay play{.Orders = StageEveryKind, .Looks = InView};
    const std::vector<MCKindOfState> kinds = KindsOfState();
    std::map<int32_t, std::string> found;
    std::vector<bool> seen(kinds.size());
    REQUIRE(MCTestGame::StartMission(play.Segment));
    const std::string mission = MissionUp();
    const std::string start = MCBattleSave::Write();
    const uint64_t phase = ClockPhase();

    for (int32_t turn = 0; turn < Turns && !std::ranges::all_of(seen, std::identity{}); turn++)
    {
        play.Turn(turn);
        REQUIRE(InBattle());

        for (size_t i = 0; i < kinds.size(); i++)
        {
            if (!seen[i] && kinds[i].Shows())
            {
                seen[i] = true;
                found[turn] += std::format("{}{}", found[turn].empty() ? "" : ", ", kinds[i].Name);
            }
        }
    }

    std::vector<int32_t> savesAt;

    for (const auto& [turn, names] : found)
    {
        std::cout << std::format("  turn {}: {}\n", turn, names);
        savesAt.push_back(turn);
    }

    for (size_t i = 0; i < kinds.size(); i++)
    {
        MCTest::Scope scope(kinds[i].Name);
        CHECK(seen[i]);
    }

    // The same battle from its start again, saved at each.
    REQUIRE(RestoreInTheDark(mission, start).has_value());
    MoveClockTo(phase);
    PlayedFrom(play, mission, savesAt, After);
}

/// <summary>
/// A unit the mission keeps back, brought in by its script (the Create call): saved before, as it comes and as it walks.
/// </summary>
TEST_CASE_ISOLATED("mission save: a battle saved as its script brings a unit in goes on the same once loaded")
{
    constexpr int32_t KeepsUnitsBack = 8;
    constexpr int32_t BroughtInAt = 30;
    MCPlay play = AnyMission(KeepsUnitsBack);
    play.Orders = [](int32_t turn)
    {
        SendInto(turn);

        if (turn == BroughtInAt)
        {
            REQUIRE(!Scenario()->CreatedParts.empty());
            const int32_t part = Scenario()->CreatedParts.front().PartId;
            Scenario()->CreateScenarioObject(part);
            REQUIRE(GetMoverFromPartId(part) != nullptr);
            CHECK(Scenario()->CreatedParts.front().Created);
        }
    };

    GoesOnTheSame(play, {BroughtInAt - 1, BroughtInAt, BroughtInAt + 30}, 60);
}

/// <summary>
/// Port-only (Redux HD; object/MCPassing.h): the player's whole force on one run, the faster ones going round the slower,
/// saved on the way.
/// </summary>
namespace
{
    /// <summary>A mission's eight units, run across its map together from the first turn, with BETTER PATHFINDING.</summary>
    MCPlay GroupRun()
    {
        constexpr int32_t EightUnits = 10;
        constexpr float RunsFor = 4000.0f;
        MCPlay play = AnyMission(EightUnits);
        play.Orders = [](int32_t turn)
        {
            GBetterPathfinding = 1;

            if (turn != 1)
            {
                return;
            }

            for (const std::shared_ptr<MCMover>& unit : HomeTeam()->GetRoster())
            {
                if (unit == nullptr || unit->IsDisabled() != 0 || unit->GetCommanderId() != HomeCommander()->GetId())
                {
                    continue;
                }

                MCVector3D goal = HomeTeam()->GetRoster().front()->GetPosition();
                goal.Y += RunsFor;
                MCTestGame::SendUnit(*unit, goal, true, unit->SelectionIndex);
            }
        };

        return play;
    }

    /// <summary>A save's text with the first line of a section that begins so changed by <paramref name="change"/>.</summary>
    std::string Changed(const std::string& saved, std::string_view section, std::string_view name,
                        const std::function<std::string(std::string_view)>& change)
    {
        std::string text = saved;
        const size_t head = text.find(std::format("[{}", section));
        REQUIRE(head != std::string::npos);
        const size_t from = text.find(std::format("\n{}", name), head) + 1;
        REQUIRE(from != std::string::npos + 1);
        const size_t end = text.find('\n', from);
        text.replace(from, end - from, change(std::string_view(text).substr(from, end - from)));
        return text;
    }

    /// <summary>For <see cref="Changed"/>: a line with <paramref name="value"/> in place of its own.</summary>
    auto With(std::string_view value) -> std::function<std::string(std::string_view)>
    {
        return [value](std::string_view line) { return std::format("{}={}", line.substr(0, line.find('=')), value); };
    }

    /// <summary>
    /// What a refused save's reports say failed: its kind, and its section (one ending in a space: any section that
    /// begins so, as "contact " for any contact) and field.
    /// </summary>
    struct MCFailedAt
    {
        MCSaveFault Fault = MCSaveFault::Unread;
        std::string_view Section;
        std::string_view Field;
    };

    /// <summary>
    /// That the game refuses a save, and says <paramref name="why"/> in the log; and that the reports would say what
    /// failed, <paramref name="at"/>.
    /// </summary>
    void Refused(const std::string& mission, const std::string& text, std::string_view why, const MCFailedAt& at)
    {
        const std::expected<void, MCSaveFailure> restored = RestoreInTheDark(mission, text);
        REQUIRE(!restored.has_value());
        const MCSaveFailure& failure = restored.error();
        std::cout << std::format("  refused: {} ({} [{}] {})\n", failure.Why, MCSaveFaultName(failure.Fault),
                                 failure.Section, failure.Field);
        CHECK(failure.Why.contains(why));
        CHECK_EQ(MCSaveFaultName(failure.Fault), MCSaveFaultName(at.Fault));
        CHECK_EQ(at.Section.ends_with(' ') ? failure.Section.substr(0, at.Section.size()) : failure.Section,
                 std::string(at.Section));
        CHECK_EQ(failure.Field, std::string(at.Field));
    }
}

TEST_CASE_ISOLATED("mission save: a group saved as its faster units pass the slower goes on the same once loaded")
{
    GoesOnTheSame(GroupRun(), {20, 90, 180, 300}, 150);
}

/// <summary>
/// Port-only (Redux HD; ai/MCOpenedGround.h): a unit on its way through forest burnt down in the battle, saved before it,
/// in it and past it. The route's areas and doors there are none of the map file's: they are found again from the tiles.
/// </summary>
TEST_CASE_ISOLATED("mission save: a unit saved on its way through forest burnt down goes on the same once loaded")
{
    // MIS0401's place in the campaign, from 1.
    constexpr int32_t ForestSegment = 19;
    constexpr int32_t SentAt = 2;
    MCPlay play = AnyMission(ForestSegment);
    const auto runner = []
    {
        const auto& roster = HomeTeam()->GetRoster();
        const auto unit = std::ranges::find_if(roster, [](const std::shared_ptr<MCMover>& mover)
                                               { return mover != nullptr && mover->IsDisabled() == 0; });
        REQUIRE(unit != roster.end());
        return *unit;
    };

    play.Orders = [&runner](int32_t turn)
    {
        GBetterPathfinding = 1;

        // From a road to a meadow, the forest between burnt down where it is thinnest.
        if (turn == SentAt)
        {
            for (const auto& [tileR, tileC] : {std::pair(56, 61), std::pair(56, 60), std::pair(55, 59)})
            {
                MCTestGame::BringDown(tileR, tileC);
            }

            const std::shared_ptr<MCMover> unit = runner();
            MCTestGame::PlaceUnit(*unit, MCTestGame::TileMiddle(63, 58));
            MCTestGame::SendUnit(*unit, MCTestGame::TileMiddle(47, 60), true, unit->SelectionIndex);
        }
        else if (turn == SentAt + 2)
        {
            const MCMoveOrders& orders = runner()->GetPilot()->MoveOrders;
            CHECK(std::ranges::any_of(std::span(orders.GlobalPath).first(static_cast<size_t>(orders.NumGlobalSteps)),
                                      [](const MCGlobalPathStep& leg)
                                      { return leg.ThruArea > GlobalMoveMap().NumAreas; }));
        }
    };

    GoesOnTheSame(play, {30, 90, 110, 130, 180}, 200);
}

/// <summary>
/// A player may change any HD setting between a save and its load: the battle comes back and goes on the same. What is on
/// the ground is the newest the other setting has room for (HDFootprints keeps three times as much).
/// </summary>
TEST_CASE_ISOLATED("mission save: a battle saved with every HD look on loads with them off, and the other way round")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SavedAt = 120;
    constexpr int32_t After = 60;
    const MCVector3D spot(0.0f, 0.0f, 0.0f);
    // (The game's start reads the settings it starts with.)
    MCTestGame::BootOptions.Started = [] { SetHd(MCHdKind::Looks, true); };

    for (const bool on : {true, false})
    {
        SetHd(MCHdKind::Looks, on);
        REQUIRE(MCTestGame::StartMission(BusyPlay.Segment));
        const std::string mission = MissionUp();

        for (int32_t turn = 0; turn <= SavedAt; turn++)
        {
            BusyPlay.Turn(turn);
        }

        // The ring gone round once, and half again.
        const auto slots = static_cast<int32_t>(CraterManager().Craters().size());
        REQUIRE(slots > 0);

        for (int32_t mark = 0; mark < slots + slots / 2; mark++)
        {
            CraterManager().Place(0, spot, mark);
        }

        const int32_t newest = slots + slots / 2 - 1;
        const MCSavedAt save = SaveNow(SavedAt);
        std::vector<MCTestGame::MCPartHashes> unbroken;

        for (int32_t turn = SavedAt + 1; turn <= SavedAt + After; turn++)
        {
            BusyPlay.Turn(turn);
            unbroken.push_back(MCTestGame::PartHashes());
        }

        SetHd(MCHdKind::Looks, !on);
        REQUIRE(RestoreInTheDark(mission, save.Saved).has_value());
        MoveClockTo(save.ClockPhase);
        CHECK(MCTestGame::PartHashes() == save.Then);

        const std::span<const MCCraterData> marks = CraterManager().Craters();
        const auto room = static_cast<int32_t>(marks.size());
        CHECK(room != slots);
        const int32_t kept = std::min(room, slots);
        const int32_t next = CraterManager().NextSlot();
        CHECK_EQ(next, kept % room);

        for (int32_t back = 0; back < kept; back++)
        {
            CHECK_EQ(marks[static_cast<size_t>((next - 1 - back + room) % room)].Rotation, newest - back);
        }

        CHECK_EQ(std::ranges::count(marks, -1, &MCCraterData::CraterShapeId), room - kept);

        for (int32_t turn = SavedAt + 1; turn <= SavedAt + After; turn++)
        {
            BusyPlay.Turn(turn);
            CHECK(MCTestGame::PartHashes() == unbroken[static_cast<size_t>(turn - SavedAt - 1)]);
        }

        // What changes play goes by the player's setting from the load on; none keeps the battle from coming back.
        SetHd(MCHdKind::Play, on);
        REQUIRE(RestoreInTheDark(mission, save.Saved).has_value());
        SetHd(MCHdKind::Play, !on);
        REQUIRE(RestoreInTheDark(mission, save.Saved).has_value());
        SetHd(MCHdKind::Play, false);
    }

    SetHd(MCHdKind::Looks, false);
}

/// <summary>A battle saved with the mouse on a building, whose highlight goes with the mouse once loaded, as before.</summary>
TEST_CASE_ISOLATED("mission save: a building under the mouse as a battle is saved is let go of once loaded")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SettleFrames = 10;
    constexpr int32_t ScanStep = 6;
    constexpr float MetersBeside = 80.0f;
    REQUIRE(MCTestGame::StartMission(BusyPlay.Segment));
    const std::string mission = MissionUp();
    int32_t part = -1;

    // The mouse moved over the battlefield until <paramref name="there"/>; whether it came.
    const auto scan = [](const std::function<bool(const MCTacticalInterface&)>& there)
    {
        const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
        REQUIRE(pane != nullptr);

        for (int32_t y = pane->GlobalY(); y < pane->GlobalY() + pane->Height(); y += ScanStep)
        {
            for (int32_t x = pane->GlobalX(); x < pane->GlobalX() + pane->Width(); x += ScanStep)
            {
                MCGuiEvent event;
                event.Clear();
                event.Type = MCGuiEventType::MouseMove;
                event.X = x;
                event.Y = y;
                event.Target = pane;
                TacticalInterface()->UpdateMouseState(event);

                if (there(*TacticalInterface()))
                {
                    return true;
                }
            }
        }

        return false;
    };

    const auto onBuilding = [&part](const MCTacticalInterface& iface)
    {
        const auto object = std::static_pointer_cast<MCGameObject>(LockObject(iface.MouseObject));
        part = object != nullptr && object->IsBuilding() != 0 && object->Selected != 0 ? object->PartId : -1;
        return part != -1;
    };

    for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
    {
        for (const std::shared_ptr<MCBaseObject> object : *list)
        {
            if (part == -1 && object->ObjectClass == MCObjectClass::Building)
            {
                // (The mouse finds only what the player's side sees: one of its units is put beside it.)
                MCVector3D at = static_cast<MCGameObject&>(*object).GetPosition();
                ActiveMainCamera()->SetPosition(at);
                at.X += MetersBeside * WorldUnitsPerMeter;
                GetMoverFromPartId(PlayerPart)->SetPosition(at);

                for (int32_t frame = 0; frame < SettleFrames; frame++)
                {
                    MCTestGame::RunFrame(TurnSeconds);
                }

                scan(onBuilding);
            }
        }
    }

    REQUIRE(part != -1);
    const std::string saved = MCBattleSave::Write();
    REQUIRE(RestoreInTheDark(mission, saved).has_value());
    const auto building = std::static_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(part));
    REQUIRE(building != nullptr);
    CHECK_EQ(building->Selected, 1);
    REQUIRE(scan([](const MCTacticalInterface& iface) { return LockObject(iface.MouseObject) == nullptr; }));
    CHECK_EQ(building->Selected, 0);
}

/// <summary>
/// Port-only: a building, tree building or turret a mission's script renamed (setbuildingname) keeps the name through a
/// save (it went back to its type's); a save from before names were kept loads with its type's.
/// </summary>
TEST_CASE_ISOLATED("mission save: a building or turret a script renamed keeps its name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(BusyPlay.Segment));
    const std::string mission = MissionUp();
    constexpr std::array Kinds = {MCObjectClass::Building, MCObjectClass::TreeBuilding, MCObjectClass::Turret};
    constexpr std::string_view Renamed = "Renamed";
    // The first of a kind that a script can name.
    const auto nameOf = [](MCObjectClass kind) -> std::string&
    {
        const std::shared_ptr<MCBaseObject> object =
            ObjectList()->FindIf([kind](MCBaseObject& any) { return any.ObjectClass == kind && any.PartId > 0; });
        REQUIRE(object != nullptr);
        return kind == MCObjectClass::Building       ? static_cast<MCBuilding&>(*object).Name
               : kind == MCObjectClass::TreeBuilding ? static_cast<MCTreeBuilding&>(*object).Name
                                                     : static_cast<MCTurret&>(*object).Name;
    };

    std::array<std::string, Kinds.size()> typeNames;

    for (size_t kind = 0; kind < Kinds.size(); kind++)
    {
        std::string& name = nameOf(Kinds[kind]);
        typeNames[kind] = name;
        name = std::format("{} {}", Renamed, kind);
    }

    const std::string saved = MCBattleSave::Write();
    REQUIRE(RestoreInTheDark(mission, saved).has_value());

    for (size_t kind = 0; kind < Kinds.size(); kind++)
    {
        CHECK_EQ(nameOf(Kinds[kind]), std::format("{} {}", Renamed, kind));
    }

    // The same save as an earlier release wrote it, no names in it.
    std::string older;
    std::istringstream lines(saved);

    for (std::string line; std::getline(lines, line);)
    {
        if (!line.contains(Renamed))
        {
            older += line;
            older += '\n';
        }
    }

    REQUIRE(older.size() < saved.size());
    REQUIRE(RestoreInTheDark(mission, older).has_value());

    for (size_t kind = 0; kind < Kinds.size(); kind++)
    {
        CHECK_EQ(nameOf(Kinds[kind]), typeNames[kind]);
    }
}

namespace
{
    /// <summary>Frames enough for the deck, or a change on it, to be drawn.</summary>
    constexpr int32_t DeckDrawnFrames = 10;

    void DeckFrames()
    {
        for (int32_t frame = 0; frame < DeckDrawnFrames; frame++)
        {
            MCTestGame::RunFrame(TurnSeconds);
        }
    }

    /// <summary><paramref name="object"/>'s part of the screen as shown now, row by row (what of it is on the screen).</summary>
    std::vector<uint8_t> PartShown(MCGuiObject& object)
    {
        const std::vector<uint8_t> screen = MCScreenInput::ShownScreen();
        const int32_t across = ScreenWindow()->Width();
        const int32_t down = ScreenWindow()->Height();
        std::vector<uint8_t> shown;

        for (int32_t y = std::max(object.GlobalY(), 0); y < std::min(object.GlobalY() + object.Height(), down); y++)
        {
            for (int32_t x = std::max(object.GlobalX(), 0); x < std::min(object.GlobalX() + object.Width(), across);
                 x++)
            {
                shown.push_back(screen[static_cast<size_t>(y) * static_cast<size_t>(across) + static_cast<size_t>(x)]);
            }
        }

        return shown;
    }

    /// <summary>The tactical map's part of the screen as shown now.</summary>
    std::vector<uint8_t> MapShown()
    {
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        REQUIRE(map != nullptr);
        return PartShown(*map);
    }

    /// <summary>The DATA page's pictures as loaded, by seat (none where a port has none).</summary>
    using MCDataPictures = std::array<std::vector<uint8_t>, MaxGroundVehicleSeats>;

    MCDataPictures DataPictures()
    {
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        REQUIRE(map != nullptr);
        MCDataPictures pictures;

        for (size_t seat = 0; seat < pictures.size(); seat++)
        {
            REQUIRE(map->InfoPorts[seat] != nullptr);

            if (map->InfoPorts[seat]->SharedFrame() != nullptr)
            {
                const std::span<const uint8_t> pixels = map->InfoPorts[seat]->Pixels();
                pictures[seat].assign(pixels.begin(), pixels.end());
            }
        }

        return pictures;
    }

    /// <summary>The part ids of the player's units with a card, in the bar's order.</summary>
    std::vector<int32_t> ForceParts()
    {
        std::vector<int32_t> parts;

        for (const std::shared_ptr<MCForceUnit>& unit : TacticalInterface()->Battle().Force)
        {
            if (GetMoverFromPartId(unit->PartId) != nullptr)
            {
                parts.push_back(unit->PartId);
            }
        }

        REQUIRE(!parts.empty());
        return parts;
    }

    /// <summary>
    /// The first ground vehicle up, given passengers in seats 0 and 2 of 3: the pilots of the player's second and last
    /// units (the first's, if it's alone).
    /// </summary>
    std::shared_ptr<MCGroundVehicle> VehicleWithPassengers()
    {
        constexpr uint8_t Seats = 3;
        const std::vector<int32_t> force = ForceParts();
        std::shared_ptr<MCGroundVehicle> vehicle;

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId && vehicle == nullptr; partId++)
        {
            vehicle = std::dynamic_pointer_cast<MCGroundVehicle>(GetMoverFromPartId(partId));
        }

        REQUIRE(vehicle != nullptr);
        vehicle->Seats = Seats;
        vehicle->Passengers[0] = GetMoverFromPartId(force.size() > 1 ? force[1] : force[0])->GetPilot();
        vehicle->Passengers[2] = GetMoverFromPartId(force.back())->GetPilot();
        REQUIRE(!vehicle->Passengers[0].expired());
        REQUIRE(!vehicle->Passengers[2].expired());
        return vehicle;
    }

    /// <summary>INTERFACE STYLE switched to MODERN and back mid-battle: CLASSIC's deck made again from the model.</summary>
    void StyleThereAndBack()
    {
        for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
        {
            GInterfaceStyle = std::to_underlying(style);
            TacticalInterface()->FollowStyleSetting();
            REQUIRE(TacticalInterface()->Style() == style);
            DeckFrames();
        }
    }

    /// <summary>The tactical map's place on the screen.</summary>
    std::pair<int32_t, int32_t> MapPlace()
    {
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        REQUIRE(map != nullptr);
        return {map->GlobalX(), map->GlobalY()};
    }
}

/// <summary>
/// A battle saved with DATA showing a 'Mech, or a vehicle with passengers, loads on DATA with that unit and its pictures,
/// drawn as before: the tactical map was made on its saved page before its pictures' ports, and the load crashed (0.9.1's
/// reports).
/// </summary>
TEST_CASE_ISOLATED("mission save: a battle saved on DATA showing a 'Mech or a vehicle with passengers loads on it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::string mission = MissionUp();
    const int32_t vehicle = VehicleWithPassengers()->PartId;

    for (const auto& [name, part, seats] :
         {std::tuple{"a 'Mech", PlayerPart, std::vector<size_t>{0}},
          std::tuple{"a vehicle with passengers", vehicle, std::vector<size_t>{0, 2}}})
    {
        MCTest::Scope scope{name};
        TacticalInterface()->ShowUnitData(part);
        DeckFrames();
        const MCDataPictures pictures = DataPictures();
        const std::vector<uint8_t> shown = MapShown();
        REQUIRE(!shown.empty());

        for (const size_t seat : seats)
        {
            REQUIRE(!pictures[seat].empty());
        }

        REQUIRE(RestoreInTheDark(mission, MCBattleSave::Write()).has_value());
        const MCBattleModel& battle = TacticalInterface()->Battle();
        CHECK(battle.Page == MCTacmapPage::Info);
        const std::shared_ptr<MCGameObject> data = battle.DataObject.lock();
        REQUIRE(data != nullptr);
        CHECK_EQ(data->PartId, part);
        CHECK(DataPictures() == pictures);
        DeckFrames();
        CHECK(MapShown() == shown);
    }
}

/// <summary>
/// The deck put away, then made again from the battle model, by a save's load or by INTERFACE STYLE switched to MODERN
/// and back: it lies away, but for its tabs, and comes back out to where it was. It was placed away before it was put on
/// the screen, which took the place away for its home: it never came back out for the rest of the mission.
/// </summary>
TEST_CASE_ISOLATED("mission save: a deck saved away loads away and comes back out, and so after the style's switch")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The right edge of the deck away: only its tabs, past it, show.
    static constexpr int32_t AwayRight = 2;
    REQUIRE(MCTestGame::StartMission(1));
    const std::string mission = MissionUp();
    DeckFrames();
    const std::pair<int32_t, int32_t> out = MapPlace();

    const auto awayThenOut = [&out](std::string_view how, const std::function<void()>& remake)
    {
        MCTest::Scope scope{std::string(how)};
        TacticalMap()->HideMe(true);
        DeckFrames();
        REQUIRE(TacticalInterface()->Battle().DeckHidden);
        remake();
        REQUIRE(TacticalInterface()->Battle().DeckHidden);
        CHECK_EQ(MapPlace().first + TacticalMap()->Width(), AwayRight);
        TacticalInterface()->ShowPage(MCTacmapPage::Map);
        DeckFrames();
        CHECK(!TacticalInterface()->Battle().DeckHidden);
        CHECK(MapPlace() == out);
    };

    awayThenOut("loaded", [&mission] { REQUIRE(RestoreInTheDark(mission, MCBattleSave::Write()).has_value()); });
    awayThenOut("the style switched there and back", StyleThereAndBack);
}

/// <summary>
/// The view zoomed out, then the deck made again from the battle model, by a save's load or by INTERFACE STYLE switched
/// to MODERN and back: the palette's zoom button shows it pushed, as it does whenever the view is zoomed out. It was
/// made unpushed, and was the wrong way round till the next zoom.
/// </summary>
TEST_CASE_ISOLATED(
    "mission save: the palette's zoom button shows the view zoomed out after a load and the style's switch")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The zoom as in play, not fixed.
    MCTestGame::BootOptions.FixedZoomHeight = 0.0f;
    REQUIRE(MCTestGame::StartMission(1));
    const std::string mission = MissionUp();
    DeckFrames();

    if (!TacticalInterface()->Battle().PaletteShown)
    {
        ::TogglePalette();
    }

    REQUIRE(TacticalInterface()->Battle().PaletteShown);

    const auto zoomedOutThen = [](std::string_view how, const std::function<void()>& remake)
    {
        MCTest::Scope scope{std::string(how)};

        if (!MCMainView()->ZoomedOut())
        {
            MCMainView()->ToggleZoom();
        }

        DeckFrames();
        REQUIRE(MCMainView()->ZoomedOut());
        REQUIRE(TacticalMap()->ToolButtons[7]->Pushed != 0);
        remake();
        REQUIRE(MCMainView()->ZoomedOut());
        CHECK(TacticalMap()->ToolButtons[7]->Pushed != 0);
    };

    zoomedOutThen("loaded", [&mission] { REQUIRE(RestoreInTheDark(mission, MCBattleSave::Write()).has_value()); });
    zoomedOutThen("the style switched there and back", StyleThereAndBack);
}

/// <summary>
/// The palette's arrow as the palette stands, pushed while it's open, as closing and opening it leave it: at a mission's
/// start that opens it (windows.fit's ShowPalette, OB-310), after a save's load and after INTERFACE STYLE switched to
/// MODERN and back. It was made up over the open palette, and stayed so till the palette was closed and opened again.
/// </summary>
TEST_CASE_ISOLATED(
    "mission save: the palette's arrow shows it open at a mission's start, after a load and the style's switch")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::string mission = MissionUp();
    DeckFrames();

    const auto arrowShowsPalette = [](std::string_view when)
    {
        MCTest::Scope scope{std::string(when)};
        CHECK_EQ(TacticalMap()->PaletteButton->Pushed != 0, TacticalInterface()->Battle().PaletteShown);
    };

    arrowShowsPalette("the mission's start");

    // windows.fit with the palette open (a test before may have saved it closed), read as a mission's start reads it,
    // over the arrow up.
    if (!TacticalInterface()->Battle().PaletteShown)
    {
        ::TogglePalette();
    }

    MCMission::SaveWindowStatus();
    TacticalMap()->PaletteButton->Pushed = 0;
    MCMission::LoadWindowStatus();
    DeckFrames();
    REQUIRE(TacticalInterface()->Battle().PaletteShown);
    arrowShowsPalette("the mission's start, the palette open");
    REQUIRE(RestoreInTheDark(mission, MCBattleSave::Write()).has_value());
    DeckFrames();
    arrowShowsPalette("loaded");
    StyleThereAndBack();
    arrowShowsPalette("the style switched there and back");
}

/// <summary>
/// A scroll key held as F8 loads this mission's quick save, its release lost with the screen the load leaves: the view
/// doesn't scroll on after it. The load let go of the keys the platform holds, not the battle's own, and the view
/// scrolled on till the key was pressed and let go again. An order's mode held by its key ends with it (EJECT's held
/// over a refusal ejected the pilot of the card clicked next); the palette's one-shot mode stays. Range rings a press of V
/// showed (TOGGLE) are off in the battle loaded, as in any that starts.
/// </summary>
TEST_CASE_ISOLATED("mission save: a scroll key held through F8's load doesn't scroll the view on after it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    REQUIRE(WaitFor([] { return !Scenario()->StartingUp; }));
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());

    const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface();
    REQUIRE(tactical != nullptr);

    // The palette's mode, chosen by a click, stays as the keys are let go.
    tactical->SetOneShotMode(MCInterfaceMode::Run);
    tactical->ReleaseHeldKeys();
    CHECK(tactical->CurrentMode() == MCInterfaceMode::Run);
    tactical->SetMode(MCInterfaceMode::None);

    // Held, as a scroll key's press and EJECT's key's leave them.
    const auto hold = [](MCTacticalInterface& held)
    {
        held.ScrollKeysHeld[0] = true;
        held.ScrollDirection = 0;
        held.SetMode(MCInterfaceMode::Eject);
        held.RangeRingsOn = true;
    };

    const auto letGo = [](std::string_view when)
    {
        MCTest::Scope scope{std::string(when)};
        const std::shared_ptr<MCTacticalInterface> now = TacticalInterface();
        REQUIRE(now != nullptr);
        CHECK_EQ(now->ScrollDirection, -1);
        CHECK(std::ranges::none_of(now->ScrollKeysHeld, std::identity()));
        CHECK(now->CurrentMode() == MCInterfaceMode::None);
    };

    hold(*tactical);
    MCQuickSave::Load();
    letGo("as F8 is pressed, before the load's fade");
    REQUIRE(MCScreenChange::Running());
    // Held again in the fade: the load lets go of them too.
    hold(*tactical);
    REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
    letGo("after the load");
    CHECK(!TacticalInterface()->RangeRingsOn);
}

namespace
{
    /// <summary>The unit DATA shows in a deck's case.</summary>
    enum class MCShownUnit : uint8_t
    {
        None,
        Mech,
        VehicleWithPassengers,
        EmptyVehicle,
        /// <summary>An empty vehicle, then something that doesn't move taken (a train's car clicked), which DATA doesn't take.</summary>
        Building,
    };

    /// <summary>A deck as a battle is saved: its page, the unit DATA shows, whether it's away, and the rest.</summary>
    struct MCDeckCase
    {
        MCTacmapPage Page = MCTacmapPage::Map;
        MCShownUnit Unit = MCShownUnit::None;
        bool Hidden = false;
        /// <summary>
        /// The palette open, the minimap zoomed in and scrolled, the view zoomed out, a lance linked, two units picked.
        /// </summary>
        bool Extras = false;
    };

    std::string CaseName(const MCDeckCase& deck)
    {
        constexpr std::array<std::string_view, 4> Pages = {"map", "DATA", "mission", "salvage"};
        constexpr std::array<std::string_view, 5> Units = {"no unit", "a 'Mech", "a vehicle with passengers",
                                                           "an empty vehicle", "an empty vehicle, a building clicked"};
        return std::format("{} page, {}{}{}", Pages[static_cast<size_t>(deck.Page)],
                           Units[static_cast<size_t>(deck.Unit)], deck.Hidden ? ", away" : "",
                           deck.Extras ? ", palette, zooms, link, picks" : "");
    }

    /// <summary>The parts a deck's cases show and pick.</summary>
    struct MCDeckParts
    {
        /// <summary>The player's first unit, and their second (the first, if it's alone).</summary>
        int32_t Mech = 0;
        int32_t Second = 0;
        int32_t Vehicle = 0;
        int32_t Building = 0;
    };

    /// <summary>The deck's state as the battle model, the controller and the view hold it, in words.</summary>
    std::string DeckState()
    {
        const MCTacticalInterface& iface = *TacticalInterface();
        const MCBattleModel& battle = iface.Battle();
        const std::shared_ptr<MCGameObject> data = battle.DataObject.lock();
        const MCMinimap& minimap = battle.Minimap();
        const std::pair<int32_t, int32_t> place = MapPlace();
        std::string picked;

        for (const int32_t part : iface.SelectedMovers)
        {
            picked += std::format(" {:x}", part);
        }

        return std::format("deck at {},{}, page {}, DATA {:x}, away {}, palette {}, minimap {}x at {},{}, view out {}, "
                           "linked {}, picked{}",
                           place.first, place.second, std::to_underlying(battle.Page),
                           data != nullptr ? data->PartId : -1, battle.DeckHidden, battle.PaletteShown, minimap.Zoom,
                           minimap.ScrollX, minimap.ScrollY, MCMainView()->ZoomedOut(), battle.IsLinked(0), picked);
    }

    /// <summary>The minimap zoomed in or out as its keys do (the map's own message), till it's at <paramref name="zoom"/>.</summary>
    void ZoomMinimapTo(int32_t zoom)
    {
        MCMinimap& minimap = TacticalInterface()->Battle().Minimap();

        while (minimap.Zoom != zoom)
        {
            const int32_t was = minimap.Zoom;
            APostMessage(*TacticalMap(),
                         minimap.Zoom < zoom ? MCTacmapLayout::EventZoomIn : MCTacmapLayout::EventZoomOut);
            MCTestGame::RunFrame(TurnSeconds);
            REQUIRE(minimap.Zoom != was);
        }
    }

    /// <summary>
    /// The deck as <paramref name="deck"/> asks, out (<see cref="PutDeckAway"/> puts it away), from the map page with
    /// nothing shown, the radio quiet (its speaker's card blinks, and a load leaves the radio quiet).
    /// </summary>
    void StageDeck(const MCDeckCase& deck, const MCDeckParts& parts)
    {
        MCTacticalInterface& iface = *TacticalInterface();
        MCBattleModel& battle = iface.Battle();
        REQUIRE(WaitFor([&battle] { return battle.Speaker.expired(); }));
        iface.ShowPage(MCTacmapPage::Map);
        DeckFrames();
        battle.DataObject.reset();
        const auto vehicle = std::static_pointer_cast<MCGroundVehicle>(GetMoverFromPartId(parts.Vehicle));
        REQUIRE(vehicle != nullptr);
        std::ranges::fill(vehicle->Passengers, std::weak_ptr<MCMechWarrior>());

        switch (deck.Unit)
        {
            case MCShownUnit::None:
                break;
            case MCShownUnit::Mech:
                iface.SetDataUnit(parts.Mech);
                break;
            case MCShownUnit::VehicleWithPassengers:
            {
                static_cast<void>(VehicleWithPassengers());
                iface.SetDataUnit(parts.Vehicle);
                break;
            }
            case MCShownUnit::EmptyVehicle:
                iface.SetDataUnit(parts.Vehicle);
                break;
            case MCShownUnit::Building:
            {
                // Something that doesn't move taken while DATA is closed (a train's car clicked), after a vehicle: DATA
                // keeps the vehicle.
                iface.SetDataUnit(parts.Vehicle);
                iface.SetDataUnit(parts.Building);
                REQUIRE(battle.DataObject.lock() != nullptr);
                REQUIRE(battle.DataObject.lock()->PartId == parts.Vehicle);
                break;
            }
        }

        constexpr int32_t ScrolledBy = 7;
        ZoomMinimapTo(deck.Extras ? 2 : 1);

        if (deck.Extras)
        {
            battle.Minimap().ScrollMap(ScrolledBy, ScrolledBy);
        }

        if (battle.PaletteShown != deck.Extras)
        {
            ::TogglePalette();
        }

        if (MCMainView()->ZoomedOut() != deck.Extras)
        {
            MCMainView()->ToggleZoom();
        }

        battle.SetLinked(0, deck.Extras);
        iface.ClearMechSelection();

        if (deck.Extras)
        {
            iface.SelectMech(parts.Mech);
            iface.SelectMech(parts.Second);
        }

        iface.ShowPage(deck.Page);
        DeckFrames();
    }

    /// <summary>The deck slid away, as its tab's click does.</summary>
    void PutDeckAway()
    {
        TacticalMap()->HideMe(true);
        DeckFrames();
        REQUIRE(TacticalInterface()->Battle().DeckHidden);
    }

    /// <summary>The deck's parts of the screen as shown now: the map's, its tabs' and its palette's when open.</summary>
    std::vector<uint8_t> DeckShown()
    {
        const std::shared_ptr<MCTacticalMap> map = TacticalMap();
        REQUIRE(map != nullptr);
        std::vector<uint8_t> shown = PartShown(*map);

        for (const MCGuiHandle<MCGuiObject>& part :
             std::to_array<MCGuiHandle<MCGuiObject>>({map->TabStrip, map->PaletteFrame}))
        {
            if (const std::shared_ptr<MCGuiObject> object = part.Lock(); object != nullptr && object->IsShowing())
            {
                std::ranges::copy(PartShown(*object), std::back_inserter(shown));
            }
        }

        return shown;
    }

    /// <summary>
    /// The 'Mech bar's cards and lance icons shown, one after another. (The bar spans the screen's foot, the world
    /// showing between them.)
    /// </summary>
    std::vector<uint8_t> CardsShown()
    {
        const std::shared_ptr<MCMechBar> bar = TacticalInterface()->MechBar.Lock();
        REQUIRE(bar != nullptr);
        std::vector<std::shared_ptr<MCGuiObject>> cards;
        std::ranges::copy(bar->Buttons(), std::back_inserter(cards));
        std::ranges::copy(bar->LanceIcons(), std::back_inserter(cards));
        std::vector<uint8_t> shown;

        for (const std::shared_ptr<MCGuiObject>& card : cards)
        {
            if (card != nullptr && card->IsShowing())
            {
                std::ranges::copy(PartShown(*card), std::back_inserter(shown));
            }
        }

        return shown;
    }

    /// <summary>
    /// The deck as the player sees it under the pause menu: its state in words, its pictures, and the deck (its tabs and
    /// palette too) and the 'Mech bar's cards on the screen (the world beyond them is the battle's, whose units' walking frames a load may start a
    /// frame apart).
    /// </summary>
    struct MCDeckSeen
    {
        std::string State;
        MCDataPictures Pictures;
        std::vector<uint8_t> Deck;
        std::vector<uint8_t> Cards;
    };

    MCDeckSeen SeeDeck()
    {
        if (!MCPauseScreen::Shows())
        {
            MCPauseScreen::OpenOverMission();
        }

        DeckFrames();

        // The objectives' marks blink on the map page in a pause: seen lit.
        if (TacticalInterface()->Battle().ShowsMapPage())
        {
            REQUIRE(WaitFor([] { return MCMinimap::MarkersLit; }));
        }

        // (DATA's pictures as they're seen: off DATA, its ports may keep the last unit DATA showed till it shows again.)
        const bool onData = TacticalInterface()->Battle().Page == MCTacmapPage::Info;
        return {.State = DeckState(),
                .Pictures = onData ? DataPictures() : MCDataPictures(),
                .Deck = DeckShown(),
                .Cards = CardsShown()};
    }

    /// <summary>How many of <paramref name="now"/>'s pixels differ from <paramref name="then"/>'s: nothing when none do.</summary>
    std::string PixelsDiffering(const std::vector<uint8_t>& then, const std::vector<uint8_t>& now)
    {
        if (now.size() != then.size())
        {
            return std::format("{} pixels, not {}", now.size(), then.size());
        }

        const size_t differ = std::transform_reduce(then.begin(), then.end(), now.begin(), size_t{0}, std::plus<>(),
                                                    std::not_equal_to<>());
        return differ == 0 ? std::string() : std::format("{} of {} pixels differ", differ, now.size());
    }

    /// <summary>The deck seen <paramref name="now"/> is <paramref name="then"/>: its state, its pictures and its pixels.</summary>
    void SameDeck(const MCDeckSeen& then, const MCDeckSeen& now)
    {
        CHECK_EQ(now.State, then.State);
        CHECK(now.Pictures == then.Pictures);
        CHECK_EQ(PixelsDiffering(then.Deck, now.Deck), "");
        CHECK_EQ(PixelsDiffering(then.Cards, now.Cards), "");
    }

    /// <summary>
    /// The deck seen now is <paramref name="then"/>; one that was away and <paramref name="out"/> before, brought out,
    /// is that, and goes away again.
    /// </summary>
    void SeesAgain(const MCDeckSeen& then, const std::optional<MCDeckSeen>& out, std::string_view when)
    {
        MCTest::Scope scope{std::string(when)};
        SameDeck(then, SeeDeck());

        if (out.has_value())
        {
            MCTest::Scope brought{"brought out"};
            TacticalMap()->HideMe(false);
            SameDeck(*out, SeeDeck());
            PutDeckAway();
        }
    }

    /// <summary>
    /// The deck played on from <paramref name="deck"/> to another page, unit, place and extras, so a load has the whole
    /// deck to put back.
    /// </summary>
    void StirDeck(const MCDeckCase& deck, const MCDeckParts& parts)
    {
        constexpr int32_t Pages = 4;

        if (MCPauseScreen::Shows())
        {
            MCSavedPlay::Resume();
        }

        const MCDeckCase other{.Page = static_cast<MCTacmapPage>((std::to_underlying(deck.Page) + 1) % Pages),
                               .Unit = deck.Unit == MCShownUnit::Mech ? MCShownUnit::VehicleWithPassengers
                                                                      : MCShownUnit::Mech,
                               .Hidden = !deck.Hidden,
                               .Extras = !deck.Extras};
        StageDeck(other, parts);

        if (other.Hidden)
        {
            PutDeckAway();
        }
    }

    /// <summary>
    /// Each of <paramref name="decks"/> staged, seen and saved from the pause menu, then played on to another deck and
    /// loaded (LOAD GAME's way), played on again and quick-loaded (F8's), and after each INTERFACE STYLE switched there
    /// and back: each time the deck the player saw.
    /// </summary>
    void DecksComeBack(std::span<const MCDeckCase> decks)
    {
        constexpr std::string_view SaveName = "the deck";
        const MCTestGame::SaveGameCleanup cleanup;
        // The zoom as in play, not fixed.
        MCTestGame::BootOptions.FixedZoomHeight = 0.0f;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        // (Saved once its start is over, as a player can.)
        REQUIRE(WaitFor([] { return !Scenario()->StartingUp; }));
        // The mouse aside, over the world clear of the deck, the bar, the force and the edges' scrolling: it starts in
        // the screen's middle, on the lead 'Mech the camera holds, whose card it lights (the mouse's, which a load
        // leaves to the next frame of play).
        const int32_t asideX = ScreenWindow()->Width() * 3 / 4;
        const int32_t asideY = ScreenWindow()->Height() / 8;
        MCScreenInput::RealMove(asideX, asideY);
        std::shared_ptr<MCGameObject> building;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                if (building == nullptr && object->ObjectClass == MCObjectClass::Building && object->PartId > 0 &&
                    ObjectList()->FindObjectFromPart(object->PartId) == object)
                {
                    building = std::static_pointer_cast<MCGameObject>(object);
                }
            }
        }

        REQUIRE(building != nullptr);
        const std::vector<int32_t> force = ForceParts();
        REQUIRE(GetMoverFromPartId(force[0])->ObjectClass == MCObjectClass::BattleMech);
        const MCDeckParts parts{.Mech = force[0],
                                .Second = force.size() > 1 ? force[1] : force[0],
                                .Vehicle = VehicleWithPassengers()->PartId,
                                .Building = building->PartId};
        MCSaves& saves = MCSaves::Game();

        for (const MCDeckCase& deck : decks)
        {
            MCTest::Scope scope{CaseName(deck)};

            if (MCPauseScreen::Shows())
            {
                MCSavedPlay::Resume();
            }

            StageDeck(deck, parts);
            std::optional<MCDeckSeen> out;

            // (Seen out, then put away in the same pause: the battle as it was.)
            if (deck.Hidden)
            {
                out = SeeDeck();
                PutDeckAway();
            }

            const MCDeckSeen seen = SeeDeck();
            REQUIRE(!saves.BeginWriteMission(std::string(SaveName), MCMissionSave::Take(), MCSaves::MCThen::Look)
                         .has_value());
            std::optional<MCSaves::MCWritten> written;
            REQUIRE(WaitFor(
                [&]
                {
                    // (Told once, and asked again after.)
                    written = written.has_value() ? written : saves.WriteEnded();
                    return written.has_value();
                }));
            REQUIRE(*written == MCSaves::MCWritten::Saved);
            MCQuickSave::Save();
            REQUIRE(MCQuickSave::Finish());

            StirDeck(deck, parts);
            MCSavedPlay::LoadAsAPlayer(std::string(SaveName));
            SeesAgain(seen, out, "loaded");
            StyleThereAndBack();
            SeesAgain(seen, out, "loaded, the style switched there and back");

            StirDeck(deck, parts);
            MCQuickSave::Load();
            REQUIRE(MCScreenChange::Running());
            REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
            // (F8 plays on.)
            REQUIRE(Mission()->State == MCMissionState::Scenario);
            CHECK(!MCPauseScreen::Shows());
            CHECK(!GamePaused);
            SeesAgain(seen, out, "quick-loaded");
            StyleThereAndBack();
            SeesAgain(seen, out, "quick-loaded, the style switched there and back");
        }
    }

    /// <summary>
    /// Every page, every kind of unit DATA shows, the deck out and away, and the extras on and off, each in one case at
    /// least: DATA with each unit, and a unit kept off DATA. (Every page with every unit, out and away, with and without
    /// the extras, is 80 cases and some minutes: what they found has tests of its own.)
    /// </summary>
    std::vector<MCDeckCase> SomeDecks()
    {
        using enum MCTacmapPage;
        using enum MCShownUnit;
        return {
            {.Page = Info, .Unit = Mech, .Hidden = false, .Extras = true},
            {.Page = Info, .Unit = VehicleWithPassengers, .Hidden = true, .Extras = false},
            {.Page = Info, .Unit = EmptyVehicle, .Hidden = true, .Extras = true},
            {.Page = Info, .Unit = Building, .Hidden = false, .Extras = false},
            {.Page = Map, .Unit = Mech, .Hidden = true, .Extras = true},
            {.Page = Mission, .Unit = VehicleWithPassengers, .Hidden = false, .Extras = false},
            {.Page = Salvage, .Unit = None, .Hidden = true, .Extras = true},
        };
    }
}

/// <summary>
/// The deck as a battle was saved comes back as the player saw it, loaded, quick-loaded, and with INTERFACE STYLE
/// switched there and back after each: every page, every kind of unit DATA shows, the deck out and away, the palette, the
/// minimap's zoom and scroll, the view's zoom, a lance linked and units picked. A load makes the deck again from the
/// battle model's saved state, which a mission's start never has.
/// </summary>
TEST_CASE_ISOLATED(
    "mission save: the deck comes back as saved, on each page and unit, loaded, quick-loaded and restyled")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::vector<MCDeckCase> decks = SomeDecks();
    DecksComeBack(decks);
}

/// <summary>
/// OB-297 (fixed): a weapon in none of a 'Mech's critical spaces (LosTech lists some) fires from hot spot 0, not from
/// whatever number lay past its body's locations: a loaded battle's shots left from another place than the unbroken's.
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech's weapon in none of its critical spaces fires from its hot spot 0")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint8_t NoLocation = 0xff;
    constexpr float MetersApart = 80.0f;
    constexpr int32_t MostTries = 60;
    REQUIRE(MCTestGame::StartMission(BusyPlay.Segment));
    MCMover& shooter = *GetMoverFromPartId(PlayerPart);
    const std::shared_ptr<MCMover> target = GetMoverFromPartId(EnemyPart);
    REQUIRE(shooter.ObjectClass == MCObjectClass::BattleMech);
    // What the original would find there: another hot spot's number, past the body's locations in their own memory.
    constexpr uint8_t Leftover = 4;
    const size_t locations = shooter.Body.size();
    shooter.Body.resize(size_t{NoLocation} + 1);
    shooter.Body.back().HotSpotNumber = Leftover;
    shooter.Body.resize(locations);
    const auto shots = [&shooter]
    {
        std::vector<std::shared_ptr<MCBullet>> flying;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                if (const auto bullet = std::dynamic_pointer_cast<MCBullet>(object);
                    bullet != nullptr && bullet->Owner.lock().get() == &shooter)
                {
                    flying.push_back(bullet);
                }
            }
        }

        return flying;
    };

    for (int32_t tries = 0; tries < MostTries && shots().empty(); tries++)
    {
        MCVector3D beside = shooter.GetPosition();
        beside.X += (tries % 2 == 0 ? MetersApart : -MetersApart) * WorldUnitsPerMeter;
        target->SetPosition(beside);

        for (int32_t weapon = shooter.NumOther; weapon < shooter.NumOther + shooter.NumWeapons; weapon++)
        {
            MCInventoryItem& item = shooter.Inventory[static_cast<size_t>(weapon)];
            item.BodyLocation = NoLocation;
            item.ReadyTime = 0.0f;
            shooter.FireWeapon(target, 0.0f, weapon, 0, -1, std::nullopt);
        }
    }

    const std::vector<std::shared_ptr<MCBullet>> flying = shots();
    REQUIRE(!flying.empty());

    for (const std::shared_ptr<MCBullet>& shot : flying)
    {
        CHECK_EQ(shot->OwnerHotSpot, 0);
    }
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
/// Tool (Port-only): <c>--mission-save-fits &lt;segment&gt;</c> plays that mission of the campaign for
/// <c>--mission-save-turns</c> (1500) in frames of <c>--mission-save-rate</c> a second (120), the battle written after
/// every one: no limit a load holds a save's values to is broken by the battle itself, however fast it's drawn.
/// </summary>
TEST_CASE_ISOLATED("tool: --mission-save-fits writes a mission's battle every frame, and each would load")
{
    const int32_t segment = Number("mission-save-fits", 0);

    if (segment == 0 || !MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t MostTurns = 1500;
    EveryFrameLoads(AnyMission(segment), Number("mission-save-turns", MostTurns),
                    Number("mission-save-rate", DrawnASecond));
}

/// <summary>
/// OB-319's saves: Operation 3's second mission (MIS0301) saved by 0.9.5 in its turrets' outage has the outage's timer
/// under the ambush's number, 7. Loaded here it keeps the time it had left, a bay taken by then or not, and the ambush's
/// own timer stays 7. This version's save loads as it was. Red before: the script asked after timer 8, found none, and the
/// turrets came on as the battle was loaded.
/// </summary>
TEST_CASE_ISOLATED("mission save: 0.9.5's battle saved in Operation 3's turrets' outage keeps the outage's time")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // MIS0301's place in the campaign, from 1.
    constexpr int32_t Segment = 14;
    // Block and place of the turrets' power, a turret it runs and a repair bay (the script's getterrainobjectpartid).
    constexpr std::pair<int32_t, int32_t> Power{42, 215};
    constexpr std::pair<int32_t, int32_t> Turret{49, 325};
    constexpr std::pair<int32_t, int32_t> Bay{49, 298};
    constexpr float MoreThanItTakes = 10000.0f;
    constexpr int32_t OutageMs = 70000;
    constexpr int32_t AmbushMs = 135000;
    constexpr int32_t OldNumber = 7;
    constexpr int32_t OwnNumber = 8;
    constexpr float SaveAfter = 20.0f;
    constexpr float Slack = 1.0f;
    REQUIRE(MCTestGame::StartMission(Segment));
    const std::string mission = MissionUp();
    const auto building = [](std::pair<int32_t, int32_t> place)
    {
        constexpr int32_t BlockPlaces = 400;
        constexpr int32_t PartsAPlace = 8;
        constexpr int32_t FirstTerrainPart = 0x1000;
        const auto found = std::dynamic_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(
            (place.first * BlockPlaces + place.second) * PartsAPlace + FirstTerrainPart));
        REQUIRE(found != nullptr);
        return found;
    };

    const auto playTo = [](float time)
    {
        while (ScenarioTime < time)
        {
            MCTestGame::RunFrame(TurnSeconds);
            REQUIRE(InBattle());
        }
    };

    // The scripts' timers running: each one's number and how long it runs.
    const auto timers = []
    {
        std::vector<std::pair<int32_t, int32_t>> running;

        for (int32_t i = 0; i < GuiSystem().TimerManager->NumTimers(); i++)
        {
            if (const std::shared_ptr<MCGuiTimer> timer = GuiSystem().TimerManager->GetTimer(i);
                timer->EventType == MCScriptTimerEvent)
            {
                running.emplace_back(timer->Id, static_cast<int32_t>(timer->Interval));
            }
        }

        return running;
    };

    using MCTimers = std::vector<std::pair<int32_t, int32_t>>;
    const MCTimers outage{{OwnNumber, OutageMs}};
    const MCTimers both{{OwnNumber, OutageMs}, {OldNumber, AmbushMs}};
    const float powerGone = ScenarioTime;
    MCWeaponShotInfo shot;
    shot.Damage = MoreThanItTakes;
    building(Power)->HandleWeaponHit(shot, 0);
    playTo(powerGone + SaveAfter);
    REQUIRE(building(Turret)->GetAwake() == 0);
    REQUIRE(timers() == outage);
    const std::string alone = MCBattleSave::Write();
    building(Bay)->SetCaptured();
    playTo(powerGone + 2.0f * SaveAfter);
    REQUIRE(timers() == both);
    const std::string withAmbush = MCBattleSave::Write();

    // As 0.9.5 wrote it: the outage's timer under the ambush's number.
    const auto older = [&](const std::string& save)
    {
        return Changed(save, "script timers]", "Timers=",
                       [&](std::string_view line)
                       {
                           const std::string own = std::format("{} {} {}", OwnNumber, MCScriptTimerEvent, OutageMs);
                           const std::string old = std::format("{} {} {}", OldNumber, MCScriptTimerEvent, OutageMs);
                           std::string text(line);
                           const size_t at = text.find(own);
                           REQUIRE(at != std::string::npos);
                           return text.replace(at, own.size(), old);
                       });
    };

    const auto goesOn = [&](std::string_view name, const std::string& save, const MCTimers& running)
    {
        const MCTest::Scope scope(name);
        REQUIRE(RestoreInTheDark(mission, save).has_value());
        CHECK(timers() == running);
        const std::shared_ptr<MCGameObject> turret = building(Turret);
        playTo(ScenarioTime + Slack);
        CHECK(turret->GetAwake() == 0);
        float on = 0.0f;

        while (on == 0.0f && ScenarioTime < powerGone + 2.0f * static_cast<float>(OutageMs) / 1000.0f)
        {
            MCTestGame::RunFrame(TurnSeconds);
            REQUIRE(InBattle());
            on = turret->GetAwake() != 0 ? ScenarioTime : 0.0f;
        }

        std::cout << std::format("  {}: the turrets on {:.1f} s after their power went\n", name, on - powerGone);
        CHECK(std::abs(on - powerGone - static_cast<float>(OutageMs) / 1000.0f) < Slack);
    };

    goesOn("0.9.5's, in the outage", older(alone), outage);
    goesOn("0.9.5's, a bay taken", older(withAmbush), both);
    goesOn("this version's", withAmbush, both);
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
    const auto changed = [&save](std::string_view section, std::string_view name,
                                 const std::function<std::string(std::string_view)>& change)
    { return Changed(save.Saved, section, name, change); };

    // Every section the battle has is one the reports may name.
    std::string unnamed;

    for (size_t head = save.Saved.find("\n["); head != std::string::npos; head = save.Saved.find("\n[", head + 1))
    {
        const std::string_view section =
            std::string_view(save.Saved).substr(head + 2, save.Saved.find(']', head) - head - 2);

        if (MCSaveReportSection(section) == "other")
        {
            unnamed += std::format("[{}]", section);
        }
    }

    CHECK_EQ(unnamed, std::string());

    const auto refused = [&mission](const std::string& text, std::string_view why, const MCFailedAt& at)
    { Refused(mission, text, why, at); };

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
        "other units", {MCSaveFault::OtherUnits, "mission's own", "Units"});
    // A script's variable that is a list of two now, and a line with more on it than its value.
    const size_t variable = save.Saved.find("\nStatic.", save.Saved.find("[script mission]")) + 1;
    const std::string name = save.Saved.substr(variable, save.Saved.find(':', variable) - variable) + "=";
    const std::string_view variableName = std::string_view(name).substr(0, name.size() - 1);
    refused(changed("script mission]", name, With("2 0 0")), "another size",
            {MCSaveFault::OtherSize, "script mission", variableName});
    refused(changed("battle]", "Turn=", [](std::string_view line) { return std::format("{} 1", line); }), "Turn",
            {MCSaveFault::Unread, "battle", "Turn"});
    // One that was a whole number and is a real one now.
    refused(changed("script mission]", "Static.",
                    [](std::string_view line)
                    {
                        REQUIRE(line.contains(":type=integer"));
                        return std::format("{}=real", line.substr(0, line.find('=')));
                    }),
            "another type", {MCSaveFault::OtherType, "script mission", variableName});
    // As many numbers, in lists of another shape: the script finds each by its row and column.
    refused(changed("script mission]", "Static.", [](std::string_view line)
                    { return std::format("{}=integer[3][2]", line.substr(0, line.find('='))); }),
            "another type", {MCSaveFault::OtherType, "script mission", variableName});

    // Numbers no battle of the game's has, as a save someone made could: counts past any list, and places in lists
    // that aren't there.
    refused(changed("sensors]", "_Sensors=", With("4000000000")), "too many",
            {MCSaveFault::TooMany, "sensors", "_Sensors"});
    refused(changed("contacts]", "_Pool=", With("60000000")), "too many", {MCSaveFault::TooMany, "contacts", "_Pool"});
    refused(changed("craters]", "_NextSlot=", With("100000")), "doesn't fit",
            {MCSaveFault::DoesntFit, "craters", "_NextSlot"});
    refused(changed("craters]", "_Craters.0.CraterShapeId=", With("500")), "CraterShapeId",
            {MCSaveFault::DoesntFit, "craters", "CraterShapeId"});
    refused(changed("craters]", "_Craters.0.CraterShapeId=", With("-2")), "CraterShapeId",
            {MCSaveFault::DoesntFit, "craters", "CraterShapeId"});
    // What two parts say of each other is checked once both are read, named by where the check looks.
    refused(changed("team 0]", "_LosContacts=", With("1 65000")), "doesn't agree",
            {MCSaveFault::DoesntAgree, "contact ", "TeamSlot"});
    refused(changed("team 0]", "Id=", With("7")), "Id", {MCSaveFault::DoesntAgree, "team 0", "Id"});
    // A sensor not at its own number: named by the sensor's section, as each check is by where it looks.
    refused(changed("sensor 0]", "Id=", With("1")), "sensor", {MCSaveFault::DoesntAgree, "sensor 0", "sensor"});
    // A unit of no side: it is taken down again with the battle, its ECM with it.
    const size_t walks = save.Saved.find("\nAppearance.CurrentGesture=");
    REQUIRE(walks != std::string::npos);
    const size_t unit = save.Saved.rfind("\n[", walks) + 2;
    const std::string mech = save.Saved.substr(unit, save.Saved.find(']', unit) + 1 - unit);
    const std::string_view key = std::string_view(mech).substr(0, mech.size() - 1);
    refused(changed(mech, "Team=", With("-")), "Team", {MCSaveFault::DoesntAgree, key, "Team"});
    // Another's contact: one thing on the sensors can't be two.
    const std::string_view contact = "\nPotentialContact=";
    const size_t own = save.Saved.find(contact, walks) + contact.size();
    const size_t other = save.Saved.find(contact, own) + contact.size();
    REQUIRE(own < other);
    const std::string others = save.Saved.substr(other, save.Saved.find('\n', other) - other);
    refused(changed(mech, "PotentialContact=", With(others)), "doesn't agree",
            {MCSaveFault::DoesntAgree, "contacts", "_Lists"});
    refused(changed(mech, "Appearance.CurrentFrame=", With("30000 30000 30000 30000")), "CurrentFrame",
            {MCSaveFault::DoesntFit, key, "Appearance.CurrentFrame"});
    refused(changed("page]", "Force.0.Lance=", With("-2")), "Lance", {MCSaveFault::DoesntFit, "page", "Force.0.Lance"});
    // A tile with a kind of road or bridge there is none of.
    refused(changed("movement map]", "Map.0=",
                    [](std::string_view line)
                    {
                        const size_t value = line.find('=') + 1;
                        return std::format("{}{}", line.substr(0, value), std::string(line.size() - value, 'f'));
                    }),
            "Overlay", {MCSaveFault::DoesntFit, "movement map", "Map.Overlay"});

    // An object's line that isn't its type, part and place, and a type no object is of.
    constexpr std::string_view ObjectsHead = "[objects]\n";
    const size_t object = save.Saved.find(ObjectsHead) + ObjectsHead.size();
    const std::string first = save.Saved.substr(object, save.Saved.find('=', object) - object);
    refused(changed("objects]", first + "=", With("x y z")), "can't be read",
            {MCSaveFault::ObjectLine, "objects", first});
    refused(changed("objects]", first + "=", With("99999 0 0")), "can be made",
            {MCSaveFault::NoObject, "objects", first});
    // A script's timer on an event no battle's timer is on.
    constexpr std::string_view TimersHead = "[script timers]\n";
    std::string timer = save.Saved;
    const size_t timers = timer.find(TimersHead);
    REQUIRE(timers != std::string::npos);
    timer.insert(timers + TimersHead.size(), "Timers=1 7 -5 100 0\n");
    refused(timer, "timer 7", {MCSaveFault::Timer, "script timers", "Timers"});

    // Past its side's list, the next sensor to look again is the first: where a sensor gone from it leaves the count.
    REQUIRE(RestoreInTheDark(mission, changed("team 0]", "NextSensorUpdate=", With("40"))).has_value());

    for (int32_t turn = SavedTurn + 1; turn <= SavedTurn + After; turn++)
    {
        BusyPlay.Turn(turn);
        REQUIRE(InBattle());
    }
}

TEST_CASE_ISOLATED(
    "mission save: a unit's route is refused where its doors don't join, and walked on whatever leg it's on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SavedTurn = 60;
    constexpr int32_t After = 120;
    const MCPlay play = GroupRun();
    REQUIRE(MCTestGame::StartMission(play.Segment));
    const std::string mission = MissionUp();

    for (int32_t turn = 0; turn <= SavedTurn; turn++)
    {
        play.Turn(turn);
    }

    const std::string saved = SaveNow(SavedTurn).Saved;
    const std::string_view route = "\nMoveOrders.Route=";
    size_t routed = saved.find(route);

    while (routed != std::string::npos && saved[routed + route.size()] == '0')
    {
        routed = saved.find(route, routed + 1);
    }

    REQUIRE(routed != std::string::npos);
    const size_t head = saved.rfind("\n[", routed) + 2;
    const std::string pilot = saved.substr(head, saved.find(']', head) + 1 - head);
    Refused(mission, Changed(saved, pilot, "MoveOrders.GlobalPath.0.GoalDoor=", With("0")), "GoalDoor",
            {MCSaveFault::DoesntFit, std::string_view(pilot).substr(0, pilot.size() - 1), "GoalDoor"});
    REQUIRE(RestoreInTheDark(mission, Changed(saved, pilot, "MoveOrders.Path.0.GlobalStep=", With("-1"))).has_value());

    for (int32_t turn = SavedTurn + 1; turn <= SavedTurn + After; turn++)
    {
        play.Turn(turn);
        REQUIRE(InBattle());
    }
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

    /// <summary>A save's line with every whole number in its value <paramref name="number"/> instead.</summary>
    std::string WithNumbers(const std::string& line, std::string_view number)
    {
        const size_t value = line.find('=') + 1;
        std::string changed = line.substr(0, value);

        for (std::string_view rest = std::string_view(line).substr(value); !rest.empty();)
        {
            const std::string_view word = rest.substr(0, rest.find(' '));
            const std::string_view digits = word.starts_with('-') ? word.substr(1) : word;
            const bool whole =
                !digits.empty() && std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; });
            changed += whole ? number : word;
            rest.remove_prefix(std::min(rest.size(), word.size() + 1));
            changed += rest.empty() ? "" : " ";
        }

        return changed;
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
/// <c>same</c>, the load gives that value itself in this battle; <c>seen as it's saved again</c>, the battle holds
/// another value and saving it again alone shows it: nothing the live comparison reads, nor these turns, goes by it.
/// <c>--mission-save-first &lt;k&gt;</c> starts at the k-th kind, after one that ended the run.
/// With <c>--mission-save-wild &lt;number&gt;</c>, each kind's whole numbers are that one instead, as a save someone made
/// could have them: refused, or played on, never the end of the run.
/// </summary>
TEST_CASE_ISOLATED(
    "tool: --mission-save-drops loads a save with each of its values left out, and says which are missed")
{
    const int32_t part = Number("mission-save-drops", 0);

    if (part == 0 || !MCTestGame::Available())
    {
        return;
    }

    const std::optional<std::string_view> wild = MCTest::Option("mission-save-wild");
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
            else if (wild.has_value())
            {
                without += WithNumbers(line.Text, *wild);
                without += '\n';
            }
        }

        // (Flushed: a value whose lack ends the run is the last named.)
        std::cout << std::format("  {} {}: ", at, all[at]) << std::flush;
        const std::expected<void, MCSaveFailure> restored = RestoreInTheDark(mission, without);
        MoveClockTo(save.ClockPhase);

        if (!restored.has_value())
        {
            std::cout << std::format("seen, refused ({})\n", restored.error().Why);
            continue;
        }

        // Put in wrong, what matters is that it plays on.
        if (wild.has_value())
        {
            for (int32_t turn = 1; turn <= after && InBattle(); turn++)
            {
                play.Turn(savedTurn + turn);
            }

            std::cout << "played on\n";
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

        std::cout << (parted.has_value() ? std::format("seen, {} turns on\n", *parted)
                                         : std::string("seen as it's saved again\n"));
    }
}
