#include "stdafx.h"
#include "BattleState.h"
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
    /// <summary>The mission the battle is staged in: it has burning tanks, jumping mechs, marines, walls and trees.</summary>
    constexpr int32_t StageSegment = 10;
    constexpr float TurnSeconds = 1.0f / 15.0f;
    constexpr int32_t StageTurns = 900;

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

    /// <summary>The explosive tanks of the map, one lit by the battle and one away from it.</summary>
    constexpr int32_t NearTankPart = 68736;
    constexpr int32_t FarTankPart = 51976;
    constexpr int32_t PlayerPart = 0x200;
    constexpr int32_t SecondLancePart = 524;
    constexpr int32_t LanceUnits = 4;
    constexpr int32_t EnemyPart = 944;
    constexpr int32_t FarEnemyPart = 983;
    /// <summary>An enemy gate and a pop-up turret, both away from where the camera looks.</summary>
    constexpr int32_t GatePart = 49808;
    constexpr int32_t TurretPart = 50112;
    /// <summary>A script's first timer (settimer).</summary>
    constexpr int16_t ScriptTimer = 7;

    template <typename T> std::shared_ptr<T> ObjectOf(int32_t partId)
    {
        std::shared_ptr<T> object = std::static_pointer_cast<T>(ObjectList()->FindObjectFromPart(partId));
        REQUIRE(object != nullptr);
        return object;
    }

    MCVector3D OnTheGround(float x, float y)
    {
        MCVector3D at(x, y, 0.0f);
        at.Z = MCTerrain::GetTerrainElevation(at);
        return at;
    }

    /// <summary>Puts a lance's units <paramref name="spacing"/> apart from (x, y).</summary>
    void PlaceLance(int32_t firstPart, float x, float y, float spacing)
    {
        for (int32_t unit = 0; unit < LanceUnits; unit++)
        {
            MCVector3D at = OnTheGround(x + static_cast<float>(unit) * spacing, y);
            GetMoverFromPartId(firstPart + unit)->SetPosition(at);
        }
    }

    void Attack(MCMover& unit, const std::shared_ptr<MCGameObject>& target)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
        order.Target = target;
        order.AttackParams.Type = 1;
        order.AttackParams.Method = 0;
        order.AttackParams.Range = -1;
        order.AttackParams.Pursue = -1;
        unit.HandleTacticalOrder(order, 1, 0);
    }

    void OrderTo(MCMover& unit, MCTacticalOrderCode code, MCVector3D to)
    {
        MCWayPathPoint point;
        point.Location = to;
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, code, 0);
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        unit.HandleTacticalOrder(order, 1, 0);
    }

    void JumpAhead(int32_t partId, float dx, float dy)
    {
        MCMover& unit = *GetMoverFromPartId(partId);
        REQUIRE(unit.CanJump() != 0);
        const MCVector3D from = unit.GetPosition();
        OrderTo(unit, MCTacticalOrderCode::JumpToPoint, OnTheGround(from.X + dx, from.Y + dy));
    }

    /// <summary>The object of <paramref name="match"/> nearest (x, y).</summary>
    std::shared_ptr<MCGameObject> Nearest(float x, float y, const std::function<bool(MCGameObject&)>& match)
    {
        std::shared_ptr<MCGameObject> nearest;
        float best = std::numeric_limits<float>::max();

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                const auto thing = std::static_pointer_cast<MCGameObject>(object);

                if (!match(*thing))
                {
                    continue;
                }

                const MCVector3D at = thing->GetPosition();
                const float distance = (at.X - x) * (at.X - x) + (at.Y - y) * (at.Y - y);

                if (distance < best)
                {
                    best = distance;
                    nearest = thing;
                }
            }
        }

        REQUIRE(nearest != nullptr);
        return nearest;
    }

    void Hit(MCGameObject& object, float damage)
    {
        MCWeaponShotInfo shot;
        shot.Init(nullptr, -1, damage, 0, 0.0f);
        object.HandleWeaponHit(shot, 0);
    }

    /// <summary>The battle's orders and hits, by turn, the same every time.</summary>
    void Stage(int32_t turn)
    {
        constexpr float LanceX = -2300.0f;
        constexpr float LanceY = -900.0f;
        constexpr float SecondX = -2100.0f;
        constexpr float SecondY = 400.0f;
        constexpr float Spacing = 80.0f;
        constexpr float Destroys = 200.0f;
        constexpr float BurnSeconds = 20.0f;

        switch (turn)
        {
            case 5:
            {
                PlaceLance(PlayerPart, LanceX, LanceY, Spacing);
                PlaceLance(SecondLancePart, SecondX, SecondY, Spacing);
                // The scripts' own countdown: their first timer, 40 seconds.
                GuiSystem().AddTimer(GuiSystem().weak_from_this(), ScriptTimer, 40000, MCScriptTimerEvent, 0, false);
                break;
            }
            case 10:
            {
                JumpAhead(PlayerPart, 300.0f, -200.0f);
                JumpAhead(SecondLancePart + 1, 300.0f, -200.0f);

                for (int32_t unit = 1; unit < LanceUnits; unit++)
                {
                    Attack(*GetMoverFromPartId(PlayerPart + unit), GetMoverFromPartId(EnemyPart));
                }

                break;
            }
            case 20:
                ObjectOf<MCTreeBuilding>(NearTankPart)->LightOnFire(BurnSeconds);
                break;
            case 30:
            {
                const std::shared_ptr<MCGameObject> tree =
                    Nearest(LanceX, LanceY, [](MCGameObject& object)
                            { return object.ObjectClass == MCObjectClass::Tree && object.CollisionsOn != 0; });
                tree->GetObjectType()->HandleCollision(*tree, *GetMoverFromPartId(PlayerPart + 1));
                break;
            }
            case 35:
            {
                for (const MCMiscTerrainKind kind : {MCMiscTerrainKind::Forest, MCMiscTerrainKind::Wall,
                                                     MCMiscTerrainKind::MediumWall, MCMiscTerrainKind::LightWall})
                {
                    const auto isKind = [kind](MCGameObject& object)
                    {
                        return object.ObjectClass == MCObjectClass::MiscTerrainObject &&
                               static_cast<MCMiscTerrainObject&>(object).Kind == kind;
                    };

                    if (ObjectList()->FindIf([&isKind](MCBaseObject& object)
                                             { return isKind(static_cast<MCGameObject&>(object)); }) != nullptr)
                    {
                        Hit(*Nearest(LanceX, LanceY, isKind), Destroys);
                    }
                }

                break;
            }
            case 40:
                ObjectOf<MCTreeBuilding>(FarTankPart)->LightOnFire(BurnSeconds);
                break;
            case 50:
            {
                // The large strike, and a sensor probe far off.
                CallArtillery(0, 0, GetMoverFromPartId(EnemyPart)->GetPosition(), 3, 0);
                CallArtillery(0, 2, GetMoverFromPartId(FarEnemyPart)->GetPosition(), 3, 0);
                break;
            }
            case 60:
            {
                OrderTo(*GetMoverFromPartId(SecondLancePart), MCTacticalOrderCode::MoveToPoint,
                        OnTheGround(SecondX + 900.0f, SecondY - 300.0f));
                Attack(*GetMoverFromPartId(SecondLancePart + 2), GetMoverFromPartId(EnemyPart + 1));
                Attack(*GetMoverFromPartId(SecondLancePart + 3), GetMoverFromPartId(EnemyPart + 1));
                break;
            }
            case 70:
            {
                // The original's camera decided when a withdrawing unit left.
                GetMoverFromPartId(EnemyPart + 2)
                    ->GetPilot()
                    ->OrderWithdraw(0, MCOrderOrigin::Commander, MCVector3D(0.0f, 0.0f, 0.0f));
                break;
            }
            case 200:
            {
                // The gate is blown open, and a mech comes up to the turret, which rises to fire at it.
                ObjectOf<MCGate>(GatePart)->BlownOpen = true;
                const MCVector3D turret = ObjectOf<MCTurret>(TurretPart)->GetPosition();
                MCVector3D beside = OnTheGround(turret.X - 250.0f, turret.Y - 250.0f);
                GetMoverFromPartId(SecondLancePart + 1)->SetPosition(beside);
                break;
            }
            case 300:
            {
                CHECK(ObjectOf<MCGate>(GatePart)->IsOpen);
                CHECK(ObjectOf<MCTurret>(TurretPart)->WeaponDeployed != 0);
                JumpAhead(SecondLancePart + 3, -250.0f, 250.0f);
                break;
            }
            case 400:
                GetMoverFromPartId(PlayerPart)
                    ->GetPilot()
                    ->OrderWithdraw(0, MCOrderOrigin::Player, MCVector3D(0.0f, 0.0f, 0.0f));
                break;
            case 450:
            {
                // And when a vehicle's crew, bailed out, was gone: one beside the lance, one out of its sight.
                for (const MCVector3D at : {MCVector3D(-1345.0f, -332.0f, 0.0f), MCVector3D(-790.0f, 3126.0f, 0.0f)})
                {
                    const std::shared_ptr<MCGameObject> vehicle =
                        Nearest(at.X, at.Y,
                                [](MCGameObject& object)
                                {
                                    return object.ObjectClass == MCObjectClass::GroundVehicle &&
                                           object.GetAlignment() == -1 && object.IsDisabled() == 0 &&
                                           object.IsDestroyed() == 0;
                                });
                    static_cast<MCMover&>(*vehicle).SetAwake(1);
                    vehicle->GetObjectType()->HandleDestruction(*vehicle, 0);
                }

                break;
            }
            default:
                break;
        }
    }

    /// <summary>
    /// Where the camera looks at the battle: on the tank and the tree as they burn and fall, then on a jump, a mech's walk
    /// and one that paces.
    /// </summary>
    MCVector3D InView(int32_t turn)
    {
        constexpr int32_t TankTurns = 45;
        constexpr int32_t JumpTurns = 150;
        constexpr int32_t WalkTurns = 420;

        if (turn < TankTurns)
        {
            return MCVector3D(-2300.0f, -600.0f, 0.0f);
        }

        const int32_t followed = turn < JumpTurns   ? SecondLancePart + 1
                                 : turn < WalkTurns ? PlayerPart + 1
                                                    : SecondLancePart + 2;
        return GetMoverFromPartId(followed)->GetPosition();
    }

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
    constexpr MCTestGame::MCPartHashes RecordedBattle{0x18e5519e, 0x5c5d7121, 0xecdb6994, 0x3bcae056, 0xa2683975,
                                                      0x6d5ec138, 0x214ff110, 0x8b480ea8, 0xc6c4fc52, 0x13e8cfcf};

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
