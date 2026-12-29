#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCRefit.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCTacticalOrder.h"
#include "appear/MCAppearanceTypeList.h"
#include "camera/MCCamera.h"
#include "engine/MCByteFlag.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCBuildingMarines.h"
#include "object/MCExplosionType.h"
#include "object/MCGroundVehicleType.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMechControlData.h"
#include "object/MCMover.h"
#include "object/MCMoverGameSystem.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCObjectTypeManager.h"
#include "object/MCMechWarrior.h"
#include "object/MCForces.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCSpriteManager.h"
#include "sprite/MCSpriteTree.h"
#include "sprite/MCVfxAppearanceType.h"
#include "sprite/MCShape.h"
#include "sound/MCRadio.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxClip.h"

using MCTestGame::CellAt;
using MCTestGame::CellPassable;

namespace
{
    /// <summary>What one mover did in the cells it entered.</summary>
    struct MoverTrack
    {
        /// <summary>The cell it stood on last frame.</summary>
        std::pair<int32_t, int32_t> cell{-1, -1};
        /// <summary>Blocked cells entered in a row (a passable cell resets it).</summary>
        int32_t run = 0;
        /// <summary>The longest such run.</summary>
        int32_t longestRun = 0;
        /// <summary>Every blocked cell entered.</summary>
        int32_t blockedCells = 0;
        /// <summary>Its withdraw flag last frame.</summary>
        bool withdrawing = false;
        /// <summary>The last frames.</summary>
        std::deque<std::string> trace;
        /// <summary>The frames up to the end of the longest run.</summary>
        std::vector<std::string> longestTrace;
    };

    /// <summary>One frame of a mover, for the trace.</summary>
    std::string DescribeMover(MCMover& mover, std::pair<int32_t, int32_t> cell)
    {
        const MCVector3D position = mover.GetPosition();
        std::string line =
            std::format("    t={:.2f} pos ({:.1f},{:.1f}) cell ({},{}) p{}", ScenarioTime, position.X, position.Y,
                        cell.first, cell.second, CellPassable(cell.first, cell.second) ? 1 : 0);

        if (mover.ObjectClass == MCObjectClass::BattleMech)
        {
            auto& actor = static_cast<MCMechActor&>(*mover.Appearance);
            line += std::format(" gesture {}/{} goal {} legs {}", actor.CurrentGesture, actor.CurrentStateGesture,
                                actor.GestureGoal, static_cast<int32_t>(static_cast<MCBattleMech&>(mover).LegStatus));
        }

        std::shared_ptr<MCMechWarrior> pilot = mover.GetPilot();

        if (pilot == nullptr)
        {
            return line;
        }

        const MCMovePath& path = pilot->GetMovePath();
        const int32_t numSteps = path.NumStepsWhenNotPaused;
        const int32_t curStep = path.CurStep;

        if (curStep >= 0 && curStep < numSteps)
        {
            const MCPathStep& step = path.StepList[curStep];
            const int32_t stepRow = step.TileR * 3 + step.CellR;
            const int32_t stepCol = step.TileC * 3 + step.CellC;
            line += std::format(" step {}/{} -> ({},{}) p{} dest ({:.1f},{:.1f}) dir {} facing {:.1f}", curStep,
                                numSteps, stepRow, stepCol, CellPassable(stepRow, stepCol) ? 1 : 0, step.Destination.X,
                                step.Destination.Y, static_cast<int8_t>(step.Direction),
                                mover.RelFacingTo(step.Destination, -1));
        }
        else
        {
            line += std::format(" step {}/{}", curStep, numSteps);
        }

        // MechAIControl::update only moves a mech whose pilot can (not disabled, wounds under 6, status 0..2 or 4).
        line += std::format(" pilot wounds {:.1f} status {} disabled {} awake {}", pilot->Wounds, pilot->Status,
                            mover.IsDisabled(), mover.GetAwake());
        line += std::format(
            " order {} pathType {} withdraw {} moveState {}/{}", static_cast<int32_t>(pilot->CurTacOrder.Code),
            static_cast<int32_t>(pilot->MoveOrders.PathType), mover.Withdrawing,
            std::to_underlying(pilot->MoveOrders.MoveState), std::to_underlying(pilot->MoveOrders.MoveStateGoal));

        if (mover.ObjectClass == MCObjectClass::BattleMech)
        {
            auto& controlData = static_cast<MCMechControlData&>(*mover.Control->ControlData);
            line += std::format(" rotate {} throttle {} pivot {}", static_cast<int32_t>(controlData.Rotate),
                                static_cast<int32_t>(controlData.Throttle), controlData.Pivot);
            // updateMovement's early exits.
            line += std::format(" numSteps {} check {} engineBlow {:.1f} flags {}{}{} captured {} jump {}",
                                path.NumSteps, mover.PilotingCheckPending, mover.EngineBlowTime, mover.DisableThisFrame,
                                mover.ShutDownThisFrame, mover.StartUpThisFrame, mover.IsCaptured(),
                                static_cast<MCBattleMech&>(mover).InJump);
        }

        return line;
    }
}

/// <summary>
/// The bug report: the lance fights mission 1's Uller (part 896); badly hurt, it walked off through forest and water
/// and off the map. With the test's dice its pilot is wounded to 4 mid-stride; the port stopped driving a mech at 3.5
/// wounds (the original's 6.0 misread), so the mech walked on in a straight line. Movers move only along passable
/// cells, so none, the Uller or anyone else, may cross blocked cells. Cutting a corner between two diagonal cells can
/// graze one blocked cell, so a run of one is allowed; two blocked cells in a row is walking through. The camera
/// follows the Uller, as the player did. Before the battle, every mech starts on a passable cell (the game itself puts
/// nothing on forest or water; vehicles may be parked in a building's cells).
/// </summary>
TEST_CASE_ISOLATED("game: mission 1's battle keeps every mover on passable cells")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
    {
        std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

        if (mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech)
        {
            MCTest::Scope scope(std::format("start of part {}", partId));
            const auto [row, col] = CellAt(mover->GetPosition());
            CHECK(CellPassable(row, col));
        }
    }

    for (int32_t partId = 0x200; partId < 0x203; partId++)
    {
        REQUIRE(GetMoverFromPartId(partId) != nullptr);
    }

    // The player's attack command, as the interface sends it (icallbk.cpp: attack, any range, pursue).
    std::shared_ptr<MCMover> uller = MCTestGame::OrderMissionOneAttack();
    REQUIRE(uller != nullptr);
    REQUIRE(uller->ObjectClass == MCObjectClass::BattleMech);
    REQUIRE_EQ(uller->GetAlignment(), -1);

    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr int32_t MaxFrames = 15 * 60 * 10;
    // After the Uller is gone, the rest of the battle runs on for this long.
    constexpr int32_t AfterFrames = 15 * 120;
    std::map<int32_t, MoverTrack> tracks;
    int32_t framesLeft = MaxFrames;
    bool ullerGone = false;
    // A mover walking through blocked cells soon walks off the map, which the game doesn't survive; the battle stops
    // at the first one.
    bool walkingThrough = false;

    while (framesLeft-- > 0 && !walkingThrough)
    {
        if (!ullerGone && (uller->IsDestroyed() != 0 || uller->GetPilot()->Status == 2))
        {
            ullerGone = true;
            const MCVector3D position = uller->GetPosition();
            std::cout << "  t=" << ScenarioTime << " the Uller is gone at (" << position.X << "," << position.Y
                      << "), damage " << uller->TotalDamageTaken << ", destroyed " << uller->IsDestroyed()
                      << ", withdraw " << uller->Withdrawing << "\n";
            framesLeft = std::min(framesLeft, AfterFrames);
        }

        if (!ullerGone)
        {
            Eye()->SetPosition(uller->GetPosition());
        }

        MCTestGame::RunFrame(FrameSeconds);

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover == nullptr || mover->IsDestroyed() != 0)
            {
                continue;
            }

            MoverTrack& track = tracks[partId];
            const auto cell = CellAt(mover->GetPosition());

            if (mover->Withdrawing != track.withdrawing)
            {
                track.withdrawing = mover->Withdrawing;
                std::cout << "  t=" << ScenarioTime << " part " << partId << " withdraw " << track.withdrawing
                          << ", damage " << mover->TotalDamageTaken << "\n";
            }

            track.trace.push_back(DescribeMover(*mover, cell));

            if (track.trace.size() > 150)
            {
                track.trace.pop_front();
            }

            if (cell == track.cell)
            {
                continue;
            }

            const bool first = track.cell.first < 0;
            track.cell = cell;

            if (first || CellPassable(cell.first, cell.second))
            {
                track.run = 0;
                continue;
            }

            track.blockedCells++;
            track.run++;

            // The frames into the first walk through: up to its second blocked cell.
            if (track.run == 2 && track.longestRun < 2)
            {
                track.longestTrace.assign(track.trace.begin(), track.trace.end());
            }

            if (track.run == 4 && track.longestRun < 4)
            {
                walkingThrough = true;
                std::cout << "  part " << partId << " is walking through blocked cells:\n";

                for (const std::string& line : track.longestTrace)
                {
                    std::cout << line << "\n";
                }

                for (size_t i = track.trace.size() >= 20 ? track.trace.size() - 20 : 0; i < track.trace.size(); i++)
                {
                    std::cout << track.trace[i] << "\n";
                }

                std::cout << std::flush;
            }

            track.longestRun = std::max(track.longestRun, track.run);
        }
    }

    for (const auto& [partId, track] : tracks)
    {
        if (track.blockedCells == 0)
        {
            continue;
        }

        std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
        std::cout << "  part " << partId << " (class " << static_cast<int32_t>(mover->ObjectClass) << ", type "
                  << mover->GetObjectType()->ObjTypeNum << ") entered " << track.blockedCells
                  << " blocked cells, longest run " << track.longestRun << "\n";
        MCTest::Scope scope("part " + std::to_string(partId));
        CHECK(track.longestRun < 2);
    }
}

/// <summary>
/// A pilot is alive and at the controls until 6 wounds (MechWarrior::injure disables the mech at 6; the controls drive
/// it while the pilot has fewer). So a mech whose pilot takes 4 wounds mid-walk still follows its path: it gets to the
/// goal, stops there, and crosses no blocked cells. One of the player's mechs (part 512) walks 600 units, as ordered.
/// </summary>
TEST_CASE_ISOLATED("game: a mech whose pilot is wounded but alive keeps following its path")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x200);
    REQUIRE(mover != nullptr);
    REQUIRE(mover->ObjectClass == MCObjectClass::BattleMech);
    REQUIRE(mover->IsDestroyed() == 0);
    std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
    REQUIRE(pilot->Wounds < 4.0f);

    // A goal 600 units away on a passable cell.
    const MCVector3D start = mover->GetPosition();
    MCVector3D goal = start;
    bool found = false;

    for (int32_t degrees = 0; degrees < 360 && !found; degrees += 15)
    {
        const double radians = degrees * 3.14159265358979 / 180.0;
        goal = MCVector3D(start.X + static_cast<float>(600.0 * std::cos(radians)),
                          start.Y + static_cast<float>(600.0 * std::sin(radians)), start.Z);
        const auto [row, col] = CellAt(goal);
        found = CellPassable(row, col);
    }

    REQUIRE(found);
    pilot->OrderMoveToPoint(0, 1, MCOrderOrigin::Player, goal, -1, 0);

    constexpr float FrameSeconds = 1.0f / 15.0f;

    // Three seconds in, it is walking; then the hit.
    for (int32_t frame = 0; frame < 45; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    REQUIRE_EQ(pilot->Injure(4.0f - pilot->Wounds, 0), 0);
    CHECK_EQ(pilot->Wounds, 4.0f);
    CHECK_EQ(pilot->Status, 0);

    std::pair<int32_t, int32_t> lastCell = CellAt(mover->GetPosition());
    int32_t run = 0;
    int32_t longestRun = 0;
    bool arrived = false;

    for (int32_t frame = 0; frame < 15 * 90 && !arrived; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
        const auto cell = CellAt(mover->GetPosition());

        if (cell != lastCell)
        {
            lastCell = cell;
            run = CellPassable(cell.first, cell.second) ? 0 : run + 1;
            longestRun = std::max(longestRun, run);
        }

        // Within a cell of the goal (world units, on the ground).
        const MCVector3D at = mover->GetPosition();
        arrived = std::hypot(at.X - goal.X, at.Y - goal.Y) < 64.0f;
    }

    // And stops there: five seconds on, it hasn't walked past.
    for (int32_t frame = 0; frame < 15 * 5 && arrived; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    const MCVector3D position = mover->GetPosition();
    std::cout << "  from (" << start.X << "," << start.Y << ") to (" << goal.X << "," << goal.Y << "), ended at ("
              << position.X << "," << position.Y << ") at t=" << ScenarioTime << "\n";
    CHECK(arrived);
    CHECK(std::hypot(position.X - goal.X, position.Y - goal.Y) < 64.0f);
    CHECK(longestRun < 2);
}

/// <summary>
/// OB-272 (fixed): a long move goes area by area through the doors between, and planning each leg makes its door the
/// pilot's move goal. A path found paused on the way with nothing to wait for (by a pivot, a mine, a group's wait that
/// ended) was planned again to that door alone, which became the order's point, so the order ended at the door. One of
/// mission 1's mechs (part 512) is sent three legs or more across the map and its path paused on its first leg: planned
/// again, its order still holds the point ordered, and the mech gets there.
/// </summary>
TEST_CASE_ISOLATED("game: a long move paused on its way is planned again to the point ordered, not its door (OB-272)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x200);
    REQUIRE(mover != nullptr);
    std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
    MCMoveOrders& moves = pilot->MoveOrders;

    // A goal on a passable cell whose door path from the mech has three legs or more.
    constexpr int32_t MinLegs = 3;
    constexpr std::array<double, 4> GoalDistances = {3000.0, 2500.0, 2000.0, 1500.0};
    const MCVector3D start = mover->GetPosition();
    std::array<MCGlobalPathStep, MCGlobalMap::MaxPathSteps> doors{};
    MCVector3D goal = start;
    bool found = false;

    for (size_t i = 0; i < GoalDistances.size() && !found; i++)
    {
        for (int32_t degrees = 0; degrees < 360 && !found; degrees += 15)
        {
            const double radians = static_cast<double>(degrees) * std::numbers::pi / 180.0;
            goal = MCVector3D(start.X + static_cast<float>(GoalDistances[i] * std::cos(radians)),
                              start.Y + static_cast<float>(GoalDistances[i] * std::sin(radians)), start.Z);
            const auto [row, col] = CellAt(goal);
            found = CellPassable(row, col) && GlobalMoveMap().CalcPath(start, goal, doors) >= MinLegs;
        }
    }

    REQUIRE(found);

    // The player's move order, as the interface gives it.
    MCTacticalOrder order;
    order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
    const MCWayPathPoint point{goal, false};
    order.InitWayPath(std::span(&point, 1));
    order.MoveParams.Wait = 0;
    mover->HandleTacticalOrder(order, 1, 0);

    constexpr float FrameSeconds = 1.0f / 15.0f;
    // Within a cell of a point (world units, on the ground).
    constexpr double CellReach = 64.0;
    const auto apart = [](const MCVector3D& a, const MCVector3D& b) { return std::hypot(a.X - b.X, a.Y - b.Y); };

    // On its way along the first leg, the next planned, with nothing to wait for (no yield, no group's point, no plan
    // asked for).
    const auto walking = [&]
    {
        return moves.PathType == 2 && moves.Path[0]->NumSteps > 0 && moves.Path[1]->NumStepsWhenNotPaused > 0 &&
               moves.YieldTime <= -1.0f && moves.WaitForPointTime <= -1.0f && pilot->MovePathRequest.lock() == nullptr;
    };

    for (int32_t frame = 0; frame < 15 * 10 && (frame < 30 || !walking()); frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    REQUIRE(walking());
    const int32_t legs = moves.NumGlobalSteps;
    REQUIRE(moves.Path[0]->GlobalStep < legs - 1);
    // Its move goal is the leg's door, as in the original.
    CHECK(apart(moves.GoalLocation, goal) > CellReach);

    // Paused as each frame starts, as a pivot or a group's wait leaves it, until the movement tree's next update finds it
    // so and asks for a plan, served the frame after.
    bool asked = false;
    bool planned = false;

    for (int32_t frame = 0; frame < 15 * 10 && !planned; frame++)
    {
        if (!asked)
        {
            pilot->PausePath();
        }

        MCTestGame::RunFrame(FrameSeconds);
        const bool waiting = pilot->MovePathRequest.lock() != nullptr;
        planned = asked && !waiting;
        asked = asked || waiting;
    }

    REQUIRE(planned);
    CHECK(pilot->CurTacOrder.Code == MCTacticalOrderCode::MoveToPoint);
    CHECK(apart(pilot->CurTacOrder.GetWayPoint(0), goal) < CellReach);
    const float plannedAt = ScenarioTime;
    bool arrived = false;

    for (int32_t frame = 0; frame < 15 * 300 && !arrived; frame++)
    {
        MCTestGame::RunFrame(FrameSeconds);
        arrived = apart(mover->GetPosition(), goal) < CellReach;
    }

    const MCVector3D position = mover->GetPosition();
    std::cout << std::format(
        "  from ({:.0f},{:.0f}) to ({:.0f},{:.0f}), {} legs; planned again at {:.1f} s, at ({:.0f},{:.0f}) "
        "at {:.1f} s\n",
        start.X, start.Y, goal.X, goal.Y, legs, plannedAt, position.X, position.Y, ScenarioTime);
    CHECK(arrived);
}

/// <summary>
/// The stand, walk and run shapes a mission preloads for the player's mechs are the large (90-pixel) art the view
/// draws. (The preload once took the small art, which then stood in for the large shapes in the mech's cache, so
/// those gestures drew at half size, as the Raven did on mission 3.)
/// </summary>
TEST_CASE_ISOLATED("game: mission 3's mechs preload full-size part shapes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(3));
    // The shape list's part ranges: legs, torso, right arm, left arm (in the part PAKs' order).
    constexpr std::array<uint32_t, 5> partStarts = {PartShapeStart[0], PartShapeStart[1], PartShapeStart[2],
                                                    PartShapeStart[3], TreeShapeCount};
    std::set<std::shared_ptr<MCSpriteTree>> trees;

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
    {
        std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

        if (mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech)
        {
            trees.insert(static_cast<MCMechActor*>(mover->Appearance.get())->MechTree);
        }
    }

    REQUIRE(!trees.empty());
    int32_t shapes = 0;

    for (const std::shared_ptr<MCSpriteTree>& tree : trees)
    {
        // Preload again into an empty cache (the shapes stay in the sprite manager, ownerless, as on a tree's end).
        for (std::weak_ptr<MCShape>& slot : tree->ShapeList)
        {
            if (const std::shared_ptr<MCShape> shape = slot.lock())
            {
                shape->Owner.reset();
            }

            slot.reset();
        }

        tree->GesturesPreloaded = false;
        tree->PreloadGestures();

        // Frame 0's bounds (XMin, YMin, XMax, YMax) tell the two sizes apart. Taken before loading anything else,
        // which may push preloaded shapes out of the cache.
        struct Preloaded
        {
            int32_t part;
            uint32_t packet;
            std::array<uint8_t, 16> bounds;
        };

        std::vector<Preloaded> preloaded;

        for (int32_t part = 0; part < 4; part++)
        {
            for (uint32_t i = partStarts[part]; i < partStarts[part + 1]; i++)
            {
                if (const std::shared_ptr<MCShape> shape = tree->ShapeList[i].lock())
                {
                    Preloaded entry{part, i - partStarts[part], {}};
                    std::memcpy(entry.bounds.data(), MCVfxShape(shape->FrameList(), 0).subspan(8, 16).data(), 16);
                    preloaded.push_back(entry);
                }
            }
        }

        for (const Preloaded& entry : preloaded)
        {
            MCTest::Scope scope(std::format("leg file {}, part {}, packet {}", tree->FileNumbers[MCMechPart::Legs],
                                            entry.part, entry.packet));
            const auto part = static_cast<MCMechPart>(entry.part);
            const std::shared_ptr<MCShape> large =
                SpriteManager()->GetMechShapeData(tree->FileNumbers[part], entry.packet, part, Turn, {}, true);
            REQUIRE(large != nullptr);
            CHECK(std::memcmp(entry.bounds.data(), MCVfxShape(large->FrameList(), 0).subspan(8, 16).data(), 16) == 0);
            shapes++;
        }
    }

    std::cout << std::format("  {} mech types, {} preloaded part shapes\n", trees.size(), shapes);
    CHECK(shapes > 0);
}

namespace
{
    /// <summary>Every mech of the mission's parts (those parked too), with its actor.</summary>
    std::vector<std::pair<std::shared_ptr<MCMover>, std::shared_ptr<MCMechActor>>> MissionMechs()
    {
        std::vector<std::pair<std::shared_ptr<MCMover>, std::shared_ptr<MCMechActor>>> mechs;

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

            if (mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech)
            {
                mechs.emplace_back(mover, std::static_pointer_cast<MCMechActor>(mover->Appearance));
            }
        }

        return mechs;
    }

    /// <summary>Whether <paramref name="together"/> is the shape <paramref name="alone"/> is: its table, tied to the same HD frames.</summary>
    bool SameShape(const std::shared_ptr<MCShape>& together, const std::shared_ptr<MCShape>& alone)
    {
        return together != nullptr && alone != nullptr &&
               std::ranges::equal(together->FrameList(), alone->FrameList()) && together->HdFolder == alone->HdFolder;
    }
}

/// <summary>
/// Port-only (SPEC-first-use.md: the original's packets at the load): shapes read together (a mech's packets from its
/// parts' PAKs, an explosion's from the sprite PAK) are the shapes read one at a time, tied to the same HD frames.
/// </summary>
TEST_CASE_ISOLATED("game: the original's shapes read together are those read one at a time")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    MCSpriteManager& sprites = *SpriteManager();
    const auto mechs = MissionMechs();
    REQUIRE(!mechs.empty());
    const MCSpriteTree& tree = *mechs.front().second->MechTree;
    std::vector<MCShapeWanted> mechWanted;

    for (const MCGesturePacket& where : tree.PreloadPackets())
    {
        mechWanted.push_back(MCShapeWanted{tree.FileNumbers[where.FilePart], where.Packet, where.FilePart, {}});
    }

    const MCShapesLoaded mechShapes = sprites.GetMechShapesData(mechWanted, Turn, true);
    REQUIRE_EQ(mechShapes.Shapes.size(), mechWanted.size());
    CHECK(mechShapes.Reads < mechWanted.size() / 4);

    for (size_t i = 0; i < mechWanted.size(); ++i)
    {
        const MCShapeWanted& wanted = mechWanted[i];
        MCTest::Scope scope(std::format("part {}, packet {}", std::to_underlying(wanted.Part), wanted.Packet));
        CHECK(SameShape(mechShapes.Shapes[i],
                        sprites.GetMechShapeData(wanted.FileNum, wanted.Packet, wanted.Part, Turn, {}, true)));
    }

    // An explosion's every packet.
    const std::span<const std::shared_ptr<MCObjectType>> types = ObjectTypeManager().Types();
    const auto explosion =
        std::ranges::find_if(types, [](const std::shared_ptr<MCObjectType>& type)
                             { return dynamic_cast<const MCExplosionType*>(type.get()) != nullptr; });
    REQUIRE(explosion != types.end());
    const std::span<const std::shared_ptr<MCAppearanceType>> listed = AppearanceTypeList().Types();
    const auto appearance = std::ranges::find(listed, (*explosion)->AppearName, &MCAppearanceType::AppearanceNum);
    REQUIRE(appearance != listed.end());
    const auto& vfx = static_cast<const MCVfxAppearanceType&>(**appearance);
    std::vector<MCShapeWanted> shapeWanted;

    // The appearance's PAK is the sprite PAK's packet its number's low 24 bits name (MCAppearanceType::ShapeFileNum).
    const uint32_t shapeFile = vfx.AppearanceNum & 0xffffff;

    for (uint32_t packet = 0; packet < vfx.ShapeList.size(); ++packet)
    {
        shapeWanted.push_back(MCShapeWanted{.FileNum = shapeFile, .Packet = packet});
    }

    const MCShapesLoaded shapes = sprites.GetShapesData(shapeWanted, Turn);
    REQUIRE(!shapeWanted.empty());

    for (size_t i = 0; i < shapeWanted.size(); ++i)
    {
        MCTest::Scope scope(std::format("packet {}", shapeWanted[i].Packet));
        const std::shared_ptr<MCShape> alone = sprites.GetShapeData(shapeFile, shapeWanted[i].Packet, Turn, {});
        CHECK((shapes.Shapes[i] == nullptr && alone == nullptr) || SameShape(shapes.Shapes[i], alone));
    }

    std::cout << std::format("  {} mech shapes in {} reads, {} of an explosion's in {}\n", mechWanted.size(),
                             mechShapes.Reads, shapeWanted.size(), shapes.Reads);
}

/// <summary>
/// Port-only (SPEC-first-use.md: the original's packets at the load): a mission's load reads every side's mechs' stand,
/// walk and run at every stored facing and each mech's packets drawn now (the parked parts' too), so that no mech's
/// shape is read at its first draw: none is read one at a time by the load or the mission's first frames.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's load reads every side's mechs' shapes, none read at their first draws")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    std::set<int32_t> sides;
    std::set<std::shared_ptr<MCSpriteTree>> trees;

    for (const auto& [mover, actor] : MissionMechs())
    {
        sides.insert(mover->Alignment);
        trees.insert(actor->MechTree);

        for (const MCGesturePacket& where : actor->DrawnPackets())
        {
            MCTest::Scope scope(std::format("part {}, packet {}", mover->PartId, where.Packet));
            CHECK(!actor->MechTree->ShapeList[where.ListIndex].expired());
        }
    }

    for (const std::shared_ptr<MCSpriteTree>& tree : trees)
    {
        CHECK(tree->GesturesPreloaded);

        for (const MCGesturePacket& where : tree->PreloadPackets())
        {
            MCTest::Scope scope(std::format("{}, packet {}", tree->Name, where.ListIndex));
            CHECK(!tree->ShapeList[where.ListIndex].expired());
        }
    }

    CHECK(sides.size() >= 2);
    CHECK_EQ(SpriteManager()->ShapesReadAlone().Mechs, 0u);
    std::cout << std::format("  {} mech types, {} sides; {} other shapes read alone\n", trees.size(), sides.size(),
                             SpriteManager()->ShapesReadAlone().Others);
}

/// <summary>
/// Port-only (SPEC-first-use.md: the original's packets at the load): a mission's load holds what its types can make in
/// play, each type's wreck and explosion and theirs, kept for the mission with every shape of their appearances, so
/// that the explosions' shapes outlast MeasureExplosions and none is read as it's first made.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's load keeps the wrecks and explosions its types can make, with their shapes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    MCObjectTypeManager& manager = ObjectTypeManager();
    size_t wrecks = 0;
    size_t explosions = 0;
    size_t shapes = 0;

    for (const std::shared_ptr<MCObjectType>& type : manager.Types())
    {
        for (const int32_t made : {type->DestroyedObject, type->ExplosionObject})
        {
            if (made > 0)
            {
                MCTest::Scope scope(std::format("type {} makes {}", type->ObjTypeNum, made));
                const std::shared_ptr<MCObjectType> found = manager.Find(made);
                REQUIRE(found != nullptr);
                CHECK(found->KeepMe != 0);
                (made == type->DestroyedObject ? wrecks : explosions)++;
            }
        }

        if (type->KeepMe == 0)
        {
            continue;
        }

        const std::span<const std::shared_ptr<MCAppearanceType>> listed = AppearanceTypeList().Types();
        const auto appearance = std::ranges::find(listed, type->AppearName, &MCAppearanceType::AppearanceNum);

        if (appearance != listed.end())
        {
            MCTest::Scope scope(std::format("type {}'s appearance {:#x}", type->ObjTypeNum, type->AppearName));
            const std::vector<MCShapeWanted> unloaded = (*appearance)->ShapesUnloaded();
            // Only the packets that hold no shape (empty ones) are left.
            CHECK(std::ranges::all_of(
                unloaded, [](const MCShapeWanted& wanted)
                { return SpriteManager()->GetShapeData(wanted.FileNum, wanted.Packet, Turn, {}) == nullptr; }));
            shapes++;
        }
    }

    CHECK(wrecks > 0);
    CHECK(explosions > 0);
    std::cout << std::format("  {} wrecks, {} explosions made, {} kept types' shapes in hand\n", wrecks, explosions,
                             shapes);
}

/// <summary>
/// Port-only (SPEC-memory.md: the bar ends with the mission's whole art in memory): what a mission makes in play by
/// other than a type's wreck and explosion, a mech's arms thrown off and its jump jets' flames, a vehicle's crew
/// bailing out and a mine's blast (the game's own number), is loaded at the load and kept with its appearance, so the
/// load's fill holds its art. The canyon's cold battle on the A10 (18 Nov) first read five such archives in play.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's load keeps the arms thrown off, the jump jets, the crews and a mine's blast")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const MCObjectTypeManager& manager = ObjectTypeManager();
    const std::span<const std::shared_ptr<MCAppearanceType>> listed = AppearanceTypeList().Types();
    const auto keptWithAppearance = [&](int32_t number)
    {
        MCTest::Scope scope(std::format("type {}", number));
        const std::shared_ptr<MCObjectType> type = manager.Find(number);
        REQUIRE(type != nullptr);
        CHECK(type->KeepMe != 0);
        CHECK(std::ranges::find(listed, type->AppearName, &MCAppearanceType::AppearanceNum) != listed.end());
    };

    size_t arms = 0;
    size_t vehicles = 0;

    for (const std::shared_ptr<MCObjectType>& type : manager.Types())
    {
        if (const auto* mech = dynamic_cast<const MCBattleMechType*>(type.get()); mech != nullptr)
        {
            for (const uint32_t arm : {mech->RightArmDebrisId, mech->LeftArmDebrisId})
            {
                if (static_cast<int32_t>(arm) > 0)
                {
                    keptWithAppearance(static_cast<int32_t>(arm));
                    arms++;
                }
            }
        }
        else if (dynamic_cast<const MCGroundVehicleType*>(type.get()) != nullptr)
        {
            vehicles++;
        }
    }

    CHECK(arms > 0);
    keptWithAppearance(static_cast<int32_t>(MechJumpJetType));
    keptWithAppearance(MineExplosion);

    if (vehicles > 0)
    {
        keptWithAppearance(DefaultPilotId);
    }

    std::cout << std::format("  {} arms, {} vehicle types\n", arms, vehicles);
}

/// <summary>
/// A scripted reveal's radius is in meters at the mission's scale (its WorldUnitsPerMeter, 5.01 here): mission 3's
/// lookout on the central hill (LOP2 in 1_3LOP.ABI, 430 m) reaches the two Commandos 16 tiles north. (The port once
/// took the default 3.34 units a meter, so every such reveal came out two thirds as wide, here inside what the
/// hilltop already sees.)
/// </summary>
TEST_CASE_ISOLATED("game: mission 3's lookout on the central hill reveals the Commandos")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(3));
    MCTerrain& terrain = *Terrain();
    terrain.ISVisibleBits->ResetAll(false);
    // LOP2's setRevealed(1, 430.0, aPoint).
    terrain.MarkRadiusSeen(MCVector3D(351.0f, 1142.0f, 0.0f), MCVector3D(), 360.0f, 430.0f, 1);

    // The two COM-Ws of MIS0103.fit's Parts 3 and 4, standing at (428, 3110) and (609, 3110).
    int32_t commandos = 0;

    for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
    {
        std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);

        if (mover != nullptr && mover->Alignment == -1 && std::abs(mover->Position.Y - 3110.0f) < 1.0f)
        {
            CHECK(mover->IsRevealed() != 0);
            commandos++;
        }
    }

    CHECK_EQ(commandos, 2);
}

namespace
{
    /// <summary>The seconds a target stands still in the stand-still test (32 of a pilot's combat ticks).</summary>
    constexpr double StandingSeconds = 8.0;

    /// <summary>
    /// The chance <paramref name="shooter"/> has of hitting <paramref name="target"/>, standing still, with
    /// <paramref name="weaponIndex"/> once it has stood <see cref="StandingSeconds"/> at <paramref name="fps"/>
    /// frames a second, checked at each of a pilot's combat ticks (CombatUpdateFrequency) as the pilot's weapons
    /// status checks it; first timing <paramref name="other"/>, so the target's time starts from nothing.
    /// </summary>
    float ChanceAfterStanding(MCMover& shooter, const std::shared_ptr<MCMover>& target,
                              const std::shared_ptr<MCMover>& other, int32_t weaponIndex, int fps)
    {
        const auto chance = [&](const std::shared_ptr<MCMover>& at)
        {
            int32_t range = 0;
            return shooter.CalcAttackChance(at, -1, ScenarioTime, weaponIndex, 0.0f, range, std::nullopt);
        };

        chance(other);
        const float first = chance(target);
        const double frameSeconds = 1.0 / fps;
        double stood = 0.0;
        double nextCheck = CombatUpdateFrequency;
        float last = first;
        int32_t checks = 0;

        // The clock counted here, not ScenarioTime (a float summed every frame), so both rates check as often.
        while (stood + frameSeconds / 2 < StandingSeconds)
        {
            MCTestGame::RunFrame(static_cast<float>(frameSeconds));
            stood += frameSeconds;

            if (stood + frameSeconds / 2 >= nextCheck)
            {
                REQUIRE_EQ(target->GetVelocity().Magnitude(), 0.0);
                last = chance(target);
                checks++;
                nextCheck += CombatUpdateFrequency;
            }
        }

        CHECK_EQ(checks, static_cast<int32_t>(StandingSeconds / CombatUpdateFrequency));
        // It stood: the chance grew.
        CHECK(last > first);
        std::cout << std::format("  {} a second: {:.2f} at first, {:.2f} after {} s\n", fps, first, last,
                                 StandingSeconds);
        return last;
    }
}

/// <summary>
/// OB-193 (fixed): a target holding still gets easier to hit, up to MaxStationaryTime, by the time added at each
/// to-hit check. The original adds the frame's length, and the checks come at the pilot's combat ticks and shots, not
/// every frame, so at 120 frames a second it built 8 times slower than at 15. It builds as the original's does at 15,
/// at any frame rate: mission 1's first mech checking its lancemate, standing beside it, every combat tick for 8
/// seconds.
/// </summary>
TEST_CASE_ISOLATED("game: a target standing still gets easier to hit as fast at 120 frames a second as at 15 (OB-193)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr int32_t FirstPlayerPart = 0x200;
    const std::shared_ptr<MCMover> shooter = GetMoverFromPartId(FirstPlayerPart);
    const std::shared_ptr<MCMover> target = GetMoverFromPartId(FirstPlayerPart + 1);
    const std::shared_ptr<MCMover> other = GetMoverFromPartId(FirstPlayerPart + 2);
    REQUIRE(shooter != nullptr);
    REQUIRE(target != nullptr);
    REQUIRE(other != nullptr);

    // A weapon whose chance it rates at that range (none: out of every weapon's range).
    int32_t weaponIndex = -1;

    for (int32_t i = shooter->NumOther; weaponIndex < 0 && i < shooter->NumOther + shooter->NumWeapons; i++)
    {
        int32_t range = 0;
        weaponIndex = shooter->CalcAttackChance(target, -1, ScenarioTime, i, 0.0f, range, std::nullopt) > 0.0f ? i : -1;
    }

    REQUIRE(weaponIndex >= 0);
    constexpr int Locked = 15;
    constexpr int Fast = 120;
    const float locked = ChanceAfterStanding(*shooter, target, other, weaponIndex, Locked);
    const float fast = ChanceAfterStanding(*shooter, target, other, weaponIndex, Fast);

    CHECK_EQ(fast, locked);
}

namespace
{
    /// <summary>
    /// Whether <paramref name="pilot"/>'s unit thinks on a frame, as its AI control has it think (MCAIControl): awake,
    /// working, its pilot fit (taken as a normal status and wounds short of death).
    /// </summary>
    bool UnitThinks(const MCMechWarrior& pilot)
    {
        constexpr float DeathWounds = 6.0f;
        constexpr int32_t NormalStatus = 0;
        const std::shared_ptr<MCGameObject> unit = pilot.GetVehicle();
        return unit != nullptr && unit->GetAwake() != 0 && unit->IsDisabled() == 0 && pilot.Wounds < DeathWounds &&
               pilot.Status == NormalStatus;
    }

    /// <summary>What <see cref="WatchBrains"/> saw.</summary>
    struct MCBrainsSeen
    {
        /// <summary>The pilots with a brain.</summary>
        int32_t Pilots = 0;
        /// <summary>Brains run.</summary>
        int32_t Runs = 0;
        /// <summary>Times a brain fallen due, its unit thinking, waited a frame.</summary>
        int32_t Waits = 0;
        /// <summary>The most brains run on one frame.</summary>
        int32_t MostAFrame = 0;
        /// <summary>The latest a brain ran after falling due, its unit thinking all the while (seconds).</summary>
        float Latest = 0.0f;
    };

    /// <summary>
    /// Runs <paramref name="frames"/> frames of <paramref name="length"/> seconds, watching every pilot with a brain (a
    /// brain ran on a frame when its due time moved on). Checks the rule of MCBrainSchedule for the pilots whose units
    /// thought (<see cref="UnitThinks"/>): a frame that ran two brains or more ran only brains that couldn't wait (the
    /// next frame would be a tick or more after their due time), no brain ran a tick or more after it fell due, and
    /// with frames of a tick or longer every brain due ran.
    /// </summary>
    MCBrainsSeen WatchBrains(int32_t frames, float length)
    {
        const std::shared_ptr<MCScenario> scenario = Scenario();
        REQUIRE(scenario != nullptr);
        std::vector<std::shared_ptr<MCMechWarrior>> pilots;

        for (uint32_t number = 1; number <= scenario->NumWarriors(); number++)
        {
            if (std::shared_ptr<MCMechWarrior> pilot = scenario->Warrior(number);
                pilot != nullptr && pilot->Brain != nullptr)
            {
                pilots.push_back(std::move(pilot));
            }
        }

        MCBrainsSeen seen{.Pilots = static_cast<int32_t>(pilots.size())};
        // Per pilot: whether its unit has thought on every frame since its brain fell due.
        std::vector<bool> steady(pilots.size(), true);
        std::vector<bool> thoughtBefore(pilots.size(), false);

        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTest::Scope scope(std::format("frame {}", frame));
            std::vector<float> due;
            std::vector<bool> thinks;

            for (const std::shared_ptr<MCMechWarrior>& pilot : pilots)
            {
                due.push_back(pilot->BrainUpdateTime);
                thinks.push_back(UnitThinks(*pilot));
            }

            MCTestGame::RunFrame(length);
            int32_t ran = 0;
            bool woke = false;
            bool allLate = true;

            for (size_t i = 0; i < pilots.size(); i++)
            {
                const MCMechWarrior& pilot = *pilots[i];
                const bool thought = thinks[i] && UnitThinks(pilot);
                const bool fellDue = due[i] <= ScenarioTime;
                steady[i] = steady[i] && (thought || !fellDue);

                if (pilot.BrainUpdateTime != due[i])
                {
                    ran++;
                    woke = woke || !thoughtBefore[i];
                    allLate = allLate && due[i] + LockedFrameLength <= ScenarioTime + length;

                    if (steady[i])
                    {
                        seen.Latest = std::max(seen.Latest, ScenarioTime - due[i]);
                        CHECK(ScenarioTime < due[i] + LockedFrameLength);
                    }

                    steady[i] = true;
                }
                else if (fellDue && thought)
                {
                    seen.Waits++;
                    // A frame of a tick or longer: every brain runs on the frame it falls due, as the original's.
                    CHECK(length < LockedFrameLength);
                }

                thoughtBefore[i] = thought;
            }

            seen.Runs += ran;
            seen.MostAFrame = std::max(seen.MostAFrame, ran);

            // Two brains or more: none could wait, but for a unit that woke this frame, which nothing foresees.
            if (ran > 1 && !woke)
            {
                CHECK(allLate);
            }
        }

        std::cout << std::format(
            "  {} a second: {} pilots, {} runs, {} waits, at most {} a frame, the latest {:.4f} s\n",
            std::lround(1.0f / length), seen.Pilots, seen.Runs, seen.Waits, seen.MostAFrame, seen.Latest);
        return seen;
    }
}

/// <summary>
/// Port-only (SPEC-unit-ai.md's "When pilots think"): mission 1's staged battle at 240 frames a second runs one
/// pilot's brain a frame, each within the tick of the original's 15 frames a second it fell due in; then at 15 a second
/// every brain runs on the frame it falls due, as the original's.
/// </summary>
TEST_CASE_ISOLATED("game: above 15 frames a second pilots think one a frame, each within the original's tick")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    REQUIRE(MCTestGame::OrderMissionOneAttack() != nullptr);
    constexpr int32_t Fast = 240;
    constexpr int32_t FastSeconds = 6;
    constexpr int32_t LockedSeconds = 10;
    const MCBrainsSeen fast = WatchBrains(Fast * FastSeconds, 1.0f / static_cast<float>(Fast));
    // Brains fell due together and took turns.
    CHECK(fast.Waits > 0);
    CHECK_EQ(fast.MostAFrame, 1);
    CHECK(fast.Runs > 0);

    const MCBrainsSeen locked = WatchBrains(15 * LockedSeconds, LockedFrameLength);
    CHECK(locked.MostAFrame > 1);
    CHECK_EQ(locked.Waits, 0);
}

namespace
{
    /// <summary>Runs up to <paramref name="seconds"/> of 15 Hz frames, until <paramref name="done"/> says so.</summary>
    bool RunUntil(float seconds, const std::function<bool()>& done)
    {
        constexpr int32_t Fps = 15;

        for (int32_t frame = 0; frame < static_cast<int32_t>(seconds * Fps); frame++)
        {
            MCTestGame::RunFrame(1.0f / static_cast<float>(Fps));

            if (done())
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>The player's first mech bay in the mission, or none.</summary>
    std::shared_ptr<MCTreeBuilding> FindHomeMechBay()
    {
        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject>& object : *list)
            {
                if (object == nullptr || object->ObjectClass != MCObjectClass::TreeBuilding)
                {
                    continue;
                }

                auto building = std::static_pointer_cast<MCTreeBuilding>(object);

                if (building->MechBay && building->GetRefitPoints() > 0.0f &&
                    building->GetAlignment() == HomeTeam()->Alignment)
                {
                    return building;
                }
            }
        }

        return nullptr;
    }

    /// <summary>One of the player's mechs repaired at the home mech bay, starting up again.</summary>
    struct MCRepairedMech
    {
        std::shared_ptr<MCTreeBuilding> Bay;
        std::shared_ptr<MCMover> Mover;
        std::shared_ptr<MCMechWarrior> Pilot;
    };

    /// <summary>
    /// Mission 17: the player's mech (part 513) put in front of the home mech bay with half its armor gone, ordered to
    /// the bay as the interface orders a repair, and run until it starts up again, repaired; with RepairWalkOut as
    /// <paramref name="walkOut"/> says (set once the mission has started, whose start reads the settings).
    /// </summary>
    MCRepairedMech RepairAtHomeBay(bool walkOut)
    {
        REQUIRE(MCTestGame::StartMission(17));
        GRepairWalkOut = walkOut ? 1 : 0;
        REQUIRE(MCRepairWalkOutInForce() == walkOut);
        const std::shared_ptr<MCTreeBuilding> bay = FindHomeMechBay();
        REQUIRE(bay != nullptr);
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x201);
        REQUIRE(mover != nullptr);
        REQUIRE(mover->ObjectClass == MCObjectClass::BattleMech);
        const std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
        REQUIRE(pilot != nullptr);

        // In front of the bay (the interface offers a repair within 100 m), on the first open cell below it.
        int32_t bayR = 0;
        int32_t bayC = 0;
        WorldCoordToMapTile(bay->GetPosition(), bayR, bayC);
        MCVector3D front;
        bool open = false;

        for (int32_t down = 2; down < 6 && !open; down++)
        {
            front = MapTileCellToWorldPos(bayR + down, bayC, 1, 1);
            const auto [row, col] = CellAt(front);
            open = CellPassable(row, col);
        }

        REQUIRE(open);
        front.Z = MCTerrain::GetTerrainElevation(front);
        mover->SetPosition(front);
        RunUntil(3.0f, [] { return false; });
        REQUIRE(pilot->CurTacOrder.Code == MCTacticalOrderCode::None);

        for (MCArmorLocation& armor : mover->Armor)
        {
            armor.CurArmor = static_cast<float>(armor.MaxArmor) * 0.5f;
        }

        // The repair, as the interface orders it.
        MCTacticalOrder repair;
        repair.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::GetFixed, 0);
        repair.Target = bay;
        repair.MoveParams.WayPath.Mode[0] = 1;
        REQUIRE(mover->HandleTacticalOrder(repair, 1, 0) == 0);
        constexpr int8_t ShutDown = 5;
        bool shutDown = false;
        const bool poweringUp = RunUntil(60.0f,
                                         [&]
                                         {
                                             shutDown = shutDown || static_cast<int8_t>(mover->Status) == ShutDown;
                                             return shutDown && static_cast<int8_t>(mover->Status) != ShutDown;
                                         });
        REQUIRE(poweringUp);
        CHECK(mover->NeedsRefit(0) == 0);
        CHECK_EQ(pilot->LastMessageType, static_cast<int32_t>(MCRadioMessageType::RefitDone));
        return {bay, mover, pilot};
    }
}

/// <summary>
/// A move given while a repaired mech powers up in its bay runs, but the pilot stays in the alarm state of the power-up
/// (OB-008). When the move ended, the original gave it again from where the mech stood (OB-196): to a spot the mech
/// can't stand on, whose path ends in the open cell nearest it, more than 10 m from the point given, the second try
/// found no step to take and the pilot radioed "I can't get through this way". Mission 17's mech bay repairs one of the
/// player's mechs (part 513), which is then sent to a blocked cell about ten tiles east as it powers up.
/// </summary>
TEST_CASE_ISOLATED("game: a mech sent on as it powers up after a repair doesn't radio a blocked move (OB-196)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCRepairedMech repaired = RepairAtHomeBay(false);
    const std::shared_ptr<MCMover>& mover = repaired.Mover;
    const std::shared_ptr<MCMechWarrior>& pilot = repaired.Pilot;

    // A blocked cell near an open one ten tiles east.
    int32_t tileR = 0;
    int32_t tileC = 0;
    WorldCoordToMapTile(mover->GetPosition(), tileR, tileC);
    constexpr int32_t Tiles = 10;
    const MCVector3D open10 = MapTileCellToWorldPos(tileR, tileC + Tiles, 1, 1);
    const auto [openRow, openCol] = CellAt(open10);
    REQUIRE(CellPassable(openRow, openCol));
    MCVector3D goal;
    bool blocked = false;

    for (int32_t radius = 1; radius <= 3 && !blocked; radius++)
    {
        for (int32_t dr = -radius; dr <= radius && !blocked; dr++)
        {
            for (int32_t dc = -radius; dc <= radius && !blocked; dc++)
            {
                if (!CellPassable(openRow + dr, openCol + dc))
                {
                    blocked = true;
                    goal = MapCellToWorldPos(openRow + dr, openCol + dc);
                }
            }
        }
    }

    REQUIRE(blocked);
    mover->SelectionIndex = 0;
    const MCWayPathPoint point{goal, false};
    MCTacticalOrder move;
    move.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
    move.InitWayPath(std::span(&point, 1));
    move.MoveParams.Wait = 0;
    move.SelectionIndex = mover->SelectionIndex;
    REQUIRE(mover->HandleTacticalOrder(move, 1, 0) == 0);
    const float ordered = ScenarioTime;
    RunUntil(1.0f, [&] { return pilot->CurTacOrder.Code == MCTacticalOrderCode::MoveToPoint; });
    CHECK(pilot->OrderState == MCOrderState::Alarm);

    // To the end of the move, then 5 seconds more.
    bool radioedBlocked = false;
    auto heardBlocked = [&]
    {
        radioedBlocked =
            radioedBlocked || (pilot->LastMessageType == static_cast<int32_t>(MCRadioMessageType::MoveBlocked) &&
                               pilot->LastMessageTime >= ordered);
        return false;
    };

    const bool ended = RunUntil(90.0f,
                                [&]
                                {
                                    heardBlocked();
                                    return pilot->CurTacOrder.Code == MCTacticalOrderCode::None;
                                });
    REQUIRE(ended);
    RunUntil(5.0f, heardBlocked);

    // The path ended short of the spot given, as the original's second try needed.
    CHECK(mover->DistanceFrom(goal) > MoveMarginOfError[1]);
    CHECK(!radioedBlocked);
    CHECK(pilot->TacOrderOf(MCOrderState::Player).Code == MCTacticalOrderCode::None);
}

namespace
{
    /// <summary>What the capture tests play with: buildings to capture, and two of the player's units to do it.</summary>
    struct MCCaptureStage
    {
        std::array<std::shared_ptr<MCGameObject>, MCTestGame::MissionOneCaptures.size()> Prizes;
        std::array<std::shared_ptr<MCMover>, 2> Units;
    };

    /// <summary>
    /// Mission 1 with every enemy unit asleep, so none blocks a capture, and the two buildings its script lets the player
    /// capture.
    /// </summary>
    MCCaptureStage StageCapture()
    {
        REQUIRE(MCTestGame::StartMission(1));
        const int32_t side = HomeTeam()->Alignment;
        MCCaptureStage stage;

        for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);
                mover != nullptr && mover->GetAlignment() != side)
            {
                mover->SetAwake(0);
            }
        }

        for (size_t which = 0; which < stage.Prizes.size(); which++)
        {
            stage.Prizes[which] = std::dynamic_pointer_cast<MCGameObject>(
                ObjectList()->FindObjectFromPart(MCTestGame::TerrainObjectPart(MCTestGame::MissionOneCaptures[which])));
            REQUIRE(stage.Prizes[which] != nullptr);
            REQUIRE(stage.Prizes[which]->IsCaptureable() != 0);
        }

        for (size_t unit = 0; unit < stage.Units.size(); unit++)
        {
            stage.Units[unit] = GetMoverFromPartId(MCMover::FirstPartId + static_cast<int32_t>(unit));
            REQUIRE(stage.Units[unit] != nullptr);
        }

        return stage;
    }

    /// <summary><paramref name="unit"/> sent to capture <paramref name="prize"/>, as a click sends it.</summary>
    void OrderCapture(MCMover& unit, const std::shared_ptr<MCGameObject>& prize)
    {
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::Capture, 0);
        order.Target = prize;
        order.MoveParams.WayPath.Mode[0] = 1;
        REQUIRE_EQ(unit.HandleTacticalOrder(order, 1, 0), 0);
    }

    /// <summary>Whether <paramref name="unit"/> is on its order to capture.</summary>
    bool Captures(MCMover& unit)
    {
        return unit.GetPilot()->CurTacOrder.Code == MCTacticalOrderCode::Capture;
    }

    /// <summary>How far from a building, in meters, the unit that takes it is set down, and one that comes after it.</summary>
    constexpr float FirstMeters = 60.0f;
    constexpr float SecondMeters = 120.0f;
    /// <summary>The most a walk to a building takes, and the time for an order to be taken, in the mission's seconds.</summary>
    constexpr float CaptureWalkSeconds = 60.0f;
    constexpr float OrderTakenSeconds = 1.0f;
}

/// <summary>
/// A unit on its way to capture what the mission's script then takes off the map (objectSuicide) stops, its order over
/// (OB-313). Red before: the game crashed on the order's next look at it, for every player of a co-op mission.
/// </summary>
TEST_CASE_ISOLATED("game: a capture whose prize is taken off the map is over (OB-313)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCCaptureStage stage = StageCapture();
    const std::shared_ptr<MCGameObject>& prize = stage.Prizes.front();
    MCMover& unit = *stage.Units.front();
    MCTestGame::SetDownBy(unit, *prize, SecondMeters);
    OrderCapture(unit, prize);
    REQUIRE(RunUntil(OrderTakenSeconds, [&unit] { return Captures(unit); }));

    ObjectList()->Remove(*prize);
    CHECK(RunUntil(OrderTakenSeconds, [&unit] { return !Captures(unit); }));
    CHECK(unit.GetPilot()->LastMessageType != static_cast<int32_t>(MCRadioMessageType::CannotCapture));
}

/// <summary>
/// Of two units sent to capture the same building, the second to come finds it taken: its order is over there, without a
/// word, and what the player queued after it runs (OB-314). So too for a building destroyed before its unit comes. Red
/// before: the second stood by it, still capturing, for the rest of the mission.
/// </summary>
TEST_CASE_ISOLATED("game: a capture of what is taken already, or destroyed, ends and the next order runs (OB-314)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCCaptureStage stage = StageCapture();
    const auto& [first, second] = stage.Units;
    MCVector3D home = second->GetPosition();

    for (const bool destroyed : {false, true})
    {
        const std::shared_ptr<MCGameObject>& prize = stage.Prizes[destroyed ? 1 : 0];
        MCTest::Scope scope(destroyed ? "destroyed" : "taken already");
        MCTestGame::SetDownBy(*second, *prize, SecondMeters);
        const std::shared_ptr<MCMechWarrior> pilot = second->GetPilot();
        const float from = ScenarioTime;
        OrderCapture(*second, prize);
        MCTacticalOrder next;
        next.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        next.SetWayPoint(0, home);
        next.MoveParams.Wait = 0;
        REQUIRE_EQ(second->HandleTacticalOrder(next, 1, 1), 0);
        REQUIRE(RunUntil(OrderTakenSeconds, [&second] { return Captures(*second); }));

        if (destroyed)
        {
            constexpr int32_t DestroyedStatus = 2;
            prize->Status = DestroyedStatus;
            REQUIRE(prize->IsDestroyed() != 0);
        }
        else
        {
            MCTestGame::SetDownBy(*first, *prize, FirstMeters);
            OrderCapture(*first, prize);
            REQUIRE(RunUntil(CaptureWalkSeconds, [&prize] { return prize->IsCaptured() != 0; }));
            CHECK(RunUntil(OrderTakenSeconds, [&first] { return !Captures(*first); }));
        }

        // It walks on up to what's taken, as in 1998, and only then goes on.
        CHECK(Captures(*second));
        CHECK(RunUntil(CaptureWalkSeconds, [&second] { return !Captures(*second); }));
        MCVector3D there = prize->GetPosition();
        std::cout << std::format("  {:.0f} m from it as the order ended\n", second->DistanceFrom(there));
        CHECK((destroyed || second->DistanceFrom(there) < FirstMeters));
        CHECK(RunUntil(OrderTakenSeconds,
                       [&pilot] { return pilot->CurTacOrder.Code == MCTacticalOrderCode::MoveToPoint; }));
        CHECK((pilot->LastMessageType != static_cast<int32_t>(MCRadioMessageType::CannotCapture) ||
               pilot->LastMessageTime < from));
    }
}

/// <summary>
/// An enemy by a building stops the unit sent to capture it as it comes in sight of the building, as in 1998 and in
/// 0.9.4; the pilot says he can't capture it only while there is something to capture (OB-314): nothing is said of one
/// taken already, or destroyed. Red before: the unit walked on up to such a building, past the enemy there.
/// </summary>
TEST_CASE_ISOLATED("game: an enemy by a building ends its capture, without a word where it's lost already")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCCaptureStage stage = StageCapture();
    MCMover& unit = *stage.Units.front();
    const std::shared_ptr<MCMechWarrior> pilot = unit.GetPilot();
    std::shared_ptr<MCMover> guard;

    for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId && guard == nullptr; part++)
    {
        if (std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);
            mover != nullptr && mover->GetAlignment() != unit.GetAlignment() && mover->NumWeapons != 0 &&
            mover->IsDisabled() == 0 && mover->IsMarine() == 0)
        {
            guard = std::move(mover);
        }
    }

    REQUIRE(guard != nullptr);
    const std::shared_ptr<MCGameObject>& prize = stage.Prizes.front();
    MCVector3D posted = guard->GetPosition();
    constexpr int32_t DestroyedStatus = 2;
    const auto says = [&pilot](float from)
    {
        return pilot->LastMessageType == static_cast<int32_t>(MCRadioMessageType::CannotCapture) &&
               pilot->LastMessageTime >= from;
    };

    // Standing, then lost on the way: the enemy asleep as the unit sets off, awake once it is walking.
    for (const bool lost : {false, true})
    {
        MCTest::Scope scope(lost ? "lost already" : "to be captured");
        guard->SetPosition(posted);
        guard->SetAwake(0);
        MCTestGame::SetDownBy(*guard, *prize, FirstMeters);
        REQUIRE(prize->GetCaptureBlocker(unit.GetAlignment()) == nullptr);
        MCTestGame::SetDownBy(unit, *prize, SecondMeters);
        OrderCapture(unit, prize);
        REQUIRE(RunUntil(OrderTakenSeconds,
                         [&] { return Captures(unit) && pilot->GetMovePath().NumStepsWhenNotPaused != 0; }));

        if (lost)
        {
            prize->Status = DestroyedStatus;
        }

        const float from = ScenarioTime;
        guard->SetAwake(1);
        REQUIRE(prize->GetCaptureBlocker(unit.GetAlignment()) != nullptr);
        CHECK(RunUntil(OrderTakenSeconds, [&unit] { return !Captures(unit); }));
        MCVector3D there = prize->GetPosition();
        std::cout << std::format("  {:.0f} m from it as the order ended\n", unit.DistanceFrom(there));
        CHECK(unit.DistanceFrom(there) > FirstMeters);
        CHECK_EQ(says(from), !lost);
    }
}

/// <summary>
/// A capture is made on the very building the order holds. Red before: it was looked for again by its number, which a
/// ninth object on one spot of the map shares with the eighth, and the other was taken in its place.
/// </summary>
TEST_CASE_ISOLATED("game: a capture takes the building it was ordered to, whatever else has its number")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCCaptureStage stage = StageCapture();
    const std::shared_ptr<MCGameObject>& prize = stage.Prizes[0];
    const std::shared_ptr<MCGameObject>& other = stage.Prizes[1];
    MCMover& unit = *stage.Units.front();
    MCVector3D spot = prize->GetPosition();
    other->SetPosition(spot);
    prize->SetPartId(other->PartId);
    REQUIRE(ObjectList()->FindObjectFromPart(prize->PartId) == other);
    MCTestGame::SetDownBy(unit, *prize, FirstMeters);
    OrderCapture(unit, prize);
    REQUIRE(RunUntil(OrderTakenSeconds, [&unit] { return Captures(unit); }));
    REQUIRE(RunUntil(CaptureWalkSeconds, [&unit] { return !Captures(unit); }));
    CHECK(prize->IsCaptured() != 0);
    CHECK_EQ(prize->GetAlignment(), HomeTeam()->Alignment);
    CHECK_EQ(other->IsCaptured(), 0);
    CHECK(other->GetAlignment() != HomeTeam()->Alignment);
}

namespace
{
    /// <summary>How far past the spot it was repaired on a mech that walked out of its bay is (two cells: ~14 m).</summary>
    constexpr double WalkedOutMeters = 10.0;
    /// <summary>How near the spot it was repaired on a mech that stayed in its bay is.</summary>
    constexpr double StayedMeters = 1.0;
    /// <summary>The time a repaired mech is given to walk out, or to show it stays.</summary>
    constexpr float WalkOutSeconds = 30.0f;
}

/// <summary>
/// Port-only (RepairWalkOut): the original's repair order walks a repaired mech out of its bay, but the original
/// powered it up with an alarm order of the pilot's own, which took over and dropped the walk, so the mech stayed in the
/// bay until ordered out (OB-197). With RepairWalkOut it starts up under the repair order, walks out by itself with no
/// radio of a blocked move, and lets the bay go.
/// </summary>
TEST_CASE_ISOLATED("game: with RepairWalkOut a repaired mech walks out of its bay by itself (OB-197)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCRepairedMech repaired = RepairAtHomeBay(true);
    const std::shared_ptr<MCMechWarrior>& pilot = repaired.Pilot;
    MCVector3D inBay = repaired.Mover->GetPosition();
    const float repairedAt = ScenarioTime;
    bool radioedBlocked = false;
    const bool done = RunUntil(WalkOutSeconds,
                               [&]
                               {
                                   radioedBlocked =
                                       radioedBlocked || (pilot->LastMessageType ==
                                                              static_cast<int32_t>(MCRadioMessageType::MoveBlocked) &&
                                                          pilot->LastMessageTime >= repairedAt);
                                   return pilot->CurTacOrder.Code == MCTacticalOrderCode::None;
                               });

    CHECK(done);
    CHECK(pilot->OrderState != MCOrderState::Alarm);
    CHECK(repaired.Mover->DistanceFrom(inBay) > WalkedOutMeters);
    CHECK(repaired.Bay->RefitBuddy.lock() == nullptr);
    CHECK(repaired.Mover->RefitBuddy.lock() == nullptr);
    CHECK(!radioedBlocked);
    GRepairWalkOut = 0;
}

/// <summary>Without RepairWalkOut (upstream's default) a repaired mech stays in its bay, as the original's (OB-197).</summary>
TEST_CASE_ISOLATED("game: without RepairWalkOut a repaired mech stays in its bay, as the original's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCRepairedMech repaired = RepairAtHomeBay(false);
    MCVector3D inBay = repaired.Mover->GetPosition();
    RunUntil(WalkOutSeconds, [] { return false; });
    CHECK(repaired.Mover->DistanceFrom(inBay) < StayedMeters);
}

/// <summary>
/// OB-288 (the original's, kept): a hit that kills a pilot kills them whatever their roll (EscapesThruEjection): one it
/// lets out ejects, and the ejection's own wound is their last. So is one ordered on their last wound; with more left, it
/// costs one. Red before: a pilot whose roll let them out lived.
/// </summary>
TEST_CASE_ISOLATED("game: a killing hit kills a pilot whose roll lets them out, as an ejection on the last wound does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // (Mission 1 has three units; four pilots are needed.)
    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    constexpr float Killing = 6.0f;
    constexpr int32_t Ejected = 3;
    constexpr int32_t Dead = 4;
    constexpr int32_t LetOut = MCBusyBattle::PlayerPart;
    constexpr int32_t OrderedOut = LetOut + 1;
    constexpr int32_t OnLastWound = LetOut + 2;
    constexpr int32_t NotLetOut = LetOut + 3;
    const auto pilotOf = [](int32_t part)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);
        REQUIRE(mover != nullptr);
        std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot();
        REQUIRE(pilot != nullptr);
        pilot->Wounds = 0.0f;
        return pilot;
    };

    const std::shared_ptr<MCMechWarrior> out = pilotOf(LetOut);
    out->EscapesThruEjection = 1;
    out->Injure(Killing, 1);
    CHECK_EQ(out->Status, Dead);
    CHECK_EQ(out->Wounds, Killing);
    CHECK(GetMoverFromPartId(LetOut)->EjectOrderGiven != 0);

    const std::shared_ptr<MCMechWarrior> ordered = pilotOf(OrderedOut);
    ordered->Wounds = Killing - 2.0f;
    GetMoverFromPartId(OrderedOut)->HandleEjection();
    CHECK_EQ(ordered->Status, Ejected);
    CHECK_EQ(ordered->Wounds, Killing - 1.0f);

    const std::shared_ptr<MCMechWarrior> last = pilotOf(OnLastWound);
    last->Wounds = Killing - 1.0f;
    GetMoverFromPartId(OnLastWound)->HandleEjection();
    CHECK_EQ(last->Status, Dead);

    const std::shared_ptr<MCMechWarrior> lost = pilotOf(NotLetOut);
    lost->EscapesThruEjection = 0;
    lost->Injure(Killing, 1);
    CHECK_EQ(lost->Status, Dead);
    CHECK_EQ(GetMoverFromPartId(NotLetOut)->EjectOrderGiven, 0);
}

/// <summary>
/// A match's repairs come out alike on a guest (the scan's combat 6 and 7, missions 3 and 4): a round at a bay gives the
/// guest's unit the armor and the rounds the host's got, whatever few were missing, and the bay whose last points a round
/// spends stands there as on the host. Each round made as the host, then its message taken as a guest, from where the
/// unit and the bay were. Red before: the points told were rounded, so the guest got fewer, and the bay fell.
/// </summary>
TEST_CASE_ISOLATED("game: a match's repair bay gives a guest's unit what the host's got, and stands used up")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(17));
    constexpr std::string_view Port = "29436";
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch(Port, "ANN", "REPAIRS", 2);
    NumLanPlayers = 2;
    game->InMission = true;
    const std::shared_ptr<MCTreeBuilding> bay = FindHomeMechBay();
    REQUIRE(bay != nullptr);
    const std::shared_ptr<MCMover> mover = GetMoverFromPartId(0x201);
    REQUIRE(mover != nullptr);
    game->AddToMoverRoster(mover);
    REQUIRE(!mover->AmmoTypeTotal.empty());
    const float whole = bay->GetRefitPoints();
    const float wholeDamage = bay->GetDamage();

    struct MCState
    {
        std::vector<float> Armor;
        std::vector<int32_t> Ammo;
        bool operator==(const MCState&) const = default;
    };

    const auto state = [&mover]
    {
        MCState now;

        for (const MCArmorLocation& armor : mover->Armor)
        {
            now.Armor.push_back(armor.CurArmor);
        }

        for (int32_t i = 0; i < mover->NumAmmoTypes(); i++)
        {
            now.Ammo.push_back(mover->AmmoTypeTotal[i].CurAmount);
        }

        return now;
    };

    // A round of repairs of so many missing rounds (of the type so numbered) and points of armor, the bay with so many
    // refit points left.
    const auto round = [&](int32_t type, int32_t missingRounds, float missingArmor, float left)
    {
        const MCTest::Scope scope(
            std::format("{} rounds of type {}, {} armor, {} points left", missingRounds, type, missingArmor, left));
        const auto damaged = [&]
        {
            for (MCArmorLocation& armor : mover->Armor)
            {
                armor.CurArmor = static_cast<float>(armor.MaxArmor);
            }

            mover->Armor[0].CurArmor -= missingArmor;

            for (int32_t i = 0; i < mover->NumAmmoTypes(); i++)
            {
                MCAmmoTally& ammo = mover->AmmoTypeTotal[i];
                ammo.CurAmount = ammo.StartAmount - (i == type ? missingRounds : 0);
            }

            bay->SetDamage(whole - left + wholeDamage);
        };

        damaged();
        game->IsServer = true;
        game->WeaponHitChunks.clear();
        bay->RefitBuddy = mover;
        mover->RefitBuddy = bay;
        MCTacticalOrder repair;
        repair.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::GetFixed, 0);
        repair.Target = bay;
        constexpr uint8_t Repairing = 3;
        repair.Stage = Repairing;
        repair.Time = -RefitTime - 1.0f;
        repair.Status(*mover->GetPilot());
        const MCState host = state();
        CHECK(bay->IsDestroyed() == 0);
        const std::vector<uint32_t> chunks = game->WeaponHitChunks;
        REQUIRE_EQ(chunks.size(), size_t{2});

        damaged();
        game->IsServer = false;
        std::vector<uint8_t> message(9);
        message[8] = static_cast<uint8_t>(chunks.size());

        for (const uint32_t chunk : chunks)
        {
            const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(chunk)>>(chunk);
            message.insert(message.end(), bytes.begin(), bytes.end());
        }

        HandleAppWeaponHitUpdate(game->ServerID, message);
        CHECK(state() == host);
        CHECK(bay->IsDestroyed() == 0);
        game->IsServer = true;
        return host;
    };

    constexpr float Plenty = 50.0f;
    // Enough of each for the points told to have been rounded down, a quarter point's worth and more.
    constexpr int32_t MostRounds = 120;
    const int32_t mostArmor = mover->Armor[0].MaxArmor;

    for (int32_t type = 0; type < mover->NumAmmoTypes(); type++)
    {
        for (int32_t missing = 1; missing <= std::min(MostRounds, mover->AmmoTypeTotal[type].StartAmount); missing++)
        {
            round(type, missing, 0.0f, Plenty);
            round(type, missing, static_cast<float>(missing % mostArmor), Plenty);
        }
    }

    for (int32_t missing = 1; missing <= mostArmor; missing++)
    {
        round(0, 0, static_cast<float>(missing), Plenty);
    }

    // The bay's last points: a whole one, a part of a round.
    round(0, 0, 8.0f, 0.5f);
    round(0, 0, 8.0f, 0.25f);
    bay->SetDamage(wholeDamage);
}

/// <summary>
/// OB-319 (fixed): Operation 3's second mission (MIS0301) keeps two countdowns: its turrets come on again 70 seconds after
/// their power went, and its ambush, set off by a repair bay taken, comes from 119 seconds after (the first of its five as
/// 16 of its 135 seconds are left, the last at 4). Red before: both were timer 7, so a bay taken soon after the power
/// brought the ambush as the turrets' 70 ran out, and the turrets waited for the ambush's.
/// </summary>
TEST_CASE_ISOLATED("game: Piotrev's ambush and its base's turrets each keep their own time")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // MIS0301's place in the campaign, from 1.
    constexpr int32_t Segment = 14;
    // The turrets' power, one of the turrets it runs and a repair bay, as the script's getterrainobjectpartid has them.
    constexpr std::pair<int32_t, int32_t> Power{42, 215};
    constexpr std::pair<int32_t, int32_t> Turret{49, 325};
    constexpr std::pair<int32_t, int32_t> Bay{49, 298};
    // The scripts' CLAN_VEHICLE0_STAR0.
    constexpr int32_t FirstOfAmbush = 896;
    constexpr int32_t AmbushUnits = 5;
    constexpr float Outage = 70.0f;
    constexpr float FirstComes = 119.0f;
    constexpr float LastComes = 131.0f;
    constexpr float BayAfterPower = 5.0f;
    constexpr float Slack = 1.0f;
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr float MoreThanItTakes = 10000.0f;
    REQUIRE(MCTestGame::StartMission(Segment));
    const auto building = [](std::pair<int32_t, int32_t> place)
    {
        constexpr int32_t BlockPlaces = 400;
        constexpr int32_t PartsAPlace = 8;
        constexpr int32_t FirstTerrainPart = 0x1000;
        return std::dynamic_pointer_cast<MCGameObject>(ObjectList()->FindObjectFromPart(
            (place.first * BlockPlaces + place.second) * PartsAPlace + FirstTerrainPart));
    };

    const std::shared_ptr<MCGameObject> power = building(Power);
    const std::shared_ptr<MCGameObject> turret = building(Turret);
    const std::shared_ptr<MCGameObject> bay = building(Bay);
    REQUIRE(power != nullptr);
    REQUIRE(turret != nullptr);
    REQUIRE(bay != nullptr);
    CHECK(turret->GetAwake() != 0);
    const auto come = []
    {
        return static_cast<int32_t>(std::ranges::count_if(
            Scenario()->CreatedParts, [](const MCCreatedPart& part)
            { return part.PartId >= FirstOfAmbush && part.PartId < FirstOfAmbush + AmbushUnits && part.Created; }));
    };

    const float powerGone = ScenarioTime;
    MCWeaponShotInfo shot;
    shot.Damage = MoreThanItTakes;
    power->HandleWeaponHit(shot, 0);
    float bayTaken = 0.0f;
    float turretsOff = 0.0f;
    float turretsOn = 0.0f;
    float firstCame = 0.0f;
    float lastCame = 0.0f;
    const float ends = powerGone + BayAfterPower + LastComes + 2.0f * Slack;

    while (ScenarioTime < ends && lastCame == 0.0f)
    {
        if (bayTaken == 0.0f && ScenarioTime >= powerGone + BayAfterPower)
        {
            bayTaken = ScenarioTime;
            bay->SetCaptured();
        }

        MCTestGame::RunFrame(FrameSeconds);

        if (turretsOff == 0.0f && turret->GetAwake() == 0)
        {
            turretsOff = ScenarioTime;
        }

        if (turretsOff != 0.0f && turretsOn == 0.0f && turret->GetAwake() != 0)
        {
            turretsOn = ScenarioTime;
        }

        const int32_t units = come();

        if (firstCame == 0.0f && units > 0)
        {
            firstCame = ScenarioTime;
        }

        if (units == AmbushUnits)
        {
            lastCame = ScenarioTime;
        }
    }

    std::cout << std::format(
        "  the power gone, turrets off {:.1f} s after and on {:.1f} s after; the bay taken {:.1f} s after, "
        "the ambush {:.1f} to {:.1f} s after it\n",
        turretsOff - powerGone, turretsOn - powerGone, bayTaken - powerGone, firstCame - bayTaken, lastCame - bayTaken);
    CHECK(turretsOff - powerGone < Slack);
    CHECK(std::abs(turretsOn - powerGone - Outage) < Slack);
    CHECK(std::abs(firstCame - bayTaken - FirstComes) < Slack);
    CHECK(std::abs(lastCame - bayTaken - LastComes) < Slack);
}

/// <summary>
/// OB-321: a left click's attack in mission 1 under rules that stop it at 150 m, as Darkest Hours' and Prometheus's do
/// (1998's say 70): the Commandos, whose weapons reach 75, come near enough to fire at a turret, and the Firestarter stops
/// at its PPC's reach, or nearer once it has lost it. Under 1998's rules each stops where those say. Red before: neither
/// Commando ever fired.
/// </summary>
TEST_CASE_ISOLATED("game: a left click's attack stops within reach of the unit's own weapons")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr int32_t FirstPart = 0x200;
    constexpr int32_t Lance = 3;
    constexpr int32_t ByDefault = -4;
    constexpr int32_t Longest = -2;
    constexpr float RetailRange = 70.0f;
    constexpr float FanRange = 150.0f;
    constexpr float FrameSeconds = 1.0f / 15.0f;
    constexpr int32_t MostFrames = 15 * 180;
    REQUIRE_EQ(DefaultAttackRange, RetailRange);
    std::vector<std::shared_ptr<MCMover>> lance;

    for (int32_t partId = FirstPart; partId < FirstPart + Lance; partId++)
    {
        lance.push_back(GetMoverFromPartId(partId));
        REQUIRE(lance.back() != nullptr);
        CHECK_EQ(lance.back()->GetFireRange(ByDefault), RetailRange);
    }

    std::shared_ptr<MCTurret> turret;
    double nearest = std::numeric_limits<double>::max();

    for (const std::shared_ptr<MCObjectList>& objects : ObjectList()->Lists())
    {
        for (const std::shared_ptr<MCBaseObject>& object : *objects)
        {
            if (const auto found = std::dynamic_pointer_cast<MCTurret>(object);
                found != nullptr && found->Alignment == -1)
            {
                MCVector3D at = lance.front()->GetPosition();

                if (const double away = found->DistanceFrom(at); away < nearest)
                {
                    nearest = away;
                    turret = found;
                }
            }
        }
    }

    REQUIRE(turret != nullptr);
    DefaultAttackRange = FanRange;
    std::shared_ptr<MCMover> farthest = lance.front();

    for (const std::shared_ptr<MCMover>& mover : lance)
    {
        CHECK_EQ(mover->GetFireRange(ByDefault), std::min(FanRange, mover->GetFireRange(Longest)));
        farthest = mover->GetFireRange(Longest) > farthest->GetFireRange(Longest) ? mover : farthest;

        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
        order.Target = turret;
        order.AttackParams.Type = 1;
        order.AttackParams.Method = 0;
        order.AttackParams.Range = ByDefault;
        order.AttackParams.Pursue = 1;
        mover->HandleTacticalOrder(order, 1, 0);
    }

    // The battle until each of the units has fired, or the time is up: the shots of each (its weapons readying again).
    const auto fight = [&turret](const std::vector<std::shared_ptr<MCMover>>& units)
    {
        const auto readyTimes = [](const MCMover& mover)
        {
            std::vector<float> times;

            for (int32_t weapon = mover.NumOther; weapon < mover.NumOther + mover.NumWeapons; weapon++)
            {
                times.push_back(mover.Inventory[weapon].ReadyTime);
            }

            return times;
        };

        std::vector<int32_t> shots(units.size());
        std::vector<std::vector<float>> ready;
        std::ranges::transform(units, std::back_inserter(ready),
                               [&readyTimes](const std::shared_ptr<MCMover>& unit) { return readyTimes(*unit); });

        for (int32_t frame = 0; frame < MostFrames && std::ranges::contains(shots, 0); frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
            // (Kept standing, so each has the time to come up to it.)
            turret->SetDamage(0.0f);

            for (size_t unit = 0; unit < units.size(); unit++)
            {
                std::vector<float> now = readyTimes(*units[unit]);
                shots[unit] += now != ready[unit] ? 1 : 0;
                ready[unit] = std::move(now);
            }
        }

        return shots;
    };

    const std::vector<int32_t> shots = fight(lance);

    for (size_t unit = 0; unit < lance.size(); unit++)
    {
        const MCTest::Scope scope(lance[unit]->GetIfaceName());
        CHECK(shots[unit] > 0);
    }

    REQUIRE_EQ(farthest->GetFireRange(ByDefault), FanRange);
    const std::shared_ptr<MCMechWarrior> pilot = farthest->GetPilot();
    REQUIRE_EQ(pilot->CurTacOrder.AttackParams.Range, ByDefault);
    CHECK_EQ(pilot->OrderFireRange, FanRange);

    // Conserving ammunition, as far as its weapons that need none: its PPC made one that does.
    MCInventoryItem& farthestWeapon = farthest->Inventory[farthest->LongestRangeWeapon];
    auto& ammunition = MasterComponentList[farthestWeapon.MasterID].MissileType;
    const auto none = std::exchange(ammunition, 1);
    farthest->AmmoTypeTotal.emplace_back().CurAmount = 1;
    const auto ammoIndex = std::exchange(farthestWeapon.AmmoIndex, static_cast<int16_t>(farthest->NumAmmoTypes() - 1));
    const int32_t attackType = std::exchange(pilot->CurTacOrder.AttackParams.Type, 3);
    CHECK(farthest->GetFireRange(ByDefault) < FanRange);
    pilot->CurTacOrder.AttackParams.Type = attackType;
    farthestWeapon.AmmoIndex = ammoIndex;
    farthest->AmmoTypeTotal.pop_back();
    ammunition = none;
    CHECK_EQ(farthest->GetFireRange(ByDefault), FanRange);

    // The PPC gone under way, the same order brings the rest to bear, also one stored at another long weapon's reach.
    constexpr float LostReach = 120.0f;
    pilot->OrderFireRange = LostReach;
    farthestWeapon.Disabled = 1;
    farthest->CalcLongestRangeWeapon();
    CHECK_EQ(farthest->GetFireRange(ByDefault), farthest->GetFireRange(Longest));
    CHECK(farthest->GetFireRange(ByDefault) < FanRange);
    CHECK(fight({farthest}).front() > 0);
}
