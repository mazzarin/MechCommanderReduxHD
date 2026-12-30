#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCTacticalOrder.h"
#include "ai/MCWalkRoute.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCGroupMoves.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCParkingSpots.h"
#include "object/MCTeam.h"
#include "terrain/MCTerrain.h"

// Port-only (Redux HD): passing a slower unit (object/MCPassing.h; SPEC-unit-ai.md, 3c).

namespace
{
    /// <summary>Mission 1's lance: two 'Mechs of 36 m/s and one of 27, on ground open to the south-east.</summary>
    constexpr int32_t Segment = 1;
    constexpr int32_t FastPart = 0x200;
    constexpr int32_t SlowPart = 0x201;
    constexpr int32_t OtherPart = 0x202;
    constexpr float FramesPerSecond = 60.0f;
    constexpr int32_t SettleFrames = 30;
    constexpr int32_t MostFrames = 60 * 120;
    constexpr float SpacingMetres = 26.0f;
    constexpr float RunMetres = 600.0f;
    /// <summary>Far enough that faster 'Mechs pass where a way round leaves an area at another cell of its door.</summary>
    constexpr float LongRunMetres = 700.0f;
    /// <summary>When each is there in the original's game, where the faster two stop behind the slow one.</summary>
    constexpr float OriginalSlowSeconds = 24.2f;
    constexpr float OriginalFastSeconds = 25.1f;
    constexpr float OriginalOtherSeconds = 26.8f;
    /// <summary>How much sooner the faster ones are there at least, and no later than this the slow one.</summary>
    constexpr float SoonerSeconds = 2.0f;
    constexpr float LaterSeconds = 1.0f;
    /// <summary>Selected behind as many, a unit stops a step short of where it's sent in 1998's game.</summary>
    constexpr int32_t LaterSelected = 3;
    constexpr float HeadingDegrees = 45.0f;
    /// <summary>Within this of its order's place a unit is there.</summary>
    constexpr float ThereMetres = 40.0f;
    /// <summary>Slower than this it stands; as long as this is a halt.</summary>
    constexpr float StandsMetresPerSecond = 1.0f;
    constexpr float HaltSeconds = 0.2f;
    /// <summary>MCMoveOrders::PathType: a route of legs through areas' doors.</summary>
    constexpr int32_t RoutePath = 2;

    auto Metres(const MCVector3D& from, const MCVector3D& to) -> float
    {
        return std::hypot(to.X - from.X, to.Y - from.Y) * MetersPerWorldUnit;
    }

    auto Along(const MCVector3D& from, float metres) -> MCVector3D
    {
        const float radians = HeadingDegrees * std::numbers::pi_v<float> / 180.0f;
        const float units = metres / MetersPerWorldUnit;
        MCVector3D to(from.X + std::cos(radians) * units, from.Y + std::sin(radians) * units, from.Z);
        to.Z = MCTerrain::GetTerrainElevation(to);
        return to;
    }

    /// <summary>A leg of a unit's way: which one, its steps and the cell it ends at.</summary>
    struct MCLeg
    {
        int32_t Number = 0;
        int32_t Steps = 0;
        std::array<int32_t, 2> End{};

        bool operator==(const MCLeg&) const = default;
    };

    /// <summary>What became of one unit's order.</summary>
    struct MCTrip
    {
        std::shared_ptr<MCMover> Unit;
        MCVector3D Last;
        std::optional<float> ThereAt;
        bool Started = false;
        int32_t StillFrames = 0;
        int32_t Halts = 0;
        /// <summary>The leg walked, and how often it was planned again, and out at another cell of its door.</summary>
        std::optional<MCLeg> Leg;
        int32_t WaysChanged = 0;
        int32_t DoorCellsChanged = 0;
    };

    auto CellOf(const MCPathStep& step) -> std::array<int32_t, 2>
    {
        return {step.TileR * 3 + step.CellR, step.TileC * 3 + step.CellC};
    }

    /// <summary>Whether the leg walked goes through a door to another.</summary>
    auto GoesOnPast(const MCMoveOrders& orders) -> bool
    {
        const int32_t leg = orders.Path[0]->GlobalStep;
        return orders.PathType == RoutePath && leg >= 0 && leg < orders.NumGlobalSteps - 1;
    }

    /// <summary>
    /// A route's legs join: the leg walked ends at the cell the route has for it, and the one planned ahead starts beside
    /// that cell.
    /// </summary>
    void CheckLegsJoin(const MCMoveOrders& orders)
    {
        const MCMovePath& leg = *orders.Path[0];
        const MCMovePath& next = *orders.Path[1];

        if (!GoesOnPast(orders) || leg.NumStepsWhenNotPaused < 1)
        {
            return;
        }

        const std::array<int32_t, 2> out = CellOf(leg.StepList[static_cast<size_t>(leg.NumStepsWhenNotPaused - 1)]);
        const auto& door = orders.GlobalPath[static_cast<size_t>(leg.GlobalStep)].GoalCell;
        REQUIRE_EQ(out[0], door[0]);
        REQUIRE_EQ(out[1], door[1]);

        if (next.NumStepsWhenNotPaused > 0)
        {
            REQUIRE_EQ(next.GlobalStep, leg.GlobalStep + 1);
            const std::array<int32_t, 2> in = CellOf(next.StepList[0]);
            REQUIRE(std::max(std::abs(in[0] - out[0]), std::abs(in[1] - out[1])) <= 1);
        }
    }

    /// <summary>Notes the leg <paramref name="trip"/>'s unit walks, and whether it is another way than it was.</summary>
    void NoteLeg(const MCMoveOrders& orders, MCTrip& trip)
    {
        const MCMovePath& path = *orders.Path[0];

        if (path.NumStepsWhenNotPaused < 1)
        {
            return;
        }

        const MCLeg leg{path.GlobalStep, path.NumStepsWhenNotPaused,
                        CellOf(path.StepList[static_cast<size_t>(path.NumStepsWhenNotPaused - 1)])};

        if (trip.Leg.has_value() && trip.Leg->Number == leg.Number && *trip.Leg != leg)
        {
            trip.WaysChanged++;
            trip.DoorCellsChanged += GoesOnPast(orders) && trip.Leg->End != leg.End ? 1 : 0;
        }

        trip.Leg = leg;
    }

    /// <summary>The first place from <paramref name="metres"/> on along the way where a map's area begins.</summary>
    auto JustPastDoor(const MCVector3D& from, float metres) -> MCVector3D
    {
        constexpr float StepMetres = 1.0f;
        constexpr float MostMetres = 400.0f;
        const auto areaOf = [](const MCVector3D& at) -> int32_t
        {
            int32_t tileR = 0;
            int32_t tileC = 0;
            int32_t cellR = 0;
            int32_t cellC = 0;
            MCScenarioMap::WorldToMapPos(at, tileR, tileC, cellR, cellC);
            return GlobalMoveMap().CalcArea(tileR, tileC);
        };

        const int32_t area = areaOf(Along(from, metres));

        for (float on = metres; on < metres + MostMetres; on += StepMetres)
        {
            if (const MCVector3D at = Along(from, on); areaOf(at) != area && areaOf(at) >= 0)
            {
                return at;
            }
        }

        REQUIRE(false);
        return from;
    }

    /// <summary>How the lance is sent: as it is in most tests unless told.</summary>
    struct MCSend
    {
        bool Passes = true;
        bool Runs = true;
        float Metres = RunMetres;
        /// <summary>To the next area's first cell past that, each as a later unit of the selection.</summary>
        bool JustPastDoor = false;
    };

    /// <summary>The lance in a column, the slow 'Mech in front, all sent the same way until each is there.</summary>
    auto SendColumn(const MCSend& send) -> std::array<MCTrip, 3>
    {
        REQUIRE(MCTestGame::StartMission(Segment));
        GBetterPathfinding = send.Passes ? 1 : 0;
        std::array<MCTrip, 3> trips;
        const MCVector3D head = GetMoverFromPartId(SlowPart)->GetPosition();
        const MCVector3D goal = send.JustPastDoor ? JustPastDoor(head, send.Metres) : Along(head, send.Metres);

        for (size_t i = 0; i < trips.size(); i++)
        {
            trips[i].Unit = GetMoverFromPartId(std::array{SlowPart, FastPart, OtherPart}[i]);
            REQUIRE(trips[i].Unit != nullptr);
            MCTestGame::PlaceUnit(*trips[i].Unit, Along(head, -SpacingMetres * static_cast<float>(i)));
        }

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        for (MCTrip& trip : trips)
        {
            trip.Last = trip.Unit->GetPosition();
            MCTestGame::SendUnit(*trip.Unit, goal, send.Runs,
                                 send.JustPastDoor ? LaterSelected : trip.Unit->SelectionIndex);
        }

        for (int32_t frame = 0; frame < MostFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);

            for (MCTrip& trip : trips)
            {
                const MCVector3D at = trip.Unit->GetPosition();
                const bool moves = Metres(at, trip.Last) * FramesPerSecond >= StandsMetresPerSecond;
                trip.Last = at;
                const MCMoveOrders& orders = trip.Unit->GetPilot()->MoveOrders;
                CheckLegsJoin(orders);
                NoteLeg(orders, trip);

                if (trip.ThereAt.has_value())
                {
                    continue;
                }

                if (Metres(at, goal) < ThereMetres)
                {
                    trip.ThereAt = static_cast<float>(frame) / FramesPerSecond;
                }

                trip.Halts += moves && static_cast<float>(trip.StillFrames) >= HaltSeconds * FramesPerSecond ? 1 : 0;
                trip.Started = trip.Started || moves;
                trip.StillFrames = trip.Started && !moves ? trip.StillFrames + 1 : 0;
            }

            if (std::ranges::all_of(trips, [](const MCTrip& trip) { return trip.ThereAt.has_value(); }))
            {
                break;
            }
        }

        for (const MCTrip& trip : trips)
        {
            REQUIRE(trip.ThereAt.has_value());
            std::cout << std::format("  {:#x}: there in {:.1f} s, {} halts, {} ways changed, {} out elsewhere\n",
                                     trip.Unit->PartId, *trip.ThereAt, trip.Halts, trip.WaysChanged,
                                     trip.DoorCellsChanged);
        }

        return trips;
    }
}

TEST_CASE("parking spots: the last to get there has the nearest left to where it comes in, the first the furthest in")
{
    using MCParkingSpots::MCCell;
    const MCCell goal = {50, 50};
    const auto openGround = [](const MCCell&) -> bool { return true; };
    const MCParkingSpots::MCGround open{openGround, openGround};

    // Alone, and with nobody there: the goal itself.
    CHECK(MCParkingSpots::Pick(goal, {50, 56}, {}, 0, {}, open) == goal);

    // Two more coming in from the same side: of the goal and the two cells next to it, the far one.
    const std::array<MCCell, 2> after = {MCCell{50, 60}, MCCell{50, 58}};
    const std::optional<MCCell> first = MCParkingSpots::Pick(goal, {50, 56}, after, 0, {}, open);
    REQUIRE(first.has_value());
    CHECK(std::abs((*first)[0] - 50) + std::abs((*first)[1] - 50) <= 1);
    CHECK((*first)[1] <= 50);

    // Each in turn, those before it standing on theirs: three spots, the last one's on the side it comes from.
    const std::optional<MCCell> second =
        MCParkingSpots::Pick(goal, {50, 56}, std::span(after).first(1), 0, std::array<MCCell, 1>{*first}, open);
    REQUIRE(second.has_value());
    const std::optional<MCCell> third = MCParkingSpots::Pick(goal, {50, 56}, {}, 0, std::array{*first, *second}, open);
    REQUIRE(third.has_value());
    CHECK(*first != *second);
    CHECK(*second != *third);
    CHECK(*first != *third);
    CHECK((*third)[1] >= (*first)[1]);

    // Looking before one that is there sooner, a unit takes the one nearest to where it comes in, not the furthest in.
    const MCCell entry = {50, 60};
    const std::optional<MCCell> later = MCParkingSpots::Pick(goal, entry, {}, 1, {}, open);
    REQUIRE(later.has_value());
    const std::optional<MCCell> sooner =
        MCParkingSpots::Pick(goal, {50, 56}, {}, 0, std::array<MCCell, 1>{*later}, open);
    REQUIRE(sooner.has_value());
    const auto from = [&entry](const MCCell& cell) { return std::hypot(cell[0] - entry[0], cell[1] - entry[1]); };
    CHECK(from(*later) < from(*sooner));
}

TEST_CASE("parking spots: none on ground no unit stops on, behind a wall or well round those standing there")
{
    using MCParkingSpots::MCCell;
    const MCCell goal = {50, 50};
    const auto openGround = [](const MCCell&) -> bool { return true; };

    // The goal taken, a wall along column 51: the next spot is on the goal's side of it.
    const auto west = [](const MCCell& cell) -> bool { return cell[1] != 51; };
    const std::array<MCCell, 1> taken = {goal};
    const std::optional<MCCell> walled = MCParkingSpots::Pick(goal, {50, 45}, {}, 0, taken, {west, openGround});
    REQUIRE(walled.has_value());
    CHECK((*walled)[1] <= 50);

    // Ground no unit stops on is crossed, not stood on.
    const auto offRoad = [](const MCCell& cell) -> bool { return cell[0] != 50; };
    const std::optional<MCCell> beside = MCParkingSpots::Pick(goal, {50, 45}, {}, 0, taken, {openGround, offRoad});
    REQUIRE(beside.has_value());
    CHECK((*beside)[0] != 50);

    // A row of units across the way in: a spot on this side of them rather than one round them.
    std::vector<MCCell> row;

    for (int32_t r = 50 - MCParkingSpots::Reach; r <= 50 + MCParkingSpots::Reach; r++)
    {
        row.push_back({r, 50});
    }

    const std::optional<MCCell> before = MCParkingSpots::Pick(goal, {50, 55}, {}, 0, row, {openGround, openGround});
    REQUIRE(before.has_value());
    CHECK((*before)[1] > 50);

    // No room for all of them.
    const auto goalAlone = [&goal](const MCCell& cell) -> bool { return cell == goal; };
    const std::array<MCCell, 1> after = {MCCell{50, 60}};
    CHECK(!MCParkingSpots::Pick(goal, {50, 56}, after, 0, {}, {goalAlone, openGround}).has_value());
}

TEST_CASE_ISOLATED(
    "passing: faster 'Mechs sent with a slower one ahead run round it and are there first, and it no later for them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto [slow, fast, other] = SendColumn({});
    CHECK(*fast.ThereAt < *slow.ThereAt);
    CHECK(*other.ThereAt < *slow.ThereAt);
    CHECK(fast.WaysChanged + other.WaysChanged > 0);
    // Against the original's, the test after this.
    CHECK(fast.Halts + other.Halts <= 1);
    CHECK(*fast.ThereAt < OriginalFastSeconds - SoonerSeconds);
    CHECK(*other.ThereAt < OriginalOtherSeconds - SoonerSeconds);
    CHECK(*slow.ThereAt < OriginalSlowSeconds + LaterSeconds);
}

TEST_CASE_ISOLATED("passing: off, faster 'Mechs stop behind a slower one, as the original's do")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto [slow, fast, other] = SendColumn({.Passes = false});
    CHECK(fast.Halts + other.Halts > 1);
    CHECK(std::abs(*slow.ThereAt - OriginalSlowSeconds) < LaterSeconds);
    CHECK(std::abs(*fast.ThereAt - OriginalFastSeconds) < LaterSeconds);
    CHECK(std::abs(*other.ThereAt - OriginalOtherSeconds) < LaterSeconds);
}

TEST_CASE_ISOLATED("passing: a way round out at another cell of an area's door leads on to the next leg")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto [slow, fast, other] = SendColumn({.Metres = LongRunMetres});
    CHECK(fast.DoorCellsChanged + other.DoorCellsChanged > 0);
}

TEST_CASE_ISOLATED("passing: a walking group keeps its way")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    for (const MCTrip& trip : SendColumn({.Runs = false}))
    {
        CHECK_EQ(trip.WaysChanged, 0);
    }
}

TEST_CASE_ISOLATED("passing: later units of a selection sent just past an area's door get there")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // (1998's game cuts a later unit's last leg a step short, and one that short to nothing: the order went with it.)
    const auto [slow, fast, other] = SendColumn({.JustPastDoor = true});
    CHECK(*fast.ThereAt < *slow.ThereAt);
}

namespace
{
    /// <summary>Mission 1 with BETTER PATHFINDING on, some frames in: its lance.</summary>
    auto StartLance() -> std::array<std::shared_ptr<MCMover>, 3>
    {
        REQUIRE(MCTestGame::StartMission(Segment));
        GBetterPathfinding = 1;

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        return {GetMoverFromPartId(SlowPart), GetMoverFromPartId(FastPart), GetMoverFromPartId(OtherPart)};
    }
}

TEST_CASE_ISOLATED("passing: a group's routes are planned one an update, and others' ways with them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto lance = StartLance();
    const MCVector3D goal = Along(lance[0]->GetPosition(), RunMetres);

    for (const std::shared_ptr<MCMover>& unit : lance)
    {
        MCTestGame::SendUnit(*unit, goal, true, unit->SelectionIndex);
    }

    MCTestGame::RunFrame(1.0f / FramesPerSecond);

    // Behind all of them, one of the other side's.
    constexpr float Last = 0.0f;
    constexpr uint32_t PlanAgain = 0x101;
    const auto theirs = std::static_pointer_cast<MCMover>(*ClanMechList()->begin())->GetPilot();
    PathManager().Request(*theirs, -1, PlanAgain, Last, 0);
    const auto waiting = [&lance]
    {
        return std::ranges::count_if(lance, [](const std::shared_ptr<MCMover>& unit)
                                     { return unit->GetPilot()->MovePathRequest.lock() != nullptr; });
    };

    const auto waited = waiting();
    REQUIRE(waited >= 2);
    PathManager().Update();
    CHECK_EQ(waiting(), waited - 1);
    CHECK(theirs->MovePathRequest.lock() == nullptr);
}

namespace
{
    /// <summary>
    /// A 'Mech on its way to a place <paramref name="metres"/> off is sent elsewhere with the others, whose routes are
    /// planned first, as it steps on the last cell of the stretch it walks: it goes there.
    /// </summary>
    void GoesOnToNewOrder(float metres)
    {
        constexpr int32_t WalkFrames = 60;
        const auto lance = StartLance();
        const std::shared_ptr<MCMover>& unit = lance[1];
        const MCMoveOrders& orders = unit->GetPilot()->MoveOrders;
        const MCVector3D from = unit->GetPosition();
        MCTestGame::SendUnit(*unit, Along(from, metres), true, unit->SelectionIndex);

        for (int32_t frame = 0; frame < WalkFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        const MCVector3D goal = Along(from, RunMetres);

        for (const std::shared_ptr<MCMover>& one : {lance[1], lance[0], lance[2]})
        {
            MCTestGame::SendUnit(*one, goal, true, one->SelectionIndex);
        }

        MCTestGame::RunFrame(1.0f / FramesPerSecond);
        REQUIRE(unit->GetPilot()->MovePathRequest.lock() != nullptr);
        MCMovePath& path = *orders.Path[0];
        REQUIRE(path.NumStepsWhenNotPaused > 0);
        path.CurStep = path.NumStepsWhenNotPaused - 1;
        MCTestGame::PlaceUnit(*unit, path.StepList[static_cast<size_t>(path.CurStep)].Destination);

        for (int32_t frame = 0; frame < MostFrames && (frame < WalkFrames || orders.PathType != 0); frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        CHECK(Metres(unit->GetPosition(), goal) < ThereMetres);
    }
}

TEST_CASE_ISOLATED("passing: a unit at the end of its way goes on to the order it was just given")
{
    if (MCTestGame::Available())
    {
        constexpr float NearMetres = 150.0f;
        GoesOnToNewOrder(NearMetres);
    }
}

TEST_CASE_ISOLATED(
    "passing: a unit at the end of a stretch goes on to the order it was just given, not by the old one's next")
{
    if (MCTestGame::Available())
    {
        GoesOnToNewOrder(LongRunMetres);
    }
}

TEST_CASE_ISOLATED("passing: a unit sent to the cell just past a door is there once through it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMover> unit = StartLance()[1];
    const MCMoveOrders& orders = unit->GetPilot()->MoveOrders;
    const auto sendTo = [&unit](const MCVector3D& goal)
    {
        MCTestGame::SendUnit(*unit, goal, true, unit->SelectionIndex);
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
    };

    const auto areaOf = [](const MCRouteCell& cell) -> int32_t
    { return GlobalMoveMap().CalcArea(cell[0] / MapCellDim, cell[1] / MapCellDim); };

    // Where its route to a place past a door comes out of it.
    sendTo(JustPastDoor(unit->GetPosition(), RunMetres));
    REQUIRE(orders.Route.size() > 1);
    auto past = std::prev(orders.Route.end());

    while (past != orders.Route.begin() && areaOf(*past) == areaOf(*std::prev(past)))
    {
        --past;
    }

    REQUIRE(past != orders.Route.begin());
    const MCRouteCell cell = *past;
    sendTo(MapCellToWorldPos(cell[0], cell[1]));
    REQUIRE(orders.Route.back() == cell);

    // The leg through the door is the last: none is looked for from that cell to itself.
    bool last = false;

    for (int32_t frame = 0; frame < MostFrames && orders.PathType != 0; frame++)
    {
        last = orders.Path[0]->GlobalStep == orders.NumGlobalSteps - 1;
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
    }

    CHECK_EQ(static_cast<int32_t>(orders.PathType), 0);
    CHECK(last);
}

namespace
{
    /// <summary>MCMechWarrior::CalcMovePath's flag to plan the next leg, as a unit asks for one.</summary>
    constexpr uint32_t NextLeg = 1;

    /// <summary>Mission 1's faster 'Mech on a route of legs; its orders.</summary>
    auto OnARoute() -> std::shared_ptr<MCMover>
    {
        const std::shared_ptr<MCMover> unit = StartLance()[1];
        MCTestGame::SendUnit(*unit, Along(unit->GetPosition(), RunMetres), true, unit->SelectionIndex);

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        REQUIRE_EQ(static_cast<int32_t>(unit->GetPilot()->MoveOrders.PathType), RoutePath);
        return unit;
    }

    auto RunsThere(MCMover& unit, const MCVector3D& goal) -> bool
    {
        for (int32_t frame = 0; frame < MostFrames && Metres(unit.GetPosition(), goal) >= ThereMetres; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        return Metres(unit.GetPosition(), goal) < ThereMetres;
    }
}

/// <summary>OB-327. Red before: the second ask planned a leg from what an older route left past the end.</summary>
TEST_CASE_ISOLATED("route: a next leg asked for past a route's end, again and again, is none")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Asks = 200;
    const std::shared_ptr<MCMover> unit = OnARoute();
    MCMechWarrior& pilot = *unit->GetPilot();
    MCMoveOrders& orders = pilot.MoveOrders;
    orders.CurGlobalStep = static_cast<int8_t>(orders.NumGlobalSteps - 1);
    orders.GlobalPath[static_cast<size_t>(orders.NumGlobalSteps)].GoalCell[0] = 1;
    orders.GlobalPath[static_cast<size_t>(orders.NumGlobalSteps)].GoalCell[1] = 1;

    for (int32_t ask = 0; ask < Asks; ask++)
    {
        REQUIRE_EQ(pilot.CalcMovePath(unit->SelectionIndex, NextLeg, 0), 0);
        REQUIRE_EQ(static_cast<int32_t>(orders.CurGlobalStep), static_cast<int32_t>(orders.NumGlobalSteps));
    }
}

/// <summary>
/// OB-327: a route's one leg found no way, and the unit has slid out of its goal's sector as it's asked for again. Red
/// before: the game stopped.
/// </summary>
TEST_CASE_ISOLATED("route: a leg asked for again from outside its sector has the whole way planned again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMover> unit = OnARoute();
    MCMechWarrior& pilot = *unit->GetPilot();
    MCMoveOrders& orders = pilot.MoveOrders;
    const MCVector3D goal = Along(unit->GetPosition(), RunMetres);
    MCTestGame::SendUnit(*unit, goal, true, unit->SelectionIndex);

    for (int32_t frame = 0; frame < SettleFrames; frame++)
    {
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
    }

    REQUIRE(orders.NumGlobalSteps > 1);

    // As its one leg leaves it when it finds no way (MCMechWarrior::CalcMovePath).
    PathManager().Remove(pilot);
    orders.Path[0]->Clear();
    orders.Path[1]->Clear();
    orders.NumGlobalSteps = 1;
    orders.CurGlobalStep = -1;
    CHECK_EQ(pilot.CalcMovePath(unit->SelectionIndex, NextLeg, 0), 0);
    CHECK(pilot.MovePathRequest.lock() != nullptr);
    CHECK(RunsThere(*unit, goal));
}

namespace
{
    /// <summary>The nearest cell to <paramref name="at"/> that <paramref name="unit"/> can't stand on, with one beside it
    /// that it can.</summary>
    auto BlockedCellNear(MCMover& unit, const MCVector3D& at) -> MCRouteCell
    {
        constexpr int32_t MostCells = 45;
        const auto areaOf = [](int32_t row, int32_t col) -> int32_t
        { return GlobalMoveMap().CalcArea(row / MapCellDim, col / MapCellDim); };
        const auto open = [&unit](int32_t row, int32_t col) -> bool
        {
            const auto costs = MCMoveMap::TileCosts(GameMap().TileAt(row / MapCellDim, col / MapCellDim), 1,
                                                    unit.GetOverlayWeightClass(), unit.GetAlignment());
            return costs[static_cast<size_t>(row % MapCellDim * MapCellDim + col % MapCellDim)] <
                   MCMoveMap::BlockedCost;
        };

        const MCRouteCell middle = MCScenarioMap::MapCellAt(at);

        for (int32_t out = 0; out < MostCells; out++)
        {
            for (int32_t row = middle[0] - out; row <= middle[0] + out; row++)
            {
                for (int32_t col = middle[1] - out; col <= middle[1] + out; col++)
                {
                    if (std::max(std::abs(row - middle[0]), std::abs(col - middle[1])) == out &&
                        areaOf(row, col) >= 0 && !open(row, col) && areaOf(row, col + 1) == areaOf(row, col) &&
                        open(row, col + 1))
                    {
                        return {row, col};
                    }
                }
            }
        }

        REQUIRE(false);
        return middle;
    }
}

TEST_CASE_ISOLATED("passing: a group sent to a cell it can't stand on stops beside it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto lance = StartLance();
    const MCRouteCell cell = BlockedCellNear(*lance[0], Along(lance[0]->GetPosition(), RunMetres));
    const MCVector3D goal = MapCellToWorldPos(cell[0], cell[1]);

    for (const std::shared_ptr<MCMover>& unit : lance)
    {
        MCTestGame::SendUnit(*unit, goal, true, unit->SelectionIndex);
    }

    const auto onTheWay = [](const std::shared_ptr<MCMover>& unit)
    { return unit->GetPilot()->MoveOrders.PathType != 0 || MCGroupMoves::WaitsForRoute(*unit->GetPilot()); };

    for (int32_t frame = 0; frame < MostFrames && (frame < SettleFrames || std::ranges::any_of(lance, onTheWay));
         frame++)
    {
        MCTestGame::RunFrame(1.0f / FramesPerSecond);

        // Its route and its last leg end at the same cell, beside the one it was sent to.
        for (const std::shared_ptr<MCMover>& unit : lance)
        {
            if (const MCMoveOrders& orders = unit->GetPilot()->MoveOrders; !orders.Route.empty())
            {
                REQUIRE(orders.Route.back() != cell);
                REQUIRE(MCScenarioMap::MapCellAt(orders.OriginalGlobalGoal[1]) == orders.Route.back());
            }
        }
    }

    for (const std::shared_ptr<MCMover>& unit : lance)
    {
        CHECK(!onTheWay(unit));
        CHECK(Metres(unit->GetPosition(), goal) < ThereMetres);
    }
}

// Port-only (Redux HD): ground opened in the battle (ai/MCOpenedGround.h).

namespace
{
    /// <summary>A map tile's row and column.</summary>
    using MCTile = std::array<int32_t, 2>;

    /// <summary>
    /// MIS0401's place in the campaign, from 1: a road and a meadow with a belt of forest between, thinnest at three of
    /// its tiles. Round it, the walk is some 94 tiles; through those, 20.
    /// </summary>
    constexpr int32_t ForestSegment = 19;
    constexpr MCTile Road = {63, 58};
    constexpr MCTile Meadow = {47, 60};
    constexpr MCTile DownTheRoad = {78, 64};
    constexpr uint32_t ForestOverlay = 0x3e;
    constexpr std::array<MCTile, 3> Belt = {{{56, 61}, {56, 60}, {55, 59}}};
    /// <summary>The frames an order is taken and its route planned in.</summary>
    constexpr int32_t TakenFrames = 2;
    /// <summary>A walk of twice the tiles through the belt is one round it.</summary>
    constexpr size_t MostCellsThrough = 40 * 3;

    /// <summary>The player's units that can move, not one lying there to be taken over, powered down.</summary>
    auto PlayersUnits() -> std::vector<std::shared_ptr<MCMover>>
    {
        std::vector<std::shared_ptr<MCMover>> units;
        std::ranges::copy_if(
            HomeTeam()->GetRoster(), std::back_inserter(units), [](const std::shared_ptr<MCMover>& unit)
            { return unit != nullptr && unit->Status == 0 && unit->GetCommanderId() == HomeCommander()->GetId(); });
        return units;
    }

    /// <summary>The computer's first 'Mech standing.</summary>
    auto FirstFoe() -> std::shared_ptr<MCMover>
    {
        const auto& foes = ClanTeam()->GetRoster();
        const auto found = std::ranges::find_if(
            foes, [](const std::shared_ptr<MCMover>& mover)
            { return mover != nullptr && mover->Status == 0 && mover->ObjectClass == MCObjectClass::BattleMech; });
        REQUIRE(found != foes.end());
        return *found;
    }

    /// <summary>The forest between the road and the meadow burnt down where it's thinnest.</summary>
    void BurnBelt()
    {
        for (const MCTile& tile : Belt)
        {
            REQUIRE_EQ(GameMap().TileAt(tile[0], tile[1]).OverlayType(), ForestOverlay);
            MCTestGame::BringDown(tile[0], tile[1]);
        }
    }

    /// <summary>A mission's first unit of the player's, on tile <paramref name="at"/>, BETTER PATHFINDING on.</summary>
    auto StartOn(int32_t segment, const MCTile& at) -> std::shared_ptr<MCMover>
    {
        REQUIRE(MCTestGame::StartMission(segment));
        GBetterPathfinding = 1;
        const std::vector<std::shared_ptr<MCMover>> units = PlayersUnits();
        REQUIRE(!units.empty());
        MCTestGame::PlaceUnit(*units.front(), MCTestGame::TileMiddle(at[0], at[1]));

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        return units.front();
    }

    /// <summary>
    /// The route <paramref name="unit"/>, put on <paramref name="from"/>, is given to <paramref name="to"/>: each leg's
    /// area and door; none when it finds none.
    /// </summary>
    auto RouteOf(MCMover& unit, const MCTile& from, const MCTile& to, bool runs)
        -> std::vector<std::pair<int32_t, int32_t>>
    {
        MCTestGame::PlaceUnit(unit, MCTestGame::TileMiddle(from[0], from[1]));
        MCTestGame::SendUnit(unit, MCTestGame::TileMiddle(to[0], to[1]), runs, unit.SelectionIndex);
        const MCMoveOrders& orders = unit.GetPilot()->MoveOrders;

        // (A unit on its way has the route it was on until it takes the order.)
        for (int32_t frame = 0; frame < SettleFrames && (frame < TakenFrames || orders.PathType != RoutePath); frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        std::vector<std::pair<int32_t, int32_t>> legs;

        for (int32_t leg = 0; orders.PathType == RoutePath && leg < orders.NumGlobalSteps; leg++)
        {
            const MCGlobalPathStep& step = orders.GlobalPath[static_cast<size_t>(leg)];
            legs.emplace_back(step.ThruArea, step.GoalDoor);
        }

        return legs;
    }

    /// <summary>Runs frames until <paramref name="unit"/> is on a cell that's <paramref name="there"/>: the seconds it took,
    /// or none.</summary>
    auto WalkUntil(MCMover& unit, const std::function<bool(const MCRouteCell&)>& there) -> std::optional<float>
    {
        for (int32_t frame = 0; frame < MostFrames; frame++)
        {
            if (const auto [row, col] = MCTestGame::CellAt(unit.GetPosition()); there({row, col}))
            {
                const float seconds = static_cast<float>(frame) / FramesPerSecond;
                std::cout << std::format("  there in {:.1f} s\n", seconds);
                return seconds;
            }

            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        return std::nullopt;
    }

    /// <summary>Runs frames until <paramref name="unit"/> is on tile <paramref name="to"/>: the seconds it took, or none.</summary>
    auto WalkTo(MCMover& unit, const MCTile& to) -> std::optional<float>
    {
        return WalkUntil(unit, [&to](const MCRouteCell& cell)
                         { return cell[0] / MapCellDim == to[0] && cell[1] / MapCellDim == to[1]; });
    }

    /// <summary>Whether <paramref name="cells"/> go over <paramref name="tile"/>.</summary>
    auto GoesOver(std::span<const MCRouteCell> cells, const MCTile& tile) -> bool
    {
        return std::ranges::any_of(cells, [&tile](const MCRouteCell& cell)
                                   { return cell[0] / MapCellDim == tile[0] && cell[1] / MapCellDim == tile[1]; });
    }

    /// <summary>Whether <paramref name="cells"/> go by the forest <see cref="BurnBelt"/> burns.</summary>
    auto GoesByBelt(std::span<const MCRouteCell> cells) -> bool
    {
        return std::ranges::any_of(Belt, [&cells](const MCTile& tile) { return GoesOver(cells, tile); });
    }
}

TEST_CASE_ISOLATED("opened ground: forest burnt down in the battle is on a unit's way with BETTER PATHFINDING, on a "
                   "run and on a walk, "
                   "and on none of 1998's routes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMover> unit = StartOn(ForestSegment, Road);
    const std::vector<MCRouteCell>& route = unit->GetPilot()->MoveOrders.Route;
    GBetterPathfinding = 0;
    const auto original = RouteOf(*unit, Road, Meadow, true);
    REQUIRE(!original.empty());
    GBetterPathfinding = 1;
    REQUIRE(RouteOf(*unit, Road, Meadow, false) == original);
    REQUIRE(!RouteOf(*unit, Road, Meadow, true).empty());
    std::cout << std::format("  round the forest: {} cells\n", route.size());
    CHECK(route.size() > MostCellsThrough);
    BurnBelt();

    // Somewhere the forest isn't on the way to.
    GBetterPathfinding = 0;
    CHECK(RouteOf(*unit, Road, Meadow, true) == original);
    CHECK(RouteOf(*unit, Road, Meadow, false) == original);
    const auto elsewhere = RouteOf(*unit, Road, DownTheRoad, false);
    REQUIRE(!elsewhere.empty());
    GBetterPathfinding = 1;
    CHECK(RouteOf(*unit, Road, DownTheRoad, false) == elsewhere);
    CHECK(route.empty());

    for (const bool runs : {false, true})
    {
        const MCTest::Scope scope(runs ? "on a run" : "on a walk");
        CHECK(!RouteOf(*unit, Road, Meadow, runs).empty());
        CHECK_EQ(unit->GetPilot()->MoveOrders.Run != 0, runs);
        std::cout << std::format("  through it: {} cells\n", route.size());
        CHECK(!route.empty());
        CHECK(route.size() < MostCellsThrough);
        CHECK(GoesByBelt(route));
    }

    // (On its run, the last given; a walk there is the lance's, below.)
    CHECK(WalkTo(*unit, Meadow).has_value());
}

TEST_CASE_ISOLATED("opened ground: the computer's unit goes round forest burnt down in the battle, as in 1998")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartOn(ForestSegment, Road);
    MCMover& foe = *FirstFoe();
    std::array<std::vector<std::pair<int32_t, int32_t>>, 2> original;

    for (const bool runs : {false, true})
    {
        original[runs ? 1 : 0] = RouteOf(foe, Road, Meadow, runs);
        REQUIRE(!original[runs ? 1 : 0].empty());
    }

    BurnBelt();

    for (const bool runs : {false, true})
    {
        const MCTest::Scope scope(runs ? "on a run" : "on a walk");
        CHECK(RouteOf(foe, Road, Meadow, runs) == original[runs ? 1 : 0]);
        CHECK(foe.GetPilot()->MoveOrders.Route.empty());
    }
}

TEST_CASE_ISOLATED("opened ground: a unit sent to attack walks through forest burnt down in the battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr MCTile FoeAt = {43, 61};
    StartOn(ForestSegment, Road);
    const std::vector<std::shared_ptr<MCMover>> units = PlayersUnits();
    const auto armed = std::ranges::find_if(units, [](const auto& unit) { return unit->NumWeapons > 0; });
    REQUIRE(armed != units.end());
    MCMover& unit = **armed;
    MCTestGame::PlaceUnit(unit, MCTestGame::TileMiddle(Road[0], Road[1]));
    const std::shared_ptr<MCMover> foe = FirstFoe();
    MCTestGame::PlaceUnit(*foe, MCTestGame::TileMiddle(FoeAt[0], FoeAt[1]));
    BurnBelt();

    // As a click on it orders.
    MCTacticalOrder order;
    order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
    order.Target = foe;
    order.AttackParams.Type = 1;
    order.AttackParams.Method = 0;
    order.AttackParams.Range = -4;
    order.AttackParams.Pursue = 1;
    unit.HandleTacticalOrder(order, 1, 0);
    const MCMoveOrders& orders = unit.GetPilot()->MoveOrders;

    for (int32_t frame = 0; frame < SettleFrames && orders.PathType != RoutePath; frame++)
    {
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
    }

    CHECK_EQ(orders.Run, 0);
    CHECK(GoesByBelt(orders.Route));
}

TEST_CASE_ISOLATED("opened ground: a lance told to walk goes through forest burnt down in the battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // One behind another on the road, on their way there.
    constexpr std::array<MCTile, 3> Column = {{{59, 57}, {61, 57}, {63, 58}}};
    StartOn(ForestSegment, Road);
    const std::vector<std::shared_ptr<MCMover>> lance = PlayersUnits();
    REQUIRE_EQ(lance.size(), Column.size());

    for (size_t i = 0; i < lance.size(); i++)
    {
        MCTestGame::PlaceUnit(*lance[i], MCTestGame::TileMiddle(Column[i][0], Column[i][1]));
    }

    BurnBelt();
    const MCVector3D goal = MCTestGame::TileMiddle(Meadow[0], Meadow[1]);

    for (size_t i = 0; i < lance.size(); i++)
    {
        MCTestGame::SendUnit(*lance[i], goal, false, static_cast<int32_t>(i));
    }

    // (The mission's enemies may shoot one down on the way.)
    const auto down = [](const std::shared_ptr<MCMover>& unit) { return unit->IsDisabled() != 0; };
    const auto there = [&goal](const std::shared_ptr<MCMover>& unit)
    { return Metres(unit->GetPosition(), goal) < ThereMetres; };
    std::array<bool, Column.size()> through{};
    int32_t frame = 0;

    while (frame < MostFrames &&
           !std::ranges::all_of(lance, [&](const std::shared_ptr<MCMover>& unit) { return down(unit) || there(unit); }))
    {
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
        frame++;

        // (Its route goes with its order, once there or down.)
        for (size_t i = 0; i < lance.size(); i++)
        {
            through[i] = through[i] || GoesByBelt(lance[i]->GetPilot()->MoveOrders.Route);
        }
    }

    std::cout << std::format("  there in {:.1f} s\n", static_cast<float>(frame) / FramesPerSecond);
    CHECK(frame < MostFrames);
    CHECK(std::ranges::count_if(lance, there) > 1);
    CHECK(std::ranges::all_of(through, std::identity{}));
}

TEST_CASE_ISOLATED("opened ground: a unit goes round a gap in the forest that others stand in")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMover> unit = StartOn(ForestSegment, Road);
    const std::vector<MCRouteCell>& route = unit->GetPilot()->MoveOrders.Route;
    BurnBelt();
    std::vector<std::shared_ptr<MCMover>> others;
    std::ranges::copy_if(ClanTeam()->GetRoster(), std::back_inserter(others),
                         [](const std::shared_ptr<MCMover>& mover) { return mover != nullptr && mover->Status == 0; });

    // One after another in its way, as long as it still goes through.
    size_t standing = 0;

    while (!RouteOf(*unit, Road, Meadow, true).empty() && GoesByBelt(route) && standing < others.size())
    {
        const auto at =
            std::ranges::find_if(route, [](const MCRouteCell& cell) { return GoesByBelt(std::span(&cell, 1)); });
        MCMover& other = *others[standing++];
        other.GetPilot()->ClearMoveOrders();
        MCTestGame::PlaceUnit(other, MapCellToWorldPos((*at)[0], (*at)[1]));
    }

    std::cout << std::format("  round {} of {}: {} cells\n", standing, others.size(), route.size());
    CHECK(standing > 1);
    CHECK(!GoesByBelt(route));
    CHECK(route.size() > MostCellsThrough);

    // Told to wait there, they're in the way still; to go, each after the one before it, they won't be by then.
    constexpr float WaitSeconds = 30.0f;

    for (const MCTacticalOrderCode told : {MCTacticalOrderCode::Wait, MCTacticalOrderCode::MoveToPoint})
    {
        for (size_t other = 0; other < standing; other++)
        {
            MCTacticalOrder& order = others[other]->GetPilot()->CurTacOrder;
            order.Code = told;
            order.DelayedTime = ScenarioTime + WaitSeconds;
        }

        CHECK(!RouteOf(*unit, Road, Meadow, true).empty());
        CHECK_EQ(GoesByBelt(route), told == MCTacticalOrderCode::MoveToPoint);
    }
}

TEST_CASE_ISOLATED(
    "opened ground: a later unit of a selection walks to a place a step past forest burnt down in the battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCMover> unit = StartOn(ForestSegment, DownTheRoad);
    BurnBelt();
    REQUIRE(!RouteOf(*unit, DownTheRoad, Meadow, false).empty());
    const std::vector<MCRouteCell> route = unit->GetPilot()->MoveOrders.Route;
    const auto burnt =
        std::ranges::find_last_if(route, [](const MCRouteCell& cell) { return GoesByBelt(std::span(&cell, 1)); });
    constexpr ptrdiff_t StepPast = 2;
    REQUIRE(std::ssize(burnt) > StepPast);
    const MCRouteCell goal = *std::next(burnt.begin(), StepPast);

    // From as near as is still a route of legs.
    const auto from =
        std::ranges::find_last_if(route, [&goal](const MCRouteCell& cell)
                                  { return cell[0] / MapCellDim - goal[0] / MapCellDim > SimpleMovePathRange; });
    REQUIRE(!from.empty());
    MCTestGame::PlaceUnit(*unit, MapCellToWorldPos(from.front()[0], from.front()[1]));
    MCTestGame::SendUnit(*unit, MapCellToWorldPos(goal[0], goal[1]), false, LaterSelected);
    CHECK(WalkUntil(*unit, [&goal](const MCRouteCell& cell)
                    { return std::max(std::abs(cell[0] - goal[0]), std::abs(cell[1] - goal[1])) <= 1; })
              .has_value());
}

TEST_CASE_ISOLATED("opened ground: a unit is sent onto forest burnt down in the battle from far off, and off it again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr MCTile FarMeadow = {43, 61};
    const std::shared_ptr<MCMover> unit = StartOn(ForestSegment, FarMeadow);

    BurnBelt();

    const std::vector<MCRouteCell>& route = unit->GetPilot()->MoveOrders.Route;
    CHECK(!RouteOf(*unit, FarMeadow, Belt.front(), true).empty());
    CHECK(GoesOver(route, Belt.front()));
    CHECK(WalkTo(*unit, Belt.front()).has_value());
    CHECK(!RouteOf(*unit, Belt.front(), FarMeadow, true).empty());
    CHECK(WalkTo(*unit, FarMeadow).has_value());
}

TEST_CASE_ISOLATED("opened ground: a place walled in all round is reached once a wall is knocked down in the battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // MIS0403's place in the campaign, from 1: ground a few tiles across that no route comes to, behind this wall.
    constexpr int32_t WalledSegment = 21;
    constexpr MCTile Wall = {115, 104};
    constexpr MCTile Outside = {104, 101};
    constexpr MCTile Inside = {116, 106};
    const std::shared_ptr<MCMover> unit = StartOn(WalledSegment, Outside);
    REQUIRE(RouteOf(*unit, Outside, Inside, true).empty());
    MCTestGame::BringDown(Wall[0], Wall[1]);

    // (Its rubble is walked over once its fire is out, and a place found to have no way to it is looked for again a second
    // later.)
    for (int32_t frame = 0; frame < MostFrames && (frame <= static_cast<int32_t>(FramesPerSecond) ||
                                                   GameMap().TileAt(Wall[0], Wall[1]).BlockedCells() != 0);
         frame++)
    {
        MCTestGame::RunFrame(1.0f / FramesPerSecond);
    }

    CHECK(!RouteOf(*unit, Outside, Inside, true).empty());
    CHECK(GoesOver(unit->GetPilot()->MoveOrders.Route, Wall));

    // With units all over the only way in, it's sent there still, to wait for them.
    const std::vector<std::shared_ptr<MCMover>> others = PlayersUnits();
    REQUIRE(others.size() > static_cast<size_t>(MapCellDim));

    for (int32_t cell = 0; cell < MapCellDim; cell++)
    {
        MCMover& other = *others[static_cast<size_t>(cell) + 1];
        other.GetPilot()->ClearMoveOrders();
        MCTestGame::PlaceUnit(other, MapCellToWorldPos(Wall[0] * MapCellDim + cell, Wall[1] * MapCellDim + cell));
    }

    CHECK(!RouteOf(*unit, Outside, Inside, true).empty());
    CHECK(GoesOver(unit->GetPilot()->MoveOrders.Route, Wall));

    for (size_t other = 1; other < others.size(); other++)
    {
        MCTestGame::PlaceUnit(*others[other],
                              MCTestGame::TileMiddle(Outside[0], Outside[1] + static_cast<int32_t>(other)));
    }

    CHECK(WalkTo(*unit, Inside).has_value());
}
