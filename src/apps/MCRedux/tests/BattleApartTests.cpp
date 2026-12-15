#include "stdafx.h"
#include "BattleState.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "TestGame.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "camera/MCViewWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "platform/MCUtf8Path.h"
#include "main/MCHdSettings.h"
#include "main/MCMissionGlobals.h"
#include "iface/MCTacticalInterface.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
#include "object/MCGate.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTreeBuildingType.h"
#include "object/MCTurret.h"
#include "object/MCWeaponShotInfo.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTerrain.h"

// Port-only: drawing never changes the battle. One busy battle, the same orders and hits each time, ends every turn in
// the same state however it's drawn.

namespace
{
    using namespace MCBusyBattle;

    /// <summary>How a run of the battle is shown.</summary>
    struct MCShowing
    {
        /// <summary>The times a frame draws the battle.</summary>
        int32_t Draws = 1;
        /// <summary>Whether the camera looks at the map's far corner, not at the battle.</summary>
        bool Away = false;
        /// <summary>Whether the HUD shows the tactical map, not the mission's objectives.</summary>
        bool Map = true;
        int WindowWidth = 0;
        int WindowHeight = 0;
        bool Sound = false;
        /// <summary>Whether every HD look is on, as Redux HD starts.</summary>
        bool Hd = false;
        /// <summary>The turn a minute's pause comes after; none by default.</summary>
        int32_t PauseAfter = -1;
    };

    /// <summary>A child of the battle's view that draws the battle again once the view has.</summary>
    class MCSecondDraw : public MCGuiObject
    {
    public:
        void Display() override { MCScenario::Render(*MCMainView()); }
    };

    /// <summary>That a pause comes with everything under way that drawing or the clock could move.</summary>
    void CheckUnderWay()
    {
        CHECK(GetMoverFromPartId(PlayerPart)->IsJumping() != 0);
        CHECK(ObjectOf<MCTreeBuilding>(FarTankPart)->Burning);
        CHECK(ObjectList()->FindIf(
                  [](MCBaseObject& object)
                  { return object.ObjectClass == MCObjectClass::Tree && static_cast<MCTree&>(object).Falling; }) !=
              nullptr);
        CHECK(ObjectList()->FindIf(
                  [](MCBaseObject& object)
                  {
                      return object.ObjectClass == MCObjectClass::Artillery &&
                             !static_cast<MCArtillery&>(object).HasImpacted;
                  }) != nullptr);
        CHECK(GuiSystem().TimerManager->GetTimer(GuiSystem(), ScriptTimer) != nullptr);
    }

    /// <summary>Turns every HD look on (not what changes play, nor the interface).</summary>
    void UseHdLooks()
    {
        for (const MCHdSettings::MCSetting& setting : MCHdSettings::All())
        {
            if (!setting.Gameplay && !setting.Player)
            {
                setting.Value.get() = setting.Personal;
            }
        }
    }

    std::ofstream LogOf(std::string_view option)
    {
        const std::optional<std::string_view> name = MCTest::Option(option);
        return name.has_value() ? std::ofstream(MCFileSystem::FromUtf8(*name)) : std::ofstream();
    }

    /// <summary>
    /// Plays the battle, shown as <paramref name="showing"/> says: each part's state folded over every turn.
    /// --battle-log <file> lists each turn's hashes, and --battle-listing <file> with --battle-turn <turn> that turn's
    /// fields, to find the first value two runs part on.
    /// </summary>
    MCTestGame::MCPartHashes PlayBattle(const MCShowing& showing)
    {
        MCTestGame::BootOptions.WindowWidth = showing.WindowWidth;
        MCTestGame::BootOptions.WindowHeight = showing.WindowHeight;
        MCTestGame::BootOptions.Sound = showing.Sound;

        if (showing.Hd)
        {
            MCTestGame::BootOptions.Started = UseHdLooks;
        }

        REQUIRE(MCTestGame::StartMission(StageSegment));
        const std::shared_ptr<MCViewWindow> view = MCMainView();
        REQUIRE(view != nullptr);

        if (showing.Draws == 0)
        {
            view->ShowGuiWindow(false);
        }

        if (showing.Draws == 2)
        {
            view->CreateChild<MCSecondDraw>([](MCSecondDraw& made) { made.Init(0, 0, 0, 0, {}); });
        }

        if (!showing.Map)
        {
            TacticalInterface()->ShowPage(MCTacmapPage::Mission);
        }

        std::ofstream log = LogOf("battle-log");
        std::ofstream listing = LogOf("battle-listing");
        int32_t listedTurn = -1;

        if (const std::optional<std::string_view> turn = MCTest::Option("battle-turn"); turn.has_value())
        {
            std::from_chars(turn->data(), turn->data() + turn->size(), listedTurn);
        }

        MCTestGame::MCPartHashes folded{};

        for (int32_t turn = 0; turn < StageTurns; turn++)
        {
            Stage(turn);
            MCVector3D looksAt = showing.Away ? MCVector3D(0.0f, 5000.0f, 0.0f) : InView(turn);
            ActiveMainCamera()->SetPosition(looksAt);
            MCTestGame::RunFrame(TurnSeconds);
            const MCTestGame::MCPartHashes parts = MCTestGame::PartHashes();

            for (size_t part = 0; part < folded.size(); part++)
            {
                folded[part] = MCTestGame::WholeHash({folded[part], parts[part]});
            }

            if (log.is_open())
            {
                log << turn;

                for (const uint32_t part : parts)
                {
                    log << std::format(" {:08x}", part);
                }

                log << "\n";
            }

            if (listing.is_open() && turn == listedTurn)
            {
                for (size_t part = 0; part < MCTestGame::StatePartCount; part++)
                {
                    listing << std::format("== {}\n{}", MCTestGame::StatePartNames[part],
                                           MCTestGame::PartListing(static_cast<MCTestGame::MCStatePart>(part)));
                }
            }

            if (turn == showing.PauseAfter)
            {
                constexpr float PausedFrame = 0.25f;
                constexpr int32_t PausedFrames = 240;
                CheckUnderWay();
                GamePaused = true;

                for (int32_t frame = 0; frame < PausedFrames; frame++)
                {
                    MCTestGame::RunFrame(PausedFrame);
                }

                GamePaused = false;
                CHECK(parts == MCTestGame::PartHashes());
            }
        }

        return folded;
    }

    /// <summary>The battle's recorded run, part by part.</summary>
    constexpr MCTestGame::MCPartHashes RecordedBattle{0x18e5519e, 0x5c5d7121, 0xecdb6994, 0x3bcae056, 0xddb83c5f,
                                                      0xf4788038, 0x2a103630, 0x8b480ea8, 0xc6c4fc52, 0x13e8cfcf};

    /// <summary>The battle shown as <paramref name="showing"/> says is the recorded one, turn by turn.</summary>
    void BattleIsTheSame(const MCShowing& showing)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::MCPartHashes played = PlayBattle(showing);

        for (size_t part = 0; part < played.size(); part++)
        {
            std::cout << std::format("  {}: 0x{:08x}\n", MCTestGame::StatePartNames[part], played[part]);
            CHECK_EQ(played[part], RecordedBattle[part]);
        }
    }
}

TEST_CASE_ISOLATED("battle apart: drawn once a frame")
{
    BattleIsTheSame({});
}

TEST_CASE_ISOLATED("battle apart: never drawn")
{
    BattleIsTheSame({.Draws = 0});
}

TEST_CASE_ISOLATED("battle apart: drawn twice a frame")
{
    BattleIsTheSame({.Draws = 2});
}

TEST_CASE_ISOLATED("battle apart: the camera looks elsewhere")
{
    BattleIsTheSame({.Away = true});
}

/// <summary>With another page of the HUD up, the tactical map isn't drawn, nor the sensors' rings on it.</summary>
TEST_CASE_ISOLATED("battle apart: the tactical map put away")
{
    BattleIsTheSame({.Map = false});
}

TEST_CASE_ISOLATED("battle apart: in a large window")
{
    BattleIsTheSame({.WindowWidth = MCTestGame::LargeWindowWidth, .WindowHeight = MCTestGame::LargeWindowHeight});
}

TEST_CASE_ISOLATED("battle apart: in a large window, the camera elsewhere, drawn twice")
{
    BattleIsTheSame({.Draws = 2,
                     .Away = true,
                     .WindowWidth = MCTestGame::LargeWindowWidth,
                     .WindowHeight = MCTestGame::LargeWindowHeight});
}

TEST_CASE_ISOLATED("battle apart: with sound")
{
    BattleIsTheSame({.Sound = true});
}

TEST_CASE_ISOLATED("battle apart: with every HD look on")
{
    BattleIsTheSame({.Hd = true});
}

TEST_CASE_ISOLATED("battle apart: with every HD look on, the camera elsewhere, drawn twice")
{
    BattleIsTheSame({.Draws = 2, .Away = true, .Hd = true});
}

TEST_CASE_ISOLATED("battle apart: paused for a minute")
{
    BattleIsTheSame({.PauseAfter = 55});
}

TEST_CASE_ISOLATED("battle apart: paused for a minute, with sound")
{
    BattleIsTheSame({.Sound = true, .PauseAfter = 55});
}

/// <summary>
/// The music's check of who is fighting, made with each frame's sound and paused too, changes nothing: a pilot whose
/// target has just died keeps it, and its order, for its own brain to give up. Red before: the check gave both up.
/// </summary>
TEST_CASE_ISOLATED("battle apart: the music's check of who is fighting only looks")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(StageSegment));
    constexpr int32_t SettleTurns = 20;

    for (int32_t turn = 0; turn < SettleTurns; turn++)
    {
        MCTestGame::RunFrame(TurnSeconds);
    }

    const std::shared_ptr<MCMover> enemy = GetMoverFromPartId(EnemyPart);
    const std::shared_ptr<MCMechWarrior> pilot = GetMoverFromPartId(PlayerPart)->GetPilot();
    Attack(*GetMoverFromPartId(PlayerPart), enemy);
    pilot->SetLastTarget(enemy, 0, 0);
    Scenario()->CheckAnyoneInCombat();
    CHECK(InCombat != 0);
    enemy->GetObjectType()->HandleDestruction(*enemy, 0);
    const MCTestGame::MCPartHashes before = MCTestGame::PartHashes();
    Scenario()->CheckAnyoneInCombat();
    CHECK(InCombat == 0);
    CHECK(before == MCTestGame::PartHashes());
}
