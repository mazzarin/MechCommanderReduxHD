#include "stdafx.h"
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "camera/MCMainWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiPort.h"
#include "gui/MCUpdateDisplay.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCoopBanner.h"
#include "iface/MCInterfaceTypes.h"
#include "iface/MCKeyBindings.h"
#include "iface/MCTacticalInterface.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCPauseScreen.h"
#include "logistics/MCQuestionWindow.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopMission.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMultiPlayer.h"
#include "object/MCArtillery.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "platform/MCInput.h"
#include "terrain/MCMinimap.h"
#include "vfx/MCVfx.h"

// Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission" and "Pause, ending early and marks"): a co-op
// mission's own controls on one game: the host's pause and early end, a guest's banner while its host has paused, the
// players' marks on the minimap, and the strikes' callers in the chat. Two and three games playing them together are
// CoopTests.cpp's.

namespace
{
    /// <summary>A frame of the game's pace.</summary>
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>Frames for the menus' layers to settle (a screen shown, laid out, drawn).</summary>
    constexpr int32_t SettleFrames = 3;
    /// <summary>Frames a paused mission is watched for (two seconds of the game's).</summary>
    constexpr int32_t WatchFrames = 30;
    /// <summary>The most frames the battle's start-up takes.</summary>
    constexpr int32_t MostStartFrames = 200;

    /// <summary>The players' names, and the host's seat's key.</summary>
    constexpr std::string_view HostName = "BOB";
    constexpr std::string_view HostKey = "bob-seat-key";
    /// <summary>The session's places: a three-player co-op room's.</summary>
    constexpr int32_t Places = 3;

    /// <summary>The shots' window: the user's 1920x1080 (--shots).</summary>
    constexpr int ShotWidth = 1920;
    constexpr int ShotHeight = 1080;

    /// <summary>CheckMouse's event for the mouse moving (SendMouse).</summary>
    constexpr int32_t MouseMove = 7;

    /// <summary>The player's first 'Mech in mission 1 (part 0x200).</summary>
    constexpr int32_t PlayerMechPart = 0x200;

    /// <summary>The early end's question for the campaign's first mission, and its act.</summary>
    constexpr std::string_view FirstMissionQuestion = "Abort Operation 1, Mission 1 for everyone?";
    constexpr std::string_view AbortAct = "Abort";

    /// <summary>Runs <paramref name="frames"/> frames of the game's pace.</summary>
    void Frames(int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>The interface style's name in a shot's name.</summary>
    std::string_view StyleName(MCInterfaceStyle style)
    {
        return style == MCInterfaceStyle::Modern ? "modern" : "classic";
    }

    /// <summary>
    /// Mission 1 booted at the shots' window in <paramref name="style"/>, then made a co-op mission hosted here at
    /// <paramref name="port"/> by BOB, seated in its campaign (at Operation 1, Mission 1), the mission started on every
    /// game (<paramref name="started"/>: its start sent; not yet, the host waiting on a game's load), its start-up over;
    /// a co-op mission's banner read as its load reads it. The game.
    /// </summary>
    std::shared_ptr<MCMultiPlayer> HostCoopMission(std::string_view port, MCInterfaceStyle style, bool started = true)
    {
        MCTestGame::BootOptions.WindowWidth = ShotWidth;
        MCTestGame::BootOptions.WindowHeight = ShotHeight;
        MCTestGame::BootOptions.Started = [style] { GInterfaceStyle = std::to_underlying(style); };
        REQUIRE(MCTestGame::StartMission(1));
        MCTestGame::ParkCursor();
        const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch(port, HostName, "COOPMISSION", Places);
        REQUIRE(game != nullptr);
        MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
        game->InMission = started;
        game->CoopSession = std::make_shared<MCCoopSession>();
        REQUIRE(game->CoopSession->Campaign.Seat(HostKey, HostName, game->SessionManager->MyPlayer()->Id).has_value());
        MCCoopBanner::ReadAhead();

        for (int32_t frame = 0; frame < MostStartFrames && (Scenario()->StartingUp || Turn <= Scenario()->StartUpTurns);
             frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(!Scenario()->StartingUp);
        REQUIRE(Turn > Scenario()->StartUpTurns);
        return game;
    }

    /// <summary>The pause over the mission, if it shows.</summary>
    std::shared_ptr<MCPauseScreen> ShownPause()
    {
        return MCPauseScreen::Shows() ? MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission) : nullptr;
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

    /// <summary>How many of <paramref name="canvas"/>'s pixels are <paramref name="color"/>.</summary>
    size_t Colored(const MCWindow& canvas, uint8_t color)
    {
        return static_cast<size_t>(std::ranges::count(canvas.Bytes(), color));
    }
}

/// <summary>
/// The chat's line for a strike from the players' pool names its caller and the strike, each of CallArtillery's types
/// (a match's 4-7 the same kinds); none for another type.
/// </summary>
TEST_CASE("co-op: a strike's chat line names its caller and the strike")
{
    CHECK_EQ(MCCoopMission::StrikeLine("TALON", 0), "TALON called a small artillery strike.");
    CHECK_EQ(MCCoopMission::StrikeLine("TALON", 1), "TALON called a large artillery strike.");
    CHECK_EQ(MCCoopMission::StrikeLine("TALON", 2), "TALON called a sensor probe.");
    CHECK_EQ(MCCoopMission::StrikeLine("TALON", 3), "TALON called a camera drone.");
    CHECK_EQ(MCCoopMission::StrikeLine("ACE%%", 6), "ACE%% called a sensor probe.");
    CHECK_EQ(MCCoopMission::StrikeLine("TALON", 8), "");
    CHECK_EQ(MCCoopMission::StrikeLine("TALON", -1), "");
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
/// A co-op mission's host pauses it for everyone from the pause (Escape), once every game has loaded it: before its start
/// went to every game, Escape opens MENU, the battle playing on; after, PAUSED, the battle stopped (its time held) and
/// ABORT MISSION its way out. Resume lets it go.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's pause stops the mission, refused until every game has loaded it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMultiPlayer> game = HostCoopMission("29171", MCInterfaceStyle::Modern, false);

    // Not every game has loaded it: MENU, as a match's, the mission going on.
    CHECK(!MCCoopMission::CanPause());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Frames(SettleFrames);
    std::shared_ptr<MCPauseScreen> pause = ShownPause();
    REQUIRE(pause != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*pause, "name"), "Menu");
    CHECK(!GamePaused);
    pause->Resume();
    Frames(SettleFrames);

    // Every game has: PAUSED, the battle held still.
    game->InMission = true;
    REQUIRE(MCCoopMission::CanPause());
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Frames(SettleFrames);
    pause = ShownPause();
    REQUIRE(pause != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*pause, "name"), "Paused");
    CHECK_EQ(MCRemadeTest::Words(*pause, "leave"), "Abort mission");
    CHECK(GamePaused);
    const float held = ScenarioTime;
    const float clock = ActualTime;
    Frames(WatchFrames);
    CHECK_EQ(ScenarioTime, held);
    CHECK_EQ(ActualTime, clock);

    // RESUME: the battle again.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Frames(WatchFrames);
    CHECK(!MCPauseScreen::Shows());
    CHECK(!GamePaused);
    CHECK(ScenarioTime > held);
}

/// <summary>
/// The co-op host's ABORT MISSION asks whether to end the mission, named, for everyone; CANCEL keeps the pause, ABORT
/// ends it on every game as single player's loss (3), the pause let go, the host still in the session for the results.
/// With --shots, the question over each style's battlefield at 1920x1080.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's ABORT MISSION asks first, then ends the mission for everyone as a loss")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    HostCoopMission("29172", MCInterfaceStyle::Modern);

    for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
    {
        TacticalInterface()->SetStyle(style);
        Frames(SettleFrames);
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Frames(SettleFrames);
        const std::shared_ptr<MCPauseScreen> pause = ShownPause();
        REQUIRE(pause != nullptr);
        REQUIRE(MCRemadeTest::Press(*pause, "leave"));
        Frames(SettleFrames);
        const std::shared_ptr<MCQuestionWindow> question =
            MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(question != nullptr);
        CHECK_EQ(MCRemadeTest::Words(*question, "heading"), std::string(FirstMissionQuestion));
        CHECK_EQ(MCRemadeTest::Words(*question, "yes"), std::string(AbortAct));
        MCScreenInput::SaveWindowShot(std::format("coop_end_early_{}", StyleName(style)));

        // CANCEL (Escape): the pause again, the mission still paused.
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        Frames(SettleFrames);
        CHECK(MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission) == pause);
        CHECK(GamePaused);
        CHECK_EQ(ScenarioResult, 0u);
        pause->Resume();
        Frames(SettleFrames);
    }

    // ABORT: the mission over for everyone, a loss; nobody leaves the session.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    Frames(SettleFrames);
    const std::shared_ptr<MCPauseScreen> pause = ShownPause();
    REQUIRE(pause != nullptr);
    REQUIRE(MCRemadeTest::Press(*pause, "leave"));
    Frames(SettleFrames);
    const std::shared_ptr<MCQuestionWindow> question =
        MCRemadeTest::OnTop<MCQuestionWindow>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(question != nullptr);
    REQUIRE(MCRemadeTest::Press(*question, "yes"));
    CHECK_EQ(ScenarioResult, MCCoopMission::EarlyEndResult);
    CHECK_EQ(Mission()->EndScenarioRequested, 0);
    CHECK(!GamePaused);
    Frames(SettleFrames);
    CHECK(Mission()->ResultsUp());
    CHECK(MultiPlayer() != nullptr);
    CHECK(MultiPlayer()->SessionManager != nullptr);
}

/// <summary>
/// A co-op guest's game paused by its host: the battle held still, a banner at the top of the battlefield naming the
/// host, in both styles, 1998's PAUSED shape not drawn and Enter (1998's way out of its pause) aborting nothing; the
/// pause's end lets the battle go and takes the banner away, as the mission's end does. With --shots, the banner over
/// each style's battlefield at 1920x1080.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's game paused by its host holds still under a banner naming the host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMultiPlayer> game = HostCoopMission("29173", MCInterfaceStyle::Modern);
    const uint32_t hostId = game->SessionManager->MyPlayer()->Id;
    const std::shared_ptr<MCCoopBanner> banner = MCCoopBanner::Made();
    REQUIRE(banner != nullptr);
    CHECK(!banner->PlateShown());

    for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
    {
        TacticalInterface()->SetStyle(style);
        Frames(SettleFrames);
        MCCoopMission::TakePause(hostId, true);
        Frames(SettleFrames);
        CHECK(GamePaused);
        CHECK(MCCoopMission::PausedByHost());
        REQUIRE(TacticalInterface()->Battle().PausedBy.has_value());
        CHECK_EQ(TacticalInterface()->Battle().PausedBy->Name, std::string(HostName));
        CHECK(banner->PlateShown());
        CHECK(banner->Words().contains(std::string(HostName)));
        CHECK(banner->Words().contains("paused the mission."));
        MCScreenInput::SaveWindowShot(std::format("coop_pause_banner_{}", StyleName(style)));

        const float held = ScenarioTime;
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        Frames(WatchFrames);
        CHECK_EQ(ScenarioTime, held);
        CHECK_EQ(Mission()->EndScenarioRequested, 0);

        MCCoopMission::TakePause(hostId, false);
        Frames(WatchFrames);
        CHECK(!GamePaused);
        CHECK(!banner->PlateShown());
        CHECK(ScenarioTime > held);
    }

    // The mission's end takes a pause still held (its host's game gone) and the banner with it.
    MCCoopMission::TakePause(hostId, true);
    MCCoopMission::MissionEnding();
    CHECK(!GamePaused);
    CHECK(!TacticalInterface()->Battle().PausedBy.has_value());
    CHECK(MCCoopBanner::Made() == nullptr);
}

/// <summary>
/// A seated player's mark: X marks the spot under the mouse on the battlefield (or the minimap), on the minimap in the
/// player's colour, a ring and a dot, until its few seconds end; a player with no seat marks nothing, and outside a
/// co-op mission X marks nothing. With --shots, the mark on each style's minimap at 1920x1080.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op player's mark shows on the minimap in their colour for a few seconds")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    HostCoopMission("29174", MCInterfaceStyle::Modern);
    MCBattleModel& battle = TacticalInterface()->Battle();
    const uint8_t hostColor = MCCoopMission::MarkColor(0);
    CHECK(hostColor != MCCoopMission::MarkColor(1));
    CHECK(hostColor != MCCoopMission::MarkColor(2));

    for (const MCInterfaceStyle style : {MCInterfaceStyle::Modern, MCInterfaceStyle::Classic})
    {
        TacticalInterface()->SetStyle(style);
        Frames(SettleFrames);
        battle.ClearMarks();
        const size_t before = Colored(*DrawnMinimap(), hostColor);

        // X over the battlefield's middle: a mark there, the host's.
        const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
        REQUIRE(pane != nullptr);
        MCScreenInput::SendMouse(MouseMove, pane->GlobalX() + pane->Width() / 2, pane->GlobalY() + pane->Height() / 2,
                                 false);
        Frames(1);
        const std::optional<MCVector3D> spot = TacticalInterface()->SpotUnder(MouseScreenX, MouseScreenY);
        REQUIRE(spot.has_value());
        MCScreenInput::RealKey(SDL_SCANCODE_X);
        Frames(1);
        const std::vector<MCMapMark>& marks = battle.MarksAt(std::chrono::steady_clock::now());
        REQUIRE_EQ(marks.size(), size_t{1});
        CHECK_EQ(marks[0].PlayerNumber, 0);
        CHECK(std::fabs(marks[0].X - spot->X) < 1.0f);
        CHECK(std::fabs(marks[0].Y - spot->Y) < 1.0f);
        CHECK(Colored(*DrawnMinimap(), hostColor) > before);
        Frames(SettleFrames);
        MCScreenInput::SaveWindowShot(std::format("coop_mark_{}", StyleName(style)));

        // Its few seconds over: gone.
        battle.AddMark({.X = spot->X,
                        .Y = spot->Y,
                        .PlayerNumber = 0,
                        .Made = std::chrono::steady_clock::now() - MCBattleModel::MarkLife});
        CHECK(Colored(*DrawnMinimap(), hostColor) == before);
    }

    // A player with no seat marks nothing.
    const MCVector3D unitSpot = GetMoverFromPartId(PlayerMechPart)->GetPosition();
    constexpr uint32_t Unseated = 0x7fff;
    CHECK(!MCCoopMission::TakeMark(Unseated, unitSpot));
    CHECK(battle.MarksAt(std::chrono::steady_clock::now()).empty());

    // Outside co-op, X marks nothing.
    MCSetMatchFeaturesInForce(0);
    MCScreenInput::RealKey(SDL_SCANCODE_X);
    Frames(1);
    CHECK(battle.MarksAt(std::chrono::steady_clock::now()).empty());
}

/// <summary>
/// A strike from the co-op players' pool is named in the chat with its caller and the strike, in both styles' chat
/// (the battle model's); one outside co-op, a commander's own, names nobody.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op strike from the players' pool is named in the chat with its caller")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t SmallStrike = 0;
    constexpr int32_t SensorProbe = 2;
    constexpr int32_t NominalTime = -1;
    constexpr int32_t Pool = 2;
    HostCoopMission("29175", MCInterfaceStyle::Classic);
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(PlayerMechPart);
    REQUIRE(mech != nullptr);
    const std::shared_ptr<MCCommander> host = CommanderById(0);
    REQUIRE(host != nullptr);
    host->SetNumSmallStrikes(Pool);
    host->SetNumSensorStrikes(Pool);
    const std::vector<std::string>& chat = TacticalInterface()->Battle().Chat;

    CallArtillery(host->GetId(), SmallStrike, mech->GetPosition(), NominalTime, 0);
    REQUIRE(!chat.empty());
    CHECK(chat.back().contains("BOB called a small artillery strike."));
    TacticalInterface()->SetStyle(MCInterfaceStyle::Modern);
    Frames(SettleFrames);
    CallArtillery(host->GetId(), SensorProbe, mech->GetPosition(), NominalTime, 0);
    CHECK(chat.back().contains("BOB called a sensor probe."));
    CHECK_EQ(host->NumSmallStrikes, Pool - 1);
    CHECK_EQ(host->NumSensorStrikes, Pool - 1);

    // A commander's own strike outside co-op: no line.
    MCSetMatchFeaturesInForce(0);
    const size_t lines = chat.size();
    CallArtillery(host->GetId(), SmallStrike, mech->GetPosition(), NominalTime, 0);
    CHECK_EQ(chat.size(), lines);
}
