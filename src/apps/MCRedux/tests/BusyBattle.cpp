#include "stdafx.h"
#include "BusyBattle.h"
#include "ai/MCTacticalOrder.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
#include "object/MCGate.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCObjectType.h"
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
