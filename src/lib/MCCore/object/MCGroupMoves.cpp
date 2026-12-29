#include "stdafx.h"
#include "object/MCGroupMoves.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveMap.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCOpenedGround.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCWalkRoute.h"
#include "lib/MCSameMaths.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCObjectSystem.h"
#include "save/MCPlayedSettings.h"
#include "sprite/MCMechActor.h"

int GBetterPathfinding = 0;

namespace
{
    /// <summary>Units whose goals are this near are on their way to the same place.</summary>
    constexpr float SamePlaceMetres = 200.0f;
    /// <summary>A unit is slower than another by more than this, in metres a second.</summary>
    constexpr float SlowerBy = 0.1f;
    /// <summary>The walk's gesture in a mech's tree.</summary>
    constexpr uint32_t WalkGesture = 4;
    /// <summary>MCMechWarrior::CalcMovePath's flags that have the whole way planned again.</summary>
    constexpr uint32_t StartsOver = 0x100 | 0x200;
    /// <summary>MCMoveOrders::GoalType of a unit sent nowhere.</summary>
    constexpr int32_t NoGoal = -1;

    /// <summary>Whether <paramref name="mover"/> is a player's: the one here, or in a match anyone's.</summary>
    auto IsPlayers(MCMover& mover) -> bool
    {
        if (MultiPlayer() != nullptr)
        {
            return MCForces::IsPlayerCommander(mover.GetCommanderId());
        }

        const std::shared_ptr<MCCommander> home = HomeCommander();
        return home != nullptr && mover.GetCommanderId() == home->GetId();
    }

    /// <summary>The units of <paramref name="mover"/>'s player that are slower and on a route to <paramref name="goal"/>.</summary>
    auto SlowerOnTheWay(MCMover& mover, const MCVector3D& goal) -> std::vector<std::shared_ptr<MCMover>>
    {
        std::vector<std::shared_ptr<MCMover>> units;
        const std::shared_ptr<MCObjectList> side = MechListOf(mover.GetAlignment());

        if (side == nullptr)
        {
            return units;
        }

        const float speed = MCGroupMoves::TravelSpeed(mover);

        for (const std::shared_ptr<MCBaseObject>& object : *side)
        {
            if (object.get() == &mover || !IsMoverClass(object->ObjectClass))
            {
                continue;
            }

            auto unit = std::static_pointer_cast<MCMover>(object);

            if (unit->GetCommanderId() != mover.GetCommanderId() || unit->IsDisabled() != 0 ||
                !MCGroupMoves::Runs(*unit))
            {
                continue;
            }

            const MCMoveOrders& orders = unit->GetPilot()->MoveOrders;
            const float apart = MCLengthOf(orders.GlobalGoalLocation.X - goal.X, orders.GlobalGoalLocation.Y - goal.Y) *
                                MetersPerWorldUnit;

            if (!orders.Route.empty() && apart <= SamePlaceMetres &&
                MCGroupMoves::TravelSpeed(*unit) < speed - SlowerBy)
            {
                units.push_back(std::move(unit));
            }
        }

        return units;
    }

    /// <summary>Whether a unit stands where it is: on no way, nor about to be (a lance starts one after another), nor in a
    /// jump.</summary>
    auto Stands(const MCMechWarrior& pilot) -> bool
    {
        const MCTacticalOrder& order = pilot.CurTacOrder;
        const bool startsSoon = order.Code == MCTacticalOrderCode::MoveToPoint && ScenarioTime < order.DelayedTime;
        return pilot.MoveOrders.GoalType == NoGoal && pilot.MovePathRequest.lock() == nullptr && !startsSoon &&
               pilot.IsJumping() == 0;
    }

    /// <summary>
    /// The cells other units than <paramref name="mover"/> stand on: those a leg's path can't go by either
    /// (MCMoveMap::PlaceMovers).
    /// </summary>
    auto StandingCells(const MCMover& mover) -> std::vector<MCRouteCell>
    {
        std::vector<MCRouteCell> cells;

        for (const std::shared_ptr<MCObjectList>& side : AllMechLists())
        {
            for (const std::shared_ptr<MCBaseObject>& object : *side)
            {
                if (object.get() == &mover || !IsMoverClass(object->ObjectClass) ||
                    object->ObjectClass == MCObjectClass::Elemental)
                {
                    continue;
                }

                auto& unit = static_cast<MCMover&>(*object);
                const std::shared_ptr<MCMechWarrior> pilot = unit.GetPilot();

                if (unit.IsDisabled() == 0 && pilot != nullptr && Stands(*pilot))
                {
                    cells.push_back(MCScenarioMap::MapCellAt(unit.GetPosition()));
                }
            }
        }

        return cells;
    }
}

auto MCGroupMoves::InForce() -> bool
{
    return MultiPlayer() != nullptr ? MCMatchPlays(MCMatchRule::BetterPathfinding)
                                    : MCPlayedSettings::Of(GBetterPathfinding) != 0;
}

auto MCGroupMoves::Runs(MCMover& mover) -> bool
{
    const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();
    return pilot != nullptr && pilot->MoveOrders.Run != 0 && IsPlayers(mover);
}

auto MCGroupMoves::Plans(MCMover& mover) -> bool
{
    return InForce() && Runs(mover);
}

auto MCGroupMoves::Searches(MCMover& mover) -> bool
{
    return Plans(mover) || (InForce() && mover.GetPilot() != nullptr && IsPlayers(mover) &&
                            MCOpenedGround::Any(GlobalMoveMap(), GameMap()));
}

auto MCGroupMoves::MayPlanRoute(const MCMechWarrior& pilot, uint32_t moveParams) -> bool
{
    const auto mover = std::static_pointer_cast<MCMover>(pilot.GetVehicle());
    return mover != nullptr && (pilot.MoveOrders.PathType == 0 || (moveParams & StartsOver) != 0) && Searches(*mover);
}

auto MCGroupMoves::WaitsForRoute(const MCMechWarrior& pilot) -> bool
{
    return pilot.MovePathRequest.lock() != nullptr && MayPlanRoute(pilot, 0);
}

auto MCGroupMoves::TravelSpeed(MCMover& unit) -> float
{
    if (unit.ObjectClass != MCObjectClass::BattleMech)
    {
        return unit.MaxRunSpeed;
    }

    auto& mech = static_cast<MCBattleMech&>(unit);
    // A limping mech has the one speed.
    return unit.GetPilot()->MoveOrders.Run != 0 || mech.LegStatus > 1
               ? mech.CalcMaxSpeed()
               : static_cast<MCMechActor&>(*mech.Appearance).GetVelocityOfGesture(WalkGesture);
}

auto MCGroupMoves::Busy(MCMover& mover) -> std::shared_ptr<const MCBusyCells>
{
    if (!Plans(mover))
    {
        return nullptr;
    }

    const std::vector<std::shared_ptr<MCMover>> slower =
        SlowerOnTheWay(mover, mover.GetPilot()->MoveOrders.GlobalGoalLocation);

    if (slower.empty())
    {
        return nullptr;
    }

    auto busy = std::make_shared<MCBusyCells>(GlobalMoveMap().Height * MapCellDim, GlobalMoveMap().Width * MapCellDim);

    for (const std::shared_ptr<MCMover>& unit : slower)
    {
        busy->Add(unit->GetPilot()->MoveOrders.Route);
    }

    return busy;
}

auto MCGroupMoves::PlanRoute(MCMover& mover, MCVector3D start, MCVector3D goal) -> int32_t
{
    if (!Searches(mover))
    {
        return 0;
    }

    MCMoveOrders& orders = mover.GetPilot()->MoveOrders;
    MCRouteAsk ask{.Start = start,
                   .Goal = goal,
                   .Alignment = mover.GetAlignment(),
                   .OverlayLevel = mover.GetOverlayWeightClass(),
                   .Busy = Busy(mover),
                   .Now = ScenarioTime};

    if (MCOpenedGround::Any(GlobalMoveMap(), GameMap()))
    {
        ask.Standing = StandingCells(mover);
    }

    PathManager().NoteWholeMapSearch();
    std::array<MCGlobalPathStep, MCGlobalMap::MaxPathSteps> path{};
    int32_t steps = MCFindWalkRoute(GlobalMoveMap(), GameMap(), ask, path, orders.Route);

    if (steps == 0 && !ask.Standing.empty())
    {
        // No way but through a gap units stand in: it goes there and waits for them, as at any door.
        ask.Standing.clear();
        steps = MCFindWalkRoute(GlobalMoveMap(), GameMap(), ask, path, orders.Route);
    }

    const auto legs = std::span(path).first(static_cast<size_t>(steps));

    // On a walk it goes by 1998's route, unless ground 1998's knows nothing of is on the shortest.
    if (legs.empty() || (!Plans(mover) &&
                         std::ranges::none_of(legs, [](const MCGlobalPathStep& leg)
                                              { return MCOpenedGround::IsOpenedArea(GlobalMoveMap(), leg.ThruArea); })))
    {
        orders.Route.clear();
        return 0;
    }

    std::ranges::copy(legs, orders.GlobalPath.begin());

    if (const MCRouteCell& end = orders.Route.back(); end != MCScenarioMap::MapCellAt(goal))
    {
        // The goal can't be walked to: its last leg goes where the route does, beside it.
        orders.OriginalGlobalGoal[1] = MapCellToWorldPos(end[0], end[1]);
    }

    return steps;
}

auto MCGroupMoves::DoorCellOf(const MCMoveOrders& orders, int32_t leg) -> std::optional<std::array<int32_t, 2>>
{
    if (!InForce() || orders.Route.empty() || leg < 0 || leg >= orders.NumGlobalSteps - 1)
    {
        return std::nullopt;
    }

    MCGlobalMap& areas = GlobalMoveMap();
    const MCGlobalPathStep& step = orders.GlobalPath[static_cast<size_t>(leg)];
    const auto areaOf = [&areas](const MCRouteCell& cell)
    { return MCOpenedGround::AreaOf(areas, GameMap(), cell[0] / MapCellDim, cell[1] / MapCellDim); };

    int32_t crossed = 0;

    for (size_t at = 1; at < orders.Route.size(); at++)
    {
        const MCRouteCell& from = orders.Route[at - 1];
        const MCRouteCell& to = orders.Route[at];

        // A leg for each door gone through, in turn: a route can go by one more than once.
        if (areaOf(from) == areaOf(to) || crossed++ < leg)
        {
            continue;
        }

        return areaOf(from) == step.ThruArea && MCOpenedGround::DoorBetween(areas, GameMap(), step.ThruArea, areaOf(to),
                                                                            from, to) == step.GoalDoor
                   ? std::optional(from)
                   : std::nullopt;
    }

    return std::nullopt;
}

auto MCGroupMoves::AimAtDoor(MCPathSearch& search, const MCMoveOrders& orders, int32_t leg) -> void
{
    search.DoorCell = DoorCellOf(orders, leg);
    search.DoorCellOnly =
        search.DoorCell.has_value() && leg > 0 &&
        MCOpenedGround::SameDoor(GlobalMoveMap(), GameMap(), orders.GlobalPath[static_cast<size_t>(leg - 1)].GoalDoor,
                                 orders.GlobalPath[static_cast<size_t>(leg)].GoalDoor);
}
