#include "stdafx.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "platform/MCManualClock.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "iface/MCBattleModel.h"
#include "iface/MCInterfaceTypes.h"
#include "iface/MCTacticalInterface.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "main/MCMissionGlobals.h"
#include "abl/MCAblEffects.h"
#include "ai/MCRefit.h"
#include "mission/MCCoopIds.h"
#include "mission/MCCoopMission.h"
#include "object/MCBuilding.h"
#include "object/MCObjectSystem.h"
#include "mission/MCScenario.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "platform/MCInput.h"
#include "terrain/MCMinimap.h"
#include "vfx/MCVfx.h"

// Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission" and "Pause, ending early and marks"): a co-op
// mission's own controls where one game shows them: a mark's life and its look on the
// minimap, and the gate on the host's pause. Two and three games playing them together, over a co-op load, are
// CoopTests.cpp's ("pause, mark, strike and abort", "three co-op games").

namespace
{
    /// <summary>A frame of the game's pace.</summary>
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>Frames for the battle's layers to settle (a style made, laid out, drawn).</summary>
    constexpr int32_t SettleFrames = 3;
    /// <summary>The most frames the battle's start-up takes.</summary>
    constexpr int32_t MostStartFrames = 200;
    /// <summary>The player's first 'Mech in mission 1 (part 0x200).</summary>
    constexpr int32_t PlayerMechPart = 0x200;
    /// <summary>The co-op players' numbers whose marks the minimap test shows: three players'.</summary>
    constexpr int32_t MarkedPlayers = 3;
    /// <summary>How far apart, in the world's units, the minimap test's marks are made (a few of its pixels), the middle one's at the player's first 'Mech.</summary>
    constexpr float MarkSpacing = 400.0f;

    /// <summary>Runs <paramref name="frames"/> frames of the game's pace.</summary>
    void Frames(int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>Mission 1 booted in <paramref name="style"/>, its start-up over (single player's).</summary>
    void StartMissionOne(MCInterfaceStyle style)
    {
        MCTestGame::BootOptions.Started = [style] { GInterfaceStyle = std::to_underlying(style); };
        REQUIRE(MCTestGame::StartMission(1));
        MCTestGame::ParkCursor();

        for (int32_t frame = 0; frame < MostStartFrames && (Scenario()->StartingUp || Turn <= Scenario()->StartUpTurns);
             frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(!Scenario()->StartingUp);
        REQUIRE(Turn > Scenario()->StartUpTurns);
    }

    /// <summary>The minimap's objects as drawn now onto a canvas of its pane: the canvas.</summary>
    std::shared_ptr<MCWindow> DrawnMinimap()
    {
        MCMinimap& minimap = TacticalInterface()->Battle().Minimap();
        const MCPane kept = minimap.MapPane;
        const std::shared_ptr<MCWindow> canvas = MCWindow::Make(kept.X1 + 1, kept.Y1 + 1);
        const bool lit = MCMinimap::MarkersLit;
        MCMinimap::MarkersLit = false;
        minimap.MapPane = MCPane{canvas, kept.X0, kept.Y0, kept.X1, kept.Y1};
        minimap.DrawObjects();
        minimap.MapPane = kept;
        MCMinimap::MarkersLit = lit;
        return canvas;
    }

    /// <summary>How many of the minimap's pixels, drawn now, are each marked player's colour.</summary>
    std::array<size_t, MarkedPlayers> MarkPixels()
    {
        const std::shared_ptr<MCWindow> canvas = DrawnMinimap();
        std::array<size_t, MarkedPlayers> pixels{};

        for (int32_t player = 0; player < MarkedPlayers; player++)
        {
            pixels[static_cast<size_t>(player)] =
                static_cast<size_t>(std::ranges::count(canvas->Bytes(), MCCoopMission::MarkColor(player)));
        }

        return pixels;
    }
}

/// <summary>
/// A mark shows for a few seconds: its ring closes in on its spot over its first moments, then holds, and is gone at
/// its life's end. The battle model keeps a player's last mark only, and drops those past their life.
/// </summary>
TEST_CASE("co-op: a mark's ring closes in, then holds until its few seconds end")
{
    using namespace std::chrono_literals;
    const int32_t first = MCCoopMission::MarkRing(0ms);
    const int32_t closing = MCCoopMission::MarkRing(250ms);
    const int32_t held = MCCoopMission::MarkRing(1s);
    CHECK(first > closing);
    CHECK(closing > held);
    CHECK(held > 0);
    CHECK_EQ(MCCoopMission::MarkRing(MCBattleModel::MarkLife - 1ms), held);
    CHECK_EQ(MCCoopMission::MarkRing(MCBattleModel::MarkLife), 0);

    MCBattleModel battle;
    const auto now = std::chrono::steady_clock::now();
    battle.AddMark({.X = 1.0f, .Y = 2.0f, .PlayerNumber = 0, .Made = now - 4s});
    battle.AddMark({.X = 3.0f, .Y = 4.0f, .PlayerNumber = 1, .Made = now - 1s});
    battle.AddMark({.X = 5.0f, .Y = 6.0f, .PlayerNumber = 0, .Made = now});
    REQUIRE_EQ(battle.MarksAt(now).size(), size_t{2});
    CHECK_EQ(battle.MarksAt(now)[0].PlayerNumber, 1);
    CHECK_EQ(battle.MarksAt(now)[1].X, 5.0f);
    CHECK_EQ(battle.MarksAt(now + MCBattleModel::MarkLife - 1s).size(), size_t{1});
    CHECK(battle.MarksAt(now + MCBattleModel::MarkLife).empty());
}

/// <summary>
/// The co-op host's pause waits until every game has loaded the mission (its start sent to every game, the start-up
/// over), and is the host's alone: a guest's game can't pause it. Marks are a seated player's, in a co-op mission every
/// game has loaded.
/// No frame runs with the session up: mission 1 is single player's load, which a co-op host's updates can't carry.
/// </summary>
/// <summary>
/// Port-only (the workspace's SPEC-coop.md): a co-op mission's buildings are captured as single player's are, a captured
/// one never taken again and kept so by a script's setCaptureable; a match's can be captured back (1998's multiplayer).
/// Red before: co-op played the match's.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op mission's captured building stays captured, a match's can be taken back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartMissionOne(MCInterfaceStyle::Classic);
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29172", "BOB", "RECAPTURE", 2);
    REQUIRE(game != nullptr);
    std::shared_ptr<MCBuilding> building;
    ObjectList()->FindIf(
        [&building](MCBaseObject& object)
        {
            if (object.ObjectClass == MCObjectClass::Building)
            {
                building = std::dynamic_pointer_cast<MCBuilding>(object.shared_from_this());
            }

            return building != nullptr && building->IsDestroyed() == 0;
        });
    REQUIRE(building != nullptr);
    building->Captureable = true;
    const auto setCaptureable = [&building]
    {
        static_cast<void>(MCAblEffects::Apply(
            {.Routine = MCAblRoutineKey::SetCaptureable, .Integers = {static_cast<int32_t>(building->PartId), 1}}));
    };

    for (const bool coop : {true, false})
    {
        const MCTest::Scope scope(coop ? "co-op" : "a match");
        MCSetMatchFeaturesInForce(coop ? MCMatchFeature::Coop : 0);
        building->Captureable = true;
        building->SetCaptured();
        CHECK_EQ(building->IsCaptureable() != 0, !coop);
        setCaptureable();
        CHECK_EQ(building->IsCaptured() != 0, coop);
    }

    MCSetMatchFeaturesInForce(0);
}

/// <summary>
/// Port-only (RepairWalkOut): one rule in every kind of game, with no match rule: with RepairWalkOut a repaired mech walks
/// out of its bay by itself in a match and in co-op as in single player, the game running the unit deciding (a match
/// player's own, co-op's host for every seat). Red before: multiplayer kept the original's.
/// </summary>
TEST_CASE_ISOLATED("game: RepairWalkOut holds in a match and in co-op as in single player")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartMissionOne(MCInterfaceStyle::Classic);
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29173", "BOB", "WALKOUT", 2);
    REQUIRE(game != nullptr);

    for (const bool coop : {false, true})
    {
        MCSetMatchFeaturesInForce(coop ? MCMatchFeature::Coop : 0);

        for (const bool walkOut : {true, false})
        {
            const MCTest::Scope scope(
                std::format("{}, RepairWalkOut {}", coop ? "co-op" : "a match", walkOut ? "on" : "off"));
            GRepairWalkOut = walkOut ? 1 : 0;
            CHECK_EQ(MCRepairWalkOutInForce(), walkOut);
        }
    }

    MCSetMatchFeaturesInForce(0);
}

TEST_CASE_ISOLATED("game: a co-op host's pause is refused until every game has loaded the mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view HostName = "BOB";
    constexpr std::string_view HostKey = "bob-seat-key";
    constexpr int32_t Places = 3;
    StartMissionOne(MCInterfaceStyle::Classic);
    CHECK(!MCCoopMission::CanPause());
    CHECK(!MCCoopMission::CanMark());

    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29171", HostName, "COOPMISSION", Places);
    REQUIRE(game != nullptr);
    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    game->CoopSession = std::make_shared<MCCoopSession>();
    REQUIRE(game->CoopSession->Campaign.Seat(HostKey, HostName, game->SessionManager->MyPlayer()->Id).has_value());

    // Not every game has loaded it: refused, and no mark yet.
    game->InMission = false;
    CHECK(!MCCoopMission::CanPause());
    CHECK(!MCCoopMission::CanMark());

    // Every game has: the host's, and a seated player's mark.
    game->InMission = true;
    CHECK(MCCoopMission::CanPause());
    CHECK(MCCoopMission::CanMark());

    // Never a guest's.
    game->IsServer = 0;
    CHECK(!MCCoopMission::CanPause());
    game->IsServer = 1;

    // Outside co-op: neither.
    MCSetMatchFeaturesInForce(0);
    CHECK(!MCCoopMission::CanPause());
    CHECK(!MCCoopMission::CanMark());
}

/// <summary>
/// While a mission is paused, single player's or a co-op host's (the workspace's SPEC-coop.md, "Pause, ending early and
/// marks"), its script's timers (settimer, the wall clock's) stand still and go on after with the time they had left; an
/// ordinary timer runs on. Red before: the script's timer ran out in the pause (OB-295 in single player, as 1998's).
/// </summary>
TEST_CASE_ISOLATED("game: a pause stops the mission script's timers, in single player and co-op")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view HostName = "BOB";
    constexpr int32_t Places = 2;
    // A script's timers' ids are 7 to 14 (settimer); one no script has, for the ordinary timer.
    constexpr int16_t ScriptTimer = 14;
    constexpr int16_t OtherTimer = 99;
    constexpr int32_t OtherEvent = MCScriptTimerEvent + 1;
    constexpr uint32_t Lasts = 400;
    constexpr uint32_t Pause = 1000;
    constexpr uint32_t FrameLasts = 50;
    StartMissionOne(MCInterfaceStyle::Classic);
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29471", HostName, "COOPTIMERS", Places);
    REQUIRE(game != nullptr);
    MCGuiTimerManager& timers = *GuiSystem().TimerManager;
    const auto start = [&timers](int16_t id, int32_t event)
    { timers.AddTimer(GuiSystem().weak_from_this(), id, Lasts, event, 0, false); };
    const auto runs = [&timers](int16_t id) { return timers.GetTimer(GuiSystem(), id) != nullptr; };
    const auto left = [&timers](int16_t id)
    {
        const std::shared_ptr<MCGuiTimer> timer = timers.GetTimer(GuiSystem(), id);
        return timer != nullptr ? static_cast<int32_t>(timer->LastTime + timer->Interval - MCPort::Milliseconds()) : 0;
    };

    // The timers' frames for a while of the wall clock (no frame of the game runs with the session up).
    auto& clock = dynamic_cast<MCManualClock&>(MCGameContext::Current().Clock());
    const auto play = [&](uint32_t lasts)
    {
        for (uint32_t played = 0; played < lasts; played += FrameLasts)
        {
            clock.Advance(static_cast<uint64_t>(FrameLasts) * SDL_NS_PER_MS);
            timers.RunTimers();
        }
    };

    for (const uint32_t rules : {MCMatchFeature::Coop, uint32_t{0}})
    {
        MCTest::Scope scope(rules != 0 ? "co-op" : "single player");
        MCSetMatchFeaturesInForce(rules);
        start(ScriptTimer, MCScriptTimerEvent);
        start(OtherTimer, OtherEvent);
        timers.RunTimers();
        GamePaused = true;
        play(Pause);
        CHECK(runs(ScriptTimer));
        CHECK(!runs(OtherTimer));
        // What it had left as the pause came.
        CHECK_EQ(left(ScriptTimer), static_cast<int32_t>(Lasts));

        // Let go, it runs on, then out.
        GamePaused = false;
        play(Lasts - FrameLasts);
        CHECK(runs(ScriptTimer));
        play(2 * FrameLasts);
        CHECK(!runs(ScriptTimer));
    }
}

/// <summary>
/// Port-only (Redux HD; the scan's co-op 6): a co-op seat's results written leave a 'Mech the mission hands over as it
/// was, not the player's yet, so results gathered again (a save that failed, tried again) hand it over too. Red before:
/// the first writing made it the player's in the mission, and the second gathering found none.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op seat's results leave a handed-over 'Mech to be gathered again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartMissionOne(MCInterfaceStyle::Classic);
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(PlayerMechPart);
    REQUIRE(mover != nullptr);
    REQUIRE(mover->ObjectClass == MCObjectClass::BattleMech);
    const auto mech = std::static_pointer_cast<MCBattleMech>(mover);
    mech->NotMineYet = true;
    const std::string name = MCCoopTempName("coophanded");
    int32_t firstSpare = 0;
    REQUIRE_EQ(MCMissionLogisticsBridge::CoopSeatResultsWriter(name, {.Bay = {mech}}, firstSpare), 0);
    CHECK(mech->NotMineYet);
    MCFileSystem::RemoveFile(GamePath(SavePath, name, ".pkk"));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Salvage and shares"): a MechWarrior the mission hands over is
/// written into a co-op seat's results as a spare one, in no 'Mech. Red before: marked as assigned to one, it was left
/// out of the seat's next save, gone from the campaign (some fan missions hand one over; 1998's none).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op seat's results give a handed-over MechWarrior as a spare one, in no 'Mech")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartMissionOne(MCInterfaceStyle::Classic);
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(PlayerMechPart);
    REQUIRE(mover != nullptr);
    const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
    REQUIRE(pilot != nullptr);
    const std::string name = MCCoopTempName("coopspare");
    int32_t firstSpare = 0;
    REQUIRE_EQ(MCMissionLogisticsBridge::CoopSeatResultsWriter(name, {.Spares = {pilot}}, firstSpare), 0);
    MCPacketFile results;
    REQUIRE_EQ(results.Open(GamePath(SavePath, name, ".pkk")), NO_ERR);
    REQUIRE_EQ(results.SeekPacket(firstSpare), NO_ERR);
    {
        MCFitIniFile profile;
        REQUIRE_EQ(profile.Open(results, results.GetPacketSize()), NO_ERR);
        REQUIRE_EQ(profile.SeekBlock("General"), NO_ERR);
        CHECK(profile.Read<std::string>("Callsign") == pilot->Callsign);
        CHECK(profile.Read<bool>("Assigned") == false);
    }

    results.Close();
    MCFileSystem::RemoveFile(GamePath(SavePath, name, ".pkk"));
}

/// <summary>
/// Each player's mark shows on the minimap in their colour, a ring and a dot, in both styles, three players' at once
/// in three colours, until its few seconds end; outside a co-op mission X marks nothing.
/// </summary>
TEST_CASE_ISOLATED("game: each co-op player's mark shows on the minimap in their colour for a few seconds")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartMissionOne(MCInterfaceStyle::Modern);
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(PlayerMechPart);
    REQUIRE(mech != nullptr);
    std::set<uint8_t> colours;

    for (int32_t player = 0; player < MarkedPlayers; player++)
    {
        colours.insert(MCCoopMission::MarkColor(player));
    }

    CHECK_EQ(colours.size(), static_cast<size_t>(MarkedPlayers));
    MCBattleModel& battle = TacticalInterface()->Battle();

    for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
    {
        MCTest::Scope scope(style == MCInterfaceStyle::Modern ? "MODERN" : "CLASSIC");
        TacticalInterface()->SetStyle(style);
        Frames(SettleFrames);
        battle.ClearMarks();
        const std::array<size_t, MarkedPlayers> before = MarkPixels();
        const auto now = std::chrono::steady_clock::now();

        for (int32_t player = 0; player < MarkedPlayers; player++)
        {
            battle.AddMark({.X = mech->GetPosition().X + static_cast<float>(player - 1) * MarkSpacing,
                            .Y = mech->GetPosition().Y,
                            .PlayerNumber = player,
                            .Made = now});
        }

        const std::array<size_t, MarkedPlayers> marked = MarkPixels();

        for (size_t player = 0; player < before.size(); player++)
        {
            CHECK(marked[player] > before[player]);
        }

        // Their few seconds over: gone.
        for (int32_t player = 0; player < MarkedPlayers; player++)
        {
            battle.AddMark({.X = mech->GetPosition().X,
                            .Y = mech->GetPosition().Y,
                            .PlayerNumber = player,
                            .Made = now - MCBattleModel::MarkLife});
        }

        CHECK(MarkPixels() == before);
    }

    // Single player's: X marks nothing.
    MCScreenInput::RealKey(SDL_SCANCODE_X);
    Frames(1);
    CHECK(battle.MarksAt(std::chrono::steady_clock::now()).empty());
}
