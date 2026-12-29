#include "stdafx.h"
#include "BusyBattle.h"
#include "main/MCHdSettings.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
#include "object/MCForces.h"
#include "object/MCGate.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCObjectType.h"
#include "object/MCTeam.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTreeBuildingType.h"
#include "object/MCTurret.h"
#include "object/MCWeaponShotInfo.h"
#include "terrain/MCTerrain.h"

namespace
{
    using namespace MCBusyBattle;

    MCVector3D OnTheGround(float x, float y)
    {
        MCVector3D at(x, y, 0.0f);
        at.Z = MCTerrain::GetTerrainElevation(at);
        return at;
    }

    /// <summary>Whether a unit can fight and stands on the map (a mission keeps some off its edge until it sends them).</summary>
    bool InPlay(const std::shared_ptr<MCMover>& mover)
    {
        return mover != nullptr && mover->IsDisabled() == 0 && mover->GetObjPosition() != nullptr;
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
}

auto MCBusyBattle::SetHd(MCHdKind kind, bool on) -> void
{
    for (const MCHdSettings::MCSetting& setting : MCHdSettings::All())
    {
        if (!setting.Player && setting.Gameplay == (kind == MCHdKind::Play))
        {
            setting.Value.get() = on ? setting.Personal : setting.Original;
        }
    }
}

auto MCBusyBattle::Attack(MCMover& unit, const std::shared_ptr<MCGameObject>& target) -> void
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

auto MCBusyBattle::EnemyTeam() -> std::shared_ptr<MCTeam>
{
    return HomeTeam() == InnerSphereTeam() ? ClanTeam() : InnerSphereTeam();
}

auto MCBusyBattle::AttackNearest(bool jumps, bool falls) -> MCJumps
{
    constexpr float JumpShare = 0.5f;
    const std::shared_ptr<MCTeam> home = HomeTeam();
    const std::shared_ptr<MCTeam> enemy = EnemyTeam();
    MCJumps counted;

    if (home == nullptr || enemy == nullptr)
    {
        return counted;
    }

    std::vector<std::shared_ptr<MCMover>> targets;

    for (const std::shared_ptr<MCMover>& mover : enemy->GetRoster())
    {
        if (InPlay(mover))
        {
            targets.push_back(mover);
        }
    }

    for (const std::shared_ptr<MCMover>& mover : home->GetRoster())
    {
        if (!InPlay(mover) || targets.empty())
        {
            continue;
        }

        const MCVector3D from = mover->GetPosition();
        const auto distance = [&from](const std::shared_ptr<MCMover>& target)
        {
            const MCVector3D at = target->GetPosition();
            return (at.X - from.X) * (at.X - from.X) + (at.Y - from.Y) * (at.Y - from.Y);
        };

        const std::shared_ptr<MCMover>& nearest = *std::ranges::min_element(targets, {}, distance);
        counted.Can += mover->CanJump() != 0 ? 1 : 0;

        if (jumps && mover->CanJump() != 0)
        {
            const MCVector3D at = nearest->GetPosition();
            const float away = std::sqrt(distance(nearest));
            // GetJumpRange is world units already (its reach in metres is that times MetersPerWorldUnit): over it
            // again, the jump went 3 to 5 times its reach, which OB-307 now refuses.
            const float reach = std::min(mover->GetJumpRange(), away) * JumpShare;

            if (away > 0.0f && reach > 0.0f)
            {
                if (falls && mover->GetPilot() != nullptr)
                {
                    mover->GetPilot()->Skills[SkillJumping] = 0;
                }

                OrderTo(*mover, MCTacticalOrderCode::JumpToPoint,
                        MCVector3D(from.X + (at.X - from.X) / away * reach, from.Y + (at.Y - from.Y) / away * reach,
                                   from.Z));
                ++counted.Ordered;
                continue;
            }
        }

        Attack(*mover, nearest);
    }

    return counted;
}

auto MCBusyBattle::SendInto(int32_t turn) -> void
{
    constexpr int32_t TurnsBetween = 75;
    constexpr int32_t LargeStrike = 0;
    constexpr int32_t SensorStrike = 2;
    constexpr float StepsAside = 250.0f;

    if (turn % TurnsBetween != 0)
    {
        return;
    }

    const std::shared_ptr<MCTeam> home = HomeTeam();
    const std::shared_ptr<MCTeam> enemy = EnemyTeam();

    if (home == nullptr || enemy == nullptr)
    {
        return;
    }

    const auto firstInPlay = [](MCTeam& team) -> std::shared_ptr<MCMover>
    {
        for (const std::shared_ptr<MCMover>& mover : team.GetRoster())
        {
            if (InPlay(mover))
            {
                return mover;
            }
        }

        return nullptr;
    };

    const std::shared_ptr<MCMover> target = firstInPlay(*enemy);
    const std::shared_ptr<MCMover> unit = firstInPlay(*home);
    const int32_t round = turn / TurnsBetween;

    switch (round % 8)
    {
        case 1:
        case 5:
            AttackNearest(true, false);
            break;
        case 2:
        case 6:
        {
            if (target != nullptr)
            {
                CallArtillery(0, round % 8 == 2 ? LargeStrike : SensorStrike, target->GetPosition(), 3, 0);
            }

            break;
        }
        case 3:
        {
            // A way of several points, so orders wait their turn.
            if (unit != nullptr)
            {
                const MCVector3D from = unit->GetPosition();
                std::array<MCWayPathPoint, 3> way;

                for (size_t i = 0; i < way.size(); i++)
                {
                    const float along = StepsAside * static_cast<float>(i + 1);
                    way[i].Location = OnTheGround(from.X + along, from.Y + (i % 2 == 0 ? StepsAside : 0.0f));
                }

                MCTacticalOrder order;
                order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
                order.InitWayPath(way);
                order.MoveParams.Wait = 0;
                unit->HandleTacticalOrder(order, 1, 0);
            }

            break;
        }
        case 7:
        {
            if (target != nullptr && target->GetPilot() != nullptr)
            {
                target->GetPilot()->OrderWithdraw(0, MCOrderOrigin::Commander, MCVector3D(0.0f, 0.0f, 0.0f));
            }

            break;
        }
        default:
            AttackNearest(false, false);
            break;
    }
}

auto MCBusyBattle::LongFight(int32_t turn) -> void
{
    constexpr int32_t FirstLanding = 5;
    constexpr int32_t TurnsBetweenLandings = 600;
    constexpr int32_t TurnsBetweenFires = 90;
    constexpr float FarFromTarget = 700.0f;
    constexpr float MostAsideMeters = 100.0f;
    constexpr float BurnSeconds = 30.0f;
    const std::shared_ptr<MCTeam> home = HomeTeam();
    const std::shared_ptr<MCTeam> enemy = EnemyTeam();
    REQUIRE(home != nullptr);
    REQUIRE(enemy != nullptr);
    std::vector<std::shared_ptr<MCMover>> targets;
    std::ranges::copy_if(enemy->GetRoster(), std::back_inserter(targets), InPlay);

    if (turn % TurnsBetweenLandings == FirstLanding && !targets.empty())
    {
        size_t landed = 0;

        for (const std::shared_ptr<MCMover>& unit : home->GetRoster())
        {
            if (!InPlay(unit))
            {
                continue;
            }

            const MCVector3D by = targets[landed++ % targets.size()]->GetPosition();
            const std::optional<MCVector3D> spot =
                MCNearestSpot(MCVector3D(by.X - FarFromTarget, by.Y - FarFromTarget, 0.0f), MostAsideMeters,
                              [](const MCVector3D& at) { return GameMap().CellPassable(at); });

            if (spot.has_value())
            {
                MCVector3D at = OnTheGround(spot->X, spot->Y);
                unit->SetPosition(at);
            }
        }
    }

    // The nearest tree standing, whose fire the dice may spread.
    if (turn % TurnsBetweenFires == TurnsBetweenFires / 2 && !targets.empty())
    {
        const MCVector3D by = targets.front()->GetPosition();
        const std::shared_ptr<MCGameObject> tree =
            Nearest(by.X, by.Y, [](MCGameObject& object)
                    { return object.ObjectClass == MCObjectClass::Tree && object.IsDisabled() == 0; });
        static_cast<MCTree&>(*tree).LightOnFire(BurnSeconds);
    }

    SendInto(turn);
}

auto MCBusyBattle::Stage(int32_t turn) -> void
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

auto MCBusyBattle::InView(int32_t turn) -> MCVector3D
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
