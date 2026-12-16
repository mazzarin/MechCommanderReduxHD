#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCTacticalOrder.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCPassing.h"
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

    void Order(MCMover& unit, const MCVector3D& goal, bool runs)
    {
        MCTacticalOrder order;
        const MCWayPathPoint way{goal, runs};
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.InitWayPath(std::span(&way, 1));
        order.MoveParams.WayPath.Mode[0] = runs ? 1 : 0;
        order.MoveParams.Wait = 0;
        order.SelectionIndex = unit.SelectionIndex;
        unit.HandleTacticalOrder(order, 1, 0);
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

    /// <summary>The lance in a column, the slow 'Mech in front, all sent the same way until each is there.</summary>
    auto SendColumn(bool passes, bool runs = true, float metres = RunMetres) -> std::array<MCTrip, 3>
    {
        REQUIRE(MCTestGame::StartMission(Segment));
        GPassSlower = passes ? 1 : 0;
        std::array<MCTrip, 3> trips;
        const MCVector3D head = GetMoverFromPartId(SlowPart)->GetPosition();
        const MCVector3D goal = Along(head, metres);

        for (size_t i = 0; i < trips.size(); i++)
        {
            trips[i].Unit = GetMoverFromPartId(std::array{SlowPart, FastPart, OtherPart}[i]);
            REQUIRE(trips[i].Unit != nullptr);
            MCVector3D place = Along(head, -SpacingMetres * static_cast<float>(i));
            trips[i].Unit->SetPosition(place);
        }

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(1.0f / FramesPerSecond);
        }

        for (MCTrip& trip : trips)
        {
            trip.Last = trip.Unit->GetPosition();
            Order(*trip.Unit, goal, runs);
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

TEST_CASE_ISOLATED(
    "passing: faster 'Mechs sent with a slower one ahead run round it without a stop and are there first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto [slow, fast, other] = SendColumn(true);
    CHECK_EQ(fast.Halts, 0);
    CHECK_EQ(other.Halts, 0);
    CHECK(*fast.ThereAt < *slow.ThereAt);
    CHECK(*other.ThereAt < *slow.ThereAt);
    CHECK(fast.WaysChanged + other.WaysChanged > 0);
}

TEST_CASE_ISOLATED("passing: off, faster 'Mechs stop behind a slower one, as the original's do")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto [slow, fast, other] = SendColumn(false);
    CHECK(fast.Halts + other.Halts > 0);
}

TEST_CASE_ISOLATED("passing: a way round out at another cell of an area's door leads on to the next leg")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const auto [slow, fast, other] = SendColumn(true, true, LongRunMetres);
    CHECK(fast.DoorCellsChanged + other.DoorCellsChanged > 0);
}

TEST_CASE_ISOLATED("passing: a walking group keeps its way")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    for (const MCTrip& trip : SendColumn(true, false))
    {
        CHECK_EQ(trip.WaysChanged, 0);
    }
}
