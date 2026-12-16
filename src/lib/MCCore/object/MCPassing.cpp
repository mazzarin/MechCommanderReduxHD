#include "stdafx.h"
#include "object/MCPassing.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMoveMap.h"
#include "ai/MCMovePath.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "save/MCPlayedSettings.h"
#include "sprite/MCMechActor.h"
#include "terrain/MCTerrain.h"

int GPassSlower = 0;

namespace
{
    /// <summary>How often a unit looks for a way round; units look on different frames.</summary>
    constexpr float LooksPerSecond = 4.0f;
    /// <summary>A hold-up further off than this is left to a later look.</summary>
    constexpr float LookAheadSeconds = 4.0f;
    /// <summary>How far ahead the others' moves are followed.</summary>
    constexpr float FollowedSeconds = 30.0f;
    /// <summary>A way round must come out this much sooner than the way it has.</summary>
    constexpr float WorthSeconds = 0.5f;
    /// <summary>How many cells' walk later than the straight way a cell may be come to and still be kept clear of who
    /// holds it then.</summary>
    constexpr float SpareCells = 3.0f;
    /// <summary>How long a unit waiting for another is taken to stand.</summary>
    constexpr float WaitingSeconds = 1.0f;
    /// <summary>MCMoveOrders::PathType's: the way to the goal at once, and leg by leg through the areas' doors.</summary>
    constexpr int8_t SimplePath = 1;
    constexpr int8_t GlobalPath = 2;
    constexpr float Forever = std::numeric_limits<float>::infinity();

    using MCCell = MCPathSearch::MCMapCell;
    /// <summary>The walk's gesture in a mech's tree.</summary>
    constexpr uint32_t WalkGesture = 4;

    /// <summary>A cell another unit holds (stands in, or locks as its next), from now, in seconds.</summary>
    struct MCHeldCell
    {
        MCCell Cell;
        float From = 0.0f;
        float Until = 0.0f;
    };

    /// <summary>A path's steps left as a unit would walk them past what others hold.</summary>
    struct MCWalk
    {
        /// <summary>When it is at the end, its waits counted.</summary>
        float Seconds = 0.0f;
        /// <summary>When it first waits, if it does.</summary>
        std::optional<float> Waits;
    };

    auto CellOf(const MCPathStep& step) -> MCCell
    {
        return {step.TileR * MapCellDim + step.CellR, step.TileC * MapCellDim + step.CellC};
    }

    auto CellOf(const MCObjectPosition& at) -> MCCell
    {
        return {at.TileR * MapCellDim + at.CellR, at.TileC * MapCellDim + at.CellC};
    }

    auto MetresBetween(const MCVector3D& from, const MCVector3D& to) -> float
    {
        return std::hypot(to.X - from.X, to.Y - from.Y) * MetersPerWorldUnit;
    }

    auto CellMetres() -> float
    {
        return MCTerrain::MetersPerVertexDivMapcellDim * MetersPerWorldUnit;
    }

    /// <summary>The metres a second <paramref name="unit"/> goes at under its orders.</summary>
    auto TravelSpeed(MCMover& unit) -> float
    {
        const bool run = unit.GetPilot()->MoveOrders.Run != 0;

        if (unit.ObjectClass != MCObjectClass::BattleMech)
        {
            return unit.MaxRunSpeed;
        }

        auto& mech = static_cast<MCBattleMech&>(unit);
        // A limping mech has the one speed.
        return run || mech.LegStatus > 1
                   ? mech.CalcMaxSpeed()
                   : static_cast<MCMechActor&>(*mech.Appearance).GetVelocityOfGesture(WalkGesture);
    }

    /// <summary>Whether <paramref name="path"/> is a leg of a longer way, which the unit goes on past.</summary>
    auto GoesOnPast(const MCMoveOrders& orders, const MCMovePath& path) -> bool
    {
        return orders.PathType == GlobalPath && path.GlobalStep < orders.NumGlobalSteps - 1;
    }

    /// <summary>Adds the cells <paramref name="unit"/> holds from now on, as its paths and speed have it.</summary>
    void AddHeldCells(MCMover& unit, std::vector<MCHeldCell>& held)
    {
        const MCMoveOrders& orders = unit.GetPilot()->MoveOrders;
        const float speed = TravelSpeed(unit);
        MCCell cell = CellOf(*unit.GetObjPosition());

        if (speed <= 0.0f || orders.Path[0]->CurStep >= orders.Path[0]->NumStepsWhenNotPaused)
        {
            held.push_back({.Cell = cell, .From = 0.0f, .Until = Forever});
            return;
        }

        // It holds the next cell from when it comes into this one (MCMover::UpdatePathLock), until it leaves that.
        MCVector3D place = unit.GetPosition();
        float at = orders.Path[0]->NumSteps == 0 ? WaitingSeconds : 0.0f;
        float holdsFrom = 0.0f;
        float cameIn = 0.0f;
        bool stays = false;

        for (const std::unique_ptr<MCMovePath>& path : orders.Path)
        {
            for (int32_t step = path->CurStep; step < path->NumStepsWhenNotPaused && at < FollowedSeconds; ++step)
            {
                const MCPathStep& next = path->StepList[static_cast<size_t>(step)];
                const float seconds = MetresBetween(place, next.Destination) / speed;
                const float leaves = at + seconds / 2.0f;
                held.push_back({.Cell = cell, .From = holdsFrom, .Until = leaves});
                holdsFrom = cameIn;
                cameIn = leaves;
                at += seconds;
                cell = CellOf(next);
                place = next.Destination;
            }

            stays = !GoesOnPast(orders, *path);

            if (stays)
            {
                break;
            }
        }

        held.push_back({.Cell = cell, .From = holdsFrom, .Until = stays ? Forever : at + CellMetres() / speed});
    }

    /// <summary>When the last hold on <paramref name="cell"/> that falls between the two times ends, if any does.</summary>
    auto HeldUntil(std::span<const MCHeldCell> held, const MCCell& cell, float from, float to) -> std::optional<float>
    {
        std::optional<float> until;

        for (const MCHeldCell& hold : held)
        {
            if (hold.Cell == cell && hold.From <= to && hold.Until > from)
            {
                until = std::max(until.value_or(0.0f), hold.Until);
            }
        }

        return until;
    }

    /// <summary>The units of <paramref name="mover"/>'s side near it that hold cells; not what it is sent to.</summary>
    auto NearUnits(MCMover& mover) -> std::vector<std::shared_ptr<MCMover>>
    {
        std::vector<std::shared_ptr<MCMover>> units;
        const std::shared_ptr<MCObjectList> side = MechListOf(mover.GetAlignment());

        if (side == nullptr)
        {
            return units;
        }

        const MCCell here = CellOf(*mover.GetObjPosition());
        const std::shared_ptr<MCGameObject> goal = LockObject(mover.GetPilot()->MoveOrders.GoalObject);
        const int32_t nearCells = SimpleMovePathRange * MapCellDim;

        for (const std::shared_ptr<MCBaseObject>& object : *side)
        {
            if (object.get() == &mover || object == goal || !IsMoverClass(object->ObjectClass))
            {
                continue;
            }

            auto unit = std::static_pointer_cast<MCMover>(object);
            const std::shared_ptr<const MCObjectPosition> at = unit->GetObjPosition();
            MCVector3D landing;

            // A disabled one holds no cell; one in the air comes down elsewhere.
            if (at != nullptr && unit->IsDisabled() == 0 && unit->GetPilot() != nullptr &&
                unit->IsJumping(landing) == 0 && std::abs(CellOf(*at).R - here.R) <= nearCells &&
                std::abs(CellOf(*at).C - here.C) <= nearCells)
            {
                units.push_back(std::move(unit));
            }
        }

        return units;
    }

    /// <summary>How <paramref name="mover"/> would walk <paramref name="path"/> from where it is; none over a jump.</summary>
    auto WalkOf(MCMover& mover, const MCMovePath& path, float speed, std::span<const MCHeldCell> held)
        -> std::optional<MCWalk>
    {
        const bool goesOn = GoesOnPast(mover.GetPilot()->MoveOrders, path);
        MCWalk walk;
        MCVector3D place = mover.GetPosition();

        for (int32_t step = path.CurStep; step < path.NumStepsWhenNotPaused; ++step)
        {
            const MCPathStep& next = path.StepList[static_cast<size_t>(step)];

            if (next.IsJump())
            {
                return std::nullopt;
            }

            const float seconds = MetresBetween(place, next.Destination) / speed;

            if (const std::optional<float> until = HeldUntil(held, CellOf(next), walk.Seconds, walk.Seconds + seconds))
            {
                // Its end taken, the move ends a step short of it (CrashAvoidanceSystem).
                if (step == path.NumStepsWhenNotPaused - 1 && !goesOn)
                {
                    return walk;
                }

                walk.Waits = walk.Waits.value_or(walk.Seconds);
                walk.Seconds = *until;
            }

            walk.Seconds += seconds;
            place = next.Destination;
        }

        return walk;
    }

    /// <summary>
    /// Plans the rest of <paramref name="mover"/>'s leg again (MCMechWarrior::CalcMovePath's, to the same door or end),
    /// clear of each cell of <paramref name="held"/> held about when it would be there. The door's cell it comes out at
    /// goes to <paramref name="doorCell"/>.
    /// </summary>
    auto PlanWay(MCMover& mover, float speed, std::span<const MCHeldCell> held, std::array<int32_t, 2>& doorCell)
        -> std::optional<MCMovePath>
    {
        const MCMoveOrders& orders = mover.GetPilot()->MoveOrders;
        const MCMovePath& path = *orders.Path[0];
        const MCObjectPosition& at = *mover.GetObjPosition();
        const MCCell here = CellOf(at);
        const float cellSeconds = CellMetres() / speed;
        const MCPathStep& last = path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)];
        // In the area the leg goes through, the way is to any cell of its door; else to the step the leg ends at.
        const bool toDoor =
            GoesOnPast(orders, path) && GlobalMoveMap().CalcArea(at.TileR, at.TileC) ==
                                            orders.GlobalPath[static_cast<size_t>(path.GlobalStep)].ThruArea;
        MCPathSearch search;
        search.MovingObject = mover.SharedAs<MCGameObject>();

        for (const MCHeldCell& hold : held)
        {
            const auto rows = static_cast<float>(std::abs(hold.Cell.R - here.R));
            const auto cols = static_cast<float>(std::abs(hold.Cell.C - here.C));
            const float soonest =
                (std::max(rows, cols) + (std::numbers::sqrt2_v<float> - 1.0f) * std::min(rows, cols)) * cellSeconds;

            if (hold.Cell != here && (toDoor || hold.Cell != CellOf(last)) && hold.Until > soonest - cellSeconds &&
                hold.From < soonest + SpareCells * cellSeconds)
            {
                search.Closed.push_back(hold.Cell);
            }
        }

        constexpr uint32_t params = MCMoveMap::StandingBlocks | MCMoveMap::LocksCost;
        MCVector3D start = mover.GetPosition();
        MCMovePath way;
        int32_t steps = 0;

        if (toDoor)
        {
            const MCGlobalPathStep& leg = orders.GlobalPath[static_cast<size_t>(path.GlobalStep)];

            // A door shut since the route was planned: the route is the original's to plan again.
            if (GlobalMoveMap().Doors[static_cast<size_t>(leg.GoalDoor)].Open == 0)
            {
                return std::nullopt;
            }

            MCVector3D doorPlace;
            steps = mover.CalcMovePath(search, way, start, leg.ThruArea, leg.GoalDoor, orders.GlobalGoalLocation,
                                       doorPlace, doorCell, params);
        }
        else
        {
            // Both searches look through a window of tiles the end must be in: its sector, or so many round the unit.
            const int32_t sector = GlobalMoveMap().SectorDim;
            const bool sameSector =
                at.TileR / sector == last.TileR / sector && at.TileC / sector == last.TileC / sector;
            const bool inRange = std::abs(at.TileR - last.TileR) <= SimpleMovePathRange &&
                                 std::abs(at.TileC - last.TileC) <= SimpleMovePathRange;

            if (!sameSector && !inRange)
            {
                return std::nullopt;
            }

            const MCCell end = CellOf(last);
            doorCell = {end.R, end.C};
            std::array<int32_t, 2> goalCell{};
            steps = mover.CalcMovePath(search, way, sameSector ? GlobalPath : SimplePath, start, last.Destination,
                                       goalCell, params);
        }

        if (steps < 1)
        {
            return std::nullopt;
        }

        way.NumSteps = steps;
        way.NumStepsWhenNotPaused = steps;
        way.GlobalStep = path.GlobalStep;
        way.Target = path.Target;
        return way;
    }

    /// <summary>Whether <paramref name="mover"/> is one of the player's units on a run, its path its own to change.</summary>
    auto RunsForPlayer(MCMover& mover) -> bool
    {
        const std::shared_ptr<MCCommander> home = HomeCommander();
        const std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();
        MCVector3D landing;

        if (home == nullptr || pilot == nullptr || mover.GetCommanderId() != home->GetId() ||
            pilot->MoveOrders.Run == 0 || pilot->MoveOrders.MoveState != MCMoveState::Forward ||
            mover.GetObjPosition() == nullptr || mover.IsJumping(landing) != 0)
        {
            return false;
        }

        const MCMovePath& path = *pilot->MoveOrders.Path[0];
        return path.CurStep < path.NumStepsWhenNotPaused;
    }

    /// <summary>Whether this is one of the frames <paramref name="mover"/> looks on.</summary>
    auto LooksNow(const MCMover& mover) -> bool
    {
        constexpr int32_t Turns = 8;
        const float turn = static_cast<float>(mover.PartId % Turns) / Turns;
        return std::floor(ScenarioTime * LooksPerSecond + turn) !=
               std::floor((ScenarioTime - FrameLength) * LooksPerSecond + turn);
    }
}

auto MCPassing::InForce() -> bool
{
    return MultiPlayer() == nullptr && MCPlayedSettings::Of(GPassSlower) != 0;
}

auto MCPassing::TakeWayRound(MCMover& mover) -> bool
{
    if (!InForce() || !LooksNow(mover) || !RunsForPlayer(mover))
    {
        return false;
    }

    const float speed = TravelSpeed(mover);

    if (speed <= 0.0f)
    {
        return false;
    }

    std::vector<MCHeldCell> held;

    for (const std::shared_ptr<MCMover>& unit : NearUnits(mover))
    {
        AddHeldCells(*unit, held);
    }

    MCMoveOrders& orders = mover.GetPilot()->MoveOrders;
    MCMovePath& path = *orders.Path[0];
    const std::optional<MCWalk> now = WalkOf(mover, path, speed, held);

    if (!now.has_value() || !now->Waits.has_value() || *now->Waits > LookAheadSeconds)
    {
        return false;
    }

    std::array<int32_t, 2> doorCell{};
    std::optional<MCMovePath> way = PlanWay(mover, speed, held, doorCell);

    if (!way.has_value())
    {
        return false;
    }

    const std::optional<MCWalk> round = WalkOf(mover, *way, speed, held);

    if (!round.has_value() || round->Seconds == Forever || round->Seconds + WorthSeconds > now->Seconds)
    {
        return false;
    }

    // A unit paused behind the other stays so until its new way is seen to be clear (CrashAvoidanceSystem).
    if (path.NumSteps == 0)
    {
        way->NumSteps = 0;
    }

    const MCCell leftAt = CellOf(path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)]);
    path = std::move(*way);

    // Out at another cell of the door, the next leg, planned from the old one, is planned again.
    if (GoesOnPast(orders, path) && MCCell{doorCell[0], doorCell[1]} != leftAt)
    {
        std::ranges::copy(doorCell, orders.GlobalPath[static_cast<size_t>(path.GlobalStep)].GoalCell);
        orders.Path[1]->Clear();
        // Planning a leg moves on to it first (MCMechWarrior::CalcMovePath): back to this one.
        orders.CurGlobalStep = path.GlobalStep;
    }

    return true;
}
