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
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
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
#include "object/MCWeaponShotInfo.h"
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
        int WindowWidth = 0;
        int WindowHeight = 0;
        bool Sound = false;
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
                GuiSystem().AddTimer(GuiSystem().weak_from_this(), 7, 40000, MCScriptTimerEvent, 0, false);
                break;
            }
            case 10:
            {
                JumpAhead(PlayerPart, 250.0f, 250.0f);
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
            case 300:
                JumpAhead(SecondLancePart + 3, -250.0f, 250.0f);
                break;
            default:
                break;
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

        const MCVector3D looksAt = showing.Away ? MCVector3D(0.0f, 5000.0f, 0.0f) : MCVector3D(-2300.0f, -600.0f, 0.0f);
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
    constexpr MCTestGame::MCPartHashes RecordedBattle{0x7283fa7a, 0xad9a4144, 0x5d10d100, 0x97c61511, 0x14527cf2,
                                                      0xc479decb, 0x214ff110, 0x26fe0c1b, 0x3ed0725f, 0xbab60c67};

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

TEST_CASE_ISOLATED("battle apart: paused for a minute")
{
    BattleIsTheSame({.PauseAfter = 55});
}

TEST_CASE_ISOLATED("battle apart: paused for a minute, with sound")
{
    BattleIsTheSame({.Sound = true, .PauseAfter = 100});
}

TEST_CASE_ISOLATED("battle apart: a mission's things")
{
    const std::optional<std::string_view> asked = MCTest::Option("battle-probe");

    if (!asked.has_value() || !MCTestGame::Available())
    {
        return;
    }

    int32_t segment = 0;
    std::from_chars(asked->data(), asked->data() + asked->size(), segment);
    REQUIRE(MCTestGame::StartMission(segment));

    for (int32_t frame = 0; frame < 30; frame++)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    std::map<std::pair<int32_t, int32_t>, int32_t> things;

    for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
    {
        for (const std::shared_ptr<MCBaseObject> object : *list)
        {
            const int32_t type = object->GetObjectType() != nullptr ? object->GetObjectType()->ObjTypeNum : -1;
            things[{std::to_underlying(object->ObjectClass), type}]++;

            if (object->ObjectClass == MCObjectClass::TreeBuilding &&
                static_cast<MCGameObject&>(*object).GetObjectType() != nullptr)
            {
                const auto& kind = static_cast<const MCTreeBuildingType&>(*object->GetObjectType());

                if (kind.BlownEffectId != 0xffffffff)
                {
                    const MCVector3D at = static_cast<MCGameObject&>(*object).GetPosition();
                    std::cout << std::format("  burns: type {} part {} at {:.0f},{:.0f} level {} burn {} every {} "
                                             "blast {} radius {} effect {}\n",
                                             type, static_cast<int32_t>(object->PartId), at.X, at.Y, kind.DmgLevel,
                                             kind.BurnDamagePerTime, kind.TimeToBurnDamage, kind.ExplDmg, kind.ExplRad,
                                             kind.BlownEffectId);
                }
            }
        }
    }

    for (const auto& [kind, count] : things)
    {
        std::cout << std::format("  class {} type {}: {}\n", kind.first, kind.second, count);
    }

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
    {
        if (const std::shared_ptr<MCMover> unit = GetMoverFromPartId(partId); unit != nullptr)
        {
            const MCVector3D at = unit->GetPosition();
            std::cout << std::format("  unit {} class {} side {} at {:.0f},{:.0f} jumps {}\n", partId,
                                     std::to_underlying(unit->ObjectClass), unit->GetAlignment(), at.X, at.Y,
                                     unit->CanJump());
        }
    }
}
