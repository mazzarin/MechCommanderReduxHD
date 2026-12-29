#include "stdafx.h"
#include "object/MCPassing.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMoveMap.h"
#include "ai/MCMovePath.h"
#include "ai/MCOpenedGround.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCWalkRoute.h"
#include "lib/MCSameMaths.h"
#include "main/MCMissionGlobals.h"
#include "object/MCGroupMoves.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCParkingSpots.h"
#include "terrain/MCTerrain.h"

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
    /// <summary>Another way is no longer a walk than the one it has by more than this, its waits not counted.</summary>
    constexpr float LongerSeconds = 2.0f;
    /// <summary>How near to where it was sent a unit picks its spot.</summary>
    constexpr float SpotMetres = 60.0f;
    /// <summary>The most spots it looks for a way to at a time.</summary>
    constexpr int32_t MostSpotsTried = 3;
    /// <summary>Units sent to cells this near each other were sent to the same place.</summary>
    constexpr int32_t SamePlaceCells = 3;
    /// <summary>How long a unit waiting for another is taken to stand.</summary>
    constexpr float WaitingSeconds = 1.0f;
    /// <summary>MCMoveOrders::PathType's: the way to the goal at once, and leg by leg through the areas' doors.</summary>
    constexpr int8_t SimplePath = 1;
    constexpr int8_t GlobalPath = 2;
    constexpr float Forever = std::numeric_limits<float>::infinity();

    using MCCell = MCPathSearch::MCMapCell;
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
        return MCLengthOf(to.X - from.X, to.Y - from.Y) * MetersPerWorldUnit;
    }

    auto CellMetres() -> float
    {
        return MCTerrain::MetersPerVertexDivMapcellDim * MetersPerWorldUnit;
    }

    /// <summary>Whether <paramref name="path"/> is a leg of a longer way, which the unit goes on past.</summary>
    auto GoesOnPast(const MCMoveOrders& orders, const MCMovePath& path) -> bool
    {
        // (A save's leg can be none of the route's.)
        return orders.PathType == GlobalPath && path.GlobalStep >= 0 && path.GlobalStep < orders.NumGlobalSteps - 1;
    }

    /// <summary>Adds the cells <paramref name="unit"/> holds from now on, as its paths and speed have it.</summary>
    void AddHeldCells(MCMover& unit, std::vector<MCHeldCell>& held)
    {
        const std::shared_ptr<MCMechWarrior> pilot = unit.GetPilot();
        const MCMoveOrders& orders = pilot->MoveOrders;
        const float speed = MCGroupMoves::TravelSpeed(unit);
        MCCell cell = CellOf(*unit.GetObjPosition());
        // Sent on to another place from where this way ends, it doesn't stay there.
        MCVector3D after;
        const bool sentOn = pilot->GetNextWayPoint(after, 0) != 0;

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
        bool followed = true;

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

            // Still on its way as the following ends, it doesn't stay where it is then.
            followed = path->CurStep >= path->NumStepsWhenNotPaused || at < FollowedSeconds;
            stays = !GoesOnPast(orders, *path) && !sentOn;

            if (!GoesOnPast(orders, *path))
            {
                break;
            }
        }

        held.push_back(
            {.Cell = cell, .From = holdsFrom, .Until = stays && followed ? Forever : at + CellMetres() / speed});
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

    /// <summary>The cells the units near <paramref name="mover"/> hold from now on.</summary>
    auto HeldNear(MCMover& mover) -> std::vector<MCHeldCell>
    {
        std::vector<MCHeldCell> held;

        for (const std::shared_ptr<MCMover>& unit : NearUnits(mover))
        {
            AddHeldCells(*unit, held);
        }

        return held;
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
    /// Plans the rest of <paramref name="mover"/>'s leg again (MCMechWarrior::CalcMovePath's, to the same door or end, or
    /// to end at <paramref name="spot"/>), clear of each cell of <paramref name="held"/> held about when it would be
    /// there. The door's cell it comes out at goes to <paramref name="doorCell"/>. Its own next cell keeps its lock, and
    /// so costs a little more: let go of and taken again here, it could be one a slower unit is about to walk into.
    /// </summary>
    auto PlanWay(MCMover& mover, float speed, std::span<const MCHeldCell> held, std::array<int32_t, 2>& doorCell,
                 const std::optional<MCCell>& spot = std::nullopt) -> std::optional<MCMovePath>
    {
        const MCMoveOrders& orders = mover.GetPilot()->MoveOrders;
        const MCMovePath& path = *orders.Path[0];
        const MCObjectPosition& at = *mover.GetObjPosition();
        const MCCell here = CellOf(at);
        const float cellSeconds = CellMetres() / speed;
        const MCPathStep& last = path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)];
        const MCCell end = spot.value_or(CellOf(last));
        // In the area the leg goes through, the way is to any cell of its door; else to the step the leg ends at.
        const bool toDoor =
            GoesOnPast(orders, path) && MCOpenedGround::AreaOf(GlobalMoveMap(), GameMap(), at.TileR, at.TileC) ==
                                            orders.GlobalPath[static_cast<size_t>(path.GlobalStep)].ThruArea;
        MCPathSearch search;
        search.MovingObject = mover.SharedAs<MCGameObject>();

        for (const MCHeldCell& hold : held)
        {
            const auto rows = static_cast<float>(std::abs(hold.Cell.R - here.R));
            const auto cols = static_cast<float>(std::abs(hold.Cell.C - here.C));
            const float soonest =
                (std::max(rows, cols) + (std::numbers::sqrt2_v<float> - 1.0f) * std::min(rows, cols)) * cellSeconds;

            if (hold.Cell != here && (toDoor || hold.Cell != end) && hold.Until > soonest - cellSeconds &&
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
            if (MCOpenedGround::LegDoor(GlobalMoveMap(), GameMap(), leg.GoalDoor).Open == 0)
            {
                return std::nullopt;
            }

            MCGroupMoves::AimAtDoor(search, orders, path.GlobalStep);
            MCVector3D doorPlace;
            steps = mover.CalcMovePath(search, way, start, leg.ThruArea, leg.GoalDoor, orders.GlobalGoalLocation,
                                       doorPlace, doorCell, params);
        }
        else
        {
            // Both searches look through a window of tiles the end must be in: its sector, or so many round the unit.
            const int32_t sector = GlobalMoveMap().SectorDim;
            const int32_t endTileR = end.R / MapCellDim;
            const int32_t endTileC = end.C / MapCellDim;
            const bool sameSector = at.TileR / sector == endTileR / sector && at.TileC / sector == endTileC / sector;
            const bool inRange = std::abs(at.TileR - endTileR) <= SimpleMovePathRange &&
                                 std::abs(at.TileC - endTileC) <= SimpleMovePathRange;

            if (!sameSector && !inRange)
            {
                return std::nullopt;
            }

            doorCell = {end.R, end.C};
            std::array<int32_t, 2> goalCell{};
            steps = mover.CalcMovePath(search, way, sameSector ? GlobalPath : SimplePath, start,
                                       spot.has_value() ? MapCellToWorldPos(end.R, end.C) : last.Destination, goalCell,
                                       params);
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

    /// <summary>Whether <paramref name="mover"/> is a player's unit on a run, its path its own to change.</summary>
    auto WalksItsPath(MCMover& mover) -> bool
    {
        MCVector3D landing;

        if (!MCGroupMoves::Runs(mover) || mover.GetPilot()->MoveOrders.MoveState != MCMoveState::Forward ||
            mover.GetObjPosition() == nullptr || mover.IsJumping(landing) != 0)
        {
            return false;
        }

        const MCMovePath& path = *mover.GetPilot()->MoveOrders.Path[0];
        return path.CurStep < path.NumStepsWhenNotPaused;
    }

    /// <summary>Whether <paramref name="mover"/>'s player sent it to a place, where it is to stop.</summary>
    auto GoesToPlace(MCMover& mover) -> bool
    {
        const MCMechWarrior& pilot = *mover.GetPilot();
        const MCTacticalOrder& order = pilot.CurTacOrder;
        MCVector3D next;
        return order.Code == MCTacticalOrderCode::MoveToPoint && order.Origin == MCOrderOrigin::Player &&
               order.MoveParams.EscapeTile == 0 && pilot.GetNextWayPoint(next, 0) == 0;
    }

    /// <summary>The cells between two, the further way of the two.</summary>
    auto CellsBetween(const MCRouteCell& from, const MCRouteCell& to) -> int32_t
    {
        return std::max(std::abs(to[0] - from[0]), std::abs(to[1] - from[1]));
    }

    /// <summary>One of the group still on its way: when it gets there, and where it comes in.</summary>
    struct MCComing
    {
        float Seconds = 0.0f;
        int32_t Part = 0;
        MCRouteCell Entry{};
    };

    /// <summary>When and where <paramref name="unit"/> comes in to <paramref name="goal"/>, by its route from here on.</summary>
    auto ComesIn(MCMover& unit, const MCRouteCell& goal, float speed) -> MCComing
    {
        const MCCell at = CellOf(*unit.GetObjPosition());
        const MCRouteCell here = {at.R, at.C};
        const std::vector<MCRouteCell>& route = unit.GetPilot()->MoveOrders.Route;
        const auto cellsTo = [](const MCRouteCell& from, const MCRouteCell& to)
        { return MCLengthOf(static_cast<float>(to[0] - from[0]), static_cast<float>(to[1] - from[1])); };

        if (route.empty())
        {
            return {.Seconds = cellsTo(here, goal) * CellMetres() / speed, .Part = unit.PartId, .Entry = here};
        }

        const auto on =
            std::ranges::min_element(route, {}, [&](const MCRouteCell& cell) { return cellsTo(here, cell); });
        float cells = 0.0f;

        for (auto step = on; std::next(step) != route.end(); ++step)
        {
            cells += cellsTo(*step, *std::next(step));
        }

        const auto in = std::find_if(on, route.end(), [&goal](const MCRouteCell& cell)
                                     { return CellsBetween(cell, goal) <= MCParkingSpots::Reach; });
        return {.Seconds = cells * CellMetres() / speed, .Part = unit.PartId, .Entry = in != route.end() ? *in : here};
    }

    /// <summary>Every unit on the map that stands in the way of others, of any side.</summary>
    auto StandingUnits(const MCMover& mover) -> std::vector<std::shared_ptr<MCMover>>
    {
        std::vector<std::shared_ptr<MCMover>> units;

        for (const std::shared_ptr<MCObjectList>& side : {InnerSphereMechList(), ClanMechList(), RenegadesMechList()})
        {
            if (side == nullptr)
            {
                continue;
            }

            for (const std::shared_ptr<MCBaseObject>& object : *side)
            {
                if (object.get() == &mover || !IsMoverClass(object->ObjectClass))
                {
                    continue;
                }

                auto unit = std::static_pointer_cast<MCMover>(object);

                if (unit->IsDisabled() == 0 && unit->GetPilot() != nullptr && unit->GetObjPosition() != nullptr)
                {
                    units.push_back(std::move(unit));
                }
            }
        }

        return units;
    }

    /// <summary>The ground as <paramref name="mover"/> walks it.</summary>
    auto GroundFor(MCMover& mover) -> MCParkingSpots::MCGround
    {
        const auto tileOf = [](const MCRouteCell& cell) -> const MCMapTile&
        { return GameMap().TileAt(cell[0] / MapCellDim, cell[1] / MapCellDim); };

        return {.Walkable =
                    [&mover, tileOf](const MCRouteCell& cell)
                {
                    if (cell[0] < 0 || cell[1] < 0 || !GameMap().OnMap(cell[0] / MapCellDim, cell[1] / MapCellDim))
                    {
                        return false;
                    }

                    const int32_t in = cell[0] % MapCellDim * MapCellDim + cell[1] % MapCellDim;
                    return MCMoveMap::TileCosts(tileOf(cell), 1, mover.GetOverlayWeightClass(),
                                                mover.GetAlignment())[static_cast<size_t>(in)] < MCMoveMap::BlockedCost;
                },
                .Stops =
                    [tileOf](const MCRouteCell& cell)
                {
                    // Nobody stops in a gate or on a bridge, unless sent there.
                    const uint32_t overlay = tileOf(cell).OverlayType();
                    return !IsGateOverlay(overlay) && !OverlayIsBridge[overlay];
                }};
    }

    /// <summary>Whether this is one of the frames <paramref name="mover"/> looks on.</summary>
    auto LooksNow(const MCMover& mover) -> bool
    {
        constexpr int32_t Turns = 8;
        const float turn = static_cast<float>(mover.PartId % Turns) / Turns;
        return std::floor(ScenarioTime * LooksPerSecond + turn) !=
               std::floor((ScenarioTime - FrameLength) * LooksPerSecond + turn);
    }

    /// <summary>
    /// <paramref name="mover"/>'s way to stop at <paramref name="spot"/>, clear of <paramref name="held"/>'s cells; none
    /// when there's none, or only one well out of the way: it looks again, nearer.
    /// </summary>
    auto WayToSpot(MCMover& mover, float speed, std::span<const MCHeldCell> held, const MCCell& spot)
        -> std::optional<MCMovePath>
    {
        const MCMovePath& path = *mover.GetPilot()->MoveOrders.Path[0];
        std::array<int32_t, 2> doorCell{};
        std::optional<MCMovePath> way = PlanWay(mover, speed, held, doorCell, spot);

        if (!way.has_value())
        {
            return std::nullopt;
        }

        const std::optional<MCWalk> walk = WalkOf(mover, *way, speed, held);
        const std::optional<MCWalk> unheld = WalkOf(mover, *way, speed, {});
        const std::optional<MCWalk> now = WalkOf(mover, path, speed, {});

        if (!walk.has_value() || walk->Seconds == Forever || !unheld.has_value() || !now.has_value())
        {
            return std::nullopt;
        }

        const MCPathStep& last = path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)];
        const float apart = MetresBetween(last.Destination, MapCellToWorldPos(spot.R, spot.C)) / speed;
        return unheld->Seconds <= now->Seconds + apart + LongerSeconds ? way : std::nullopt;
    }
}

auto MCPassing::Steer(MCMover& mover) -> void
{
    if (MCGroupMoves::InForce() && LooksNow(mover) && WalksItsPath(mover) && !TakeSpot(mover))
    {
        TakeWayRound(mover);
    }
}

auto MCPassing::TakeWayRound(MCMover& mover) -> bool
{
    const float speed = MCGroupMoves::TravelSpeed(mover);

    if (!WalksItsPath(mover) || speed <= 0.0f)
    {
        return false;
    }

    const std::vector<MCHeldCell> held = HeldNear(mover);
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

    // A slow unit sent well out of its way isn't there sooner for it: who held it up has often moved on by then.
    const std::optional<MCWalk> unheld = WalkOf(mover, path, speed, {});
    const std::optional<MCWalk> unheldRound = WalkOf(mover, *way, speed, {});

    if (!unheld.has_value() || !unheldRound.has_value() || unheldRound->Seconds - unheld->Seconds > LongerSeconds)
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

auto MCPassing::TakeSpot(MCMover& mover) -> bool
{
    const float speed = MCGroupMoves::TravelSpeed(mover);

    if (!WalksItsPath(mover) || speed <= 0.0f || !GoesToPlace(mover))
    {
        return false;
    }

    MCMechWarrior& pilot = *mover.GetPilot();
    MCMoveOrders& orders = pilot.MoveOrders;
    MCMovePath& path = *orders.Path[0];
    const MCVector3D& sentTo = orders.OriginalGlobalGoal[1];

    if (GoesOnPast(orders, path) || MetresBetween(mover.GetPosition(), sentTo) > SpotMetres)
    {
        return false;
    }

    const MCRouteCell goal = MCScenarioMap::MapCellAt(sentTo);
    std::vector<MCRouteCell> taken;
    std::vector<MCComing> coming;

    for (const std::shared_ptr<MCMover>& unit : StandingUnits(mover))
    {
        const MCMoveOrders& theirs = unit->GetPilot()->MoveOrders;
        const float theirSpeed = MCGroupMoves::TravelSpeed(*unit);

        if (theirs.Path[0]->CurStep >= theirs.Path[0]->NumStepsWhenNotPaused || theirSpeed <= 0.0f)
        {
            const MCCell at = CellOf(*unit->GetObjPosition());
            taken.push_back({at.R, at.C});
        }
        else if (unit->GetCommanderId() == mover.GetCommanderId() && MCGroupMoves::Runs(*unit) && GoesToPlace(*unit) &&
                 CellsBetween(MCScenarioMap::MapCellAt(theirs.OriginalGlobalGoal[1]), goal) <= SamePlaceCells)
        {
            if (theirs.Spot.has_value())
            {
                taken.push_back(*theirs.Spot);
            }
            else
            {
                coming.push_back(ComesIn(*unit, goal, theirSpeed));
            }
        }
    }

    // It has its spot, unless another has come to stand in it; by itself, it needs none.
    if (orders.Spot.has_value()
            ? !std::ranges::contains(taken, *orders.Spot)
            : coming.empty() && std::ranges::none_of(taken, [&goal](const MCRouteCell& cell)
                                                     { return CellsBetween(cell, goal) <= MCParkingSpots::Reach; }))
    {
        return false;
    }

    const auto later = [](const MCComing& one, const MCComing& other)
    { return std::pair(-one.Seconds, one.Part) < std::pair(-other.Seconds, other.Part); };
    const MCComing own = ComesIn(mover, goal, speed);
    const auto before =
        static_cast<size_t>(std::erase_if(coming, [&](const MCComing& unit) { return later(own, unit); }));
    std::ranges::sort(coming, later);
    std::vector<MCRouteCell> entries;
    std::ranges::transform(coming, std::back_inserter(entries), &MCComing::Entry);
    const MCCell here = CellOf(*mover.GetObjPosition());
    const MCCell endsAt = CellOf(path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)]);
    const std::vector<MCHeldCell> held = HeldNear(mover);
    std::vector<MCHeldCell> staying;
    std::ranges::copy_if(held, std::back_inserter(staying),
                         [](const MCHeldCell& hold) { return hold.Until == Forever; });
    std::optional<MCRouteCell> spot;
    std::optional<MCMovePath> way;

    for (int32_t tries = 0; tries < MostSpotsTried && !way.has_value(); tries++)
    {
        spot = MCParkingSpots::Pick(goal, {here.R, here.C}, entries, before, taken, GroundFor(mover));

        if (!spot.has_value())
        {
            return false;
        }

        const MCCell end{(*spot)[0], (*spot)[1]};

        if (end == endsAt)
        {
            orders.Spot = spot;
            return false;
        }

        // Round everyone in its way, or else round those who stay: the ones walking it waits for or goes round when it's
        // there. With no way there, the next spot.
        way = WayToSpot(mover, speed, held, end);

        if (!way.has_value())
        {
            way = WayToSpot(mover, speed, staying, end);
        }

        taken.push_back(*spot);
    }

    if (!way.has_value())
    {
        return false;
    }

    // Paused, it stays so until its new way is seen to be clear (CrashAvoidanceSystem).
    if (path.NumSteps == 0)
    {
        way->NumSteps = 0;
    }

    path = std::move(*way);
    orders.Spot = spot;
    // Where its order ends, as 1998's keeps it for a path cut short (MCMechWarrior::CalcMovePath).
    orders.GlobalGoalLocation = path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)].Destination;
    pilot.CurTacOrder.SetWayPoint(0, orders.GlobalGoalLocation);
    return true;
}
