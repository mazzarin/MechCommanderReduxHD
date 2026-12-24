#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCViewWindow.h"
#include "main/MCMissionGlobals.h"
#include "object/MCForces.h"
#include "object/MCGate.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "object/MCPotentialContact.h"
#include "object/MCTeam.h"
#include "object/MCVertexPlacement.h"
#include "platform/MCRenderer.h"
#include "sprite/MCPUAppearance.h"
#include "terrain/MCTerrain.h"

// A gate on the battlefield against what stands in it.

namespace
{
    /// <summary>A kind of gate: its object type, and which way its nearer post stands on the screen.</summary>
    struct MCGateOf
    {
        int32_t Type;
        const char* Name;
        bool NearLeft;
    };

    /// <summary>Every gate the game has: the Inner Sphere's two sizes each way it's seen, the clans' two both ways.</summary>
    constexpr auto Gates = std::to_array<MCGateOf>({
        {0x284, "egate", true},
        {0x285, "ngate", false},
        {0x286, "sgate", false},
        {0x287, "wgate", true},
        {0x2b2, "whgate", true},
        {0x2b3, "ehgate", true},
        {0x2b4, "nhgate", false},
        {0x2b5, "shgate", false},
        {0x403, "xgate_EW", true},
        {0x404, "xgate_NS", false},
        {0x405, "xgate_hvy_EW", true},
        {0x406, "xgate_hvy_NS", false},
    });

    /// <summary>
    /// A gate's picture from its middle (pixels): its opening reaches this far to either side at least, and its posts'
    /// bases are at least as far out as the second.
    /// </summary>
    constexpr int32_t OpeningReach = 20;
    constexpr int32_t PostReach = 34;
    /// <summary>How fast the line between a gate's posts falls on the screen, and where its middle is (pixels).</summary>
    constexpr float LineSlope = 0.5f;
    constexpr float LineMiddle = -5.0f;

    using MCPicture = std::vector<uint8_t>;

    /// <summary>The world's picture as the battle, paused, is drawn now.</summary>
    MCPicture Picture()
    {
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        const std::span<const uint8_t> pixels = MCMainView()->WorldWindow->Bytes();
        return {pixels.begin(), pixels.end()};
    }

    /// <summary>The ground's tile <paramref name="at"/> is on.</summary>
    MCVertexCell CellAt(const MCVector3D& at)
    {
        const int32_t half = MCTerrain::VerticesBlockSide * MCTerrain::BlocksMapSide / 2;
        return {.Row = half - static_cast<int32_t>(std::ceil(at.Y / MCTerrain::MetersPerVertex)),
                .Col = half + static_cast<int32_t>(std::floor(at.X / MCTerrain::MetersPerVertex))};
    }

    /// <summary>Puts <paramref name="gate"/> on <paramref name="cell"/>.</summary>
    void PlaceGate(MCGate& gate, const MCVertexCell& cell)
    {
        const int32_t side = MCTerrain::VerticesBlockSide;
        MCVector2D offset(0.0f, 0.0f);
        MCVector2D numbers(static_cast<float>(cell.Row % side * side + cell.Col % side),
                           static_cast<float>(cell.Row / side * MCTerrain::BlocksMapSide + cell.Col / side));
        gate.SetTerrainPosition(offset, numbers);
    }

    /// <summary>Stands <paramref name="mover"/> on the ground at the world's picture's <paramref name="spot"/>.</summary>
    void StandAt(MCMover& mover, const MCVector2D& spot)
    {
        MCVector3D at;
        Eye()->InverseProject(spot, at);
        at.Z = MCTerrain::GetTerrainElevation(at);
        mover.SetPosition(at);
    }

    /// <summary>How many pixels were looked at, and how many of them were right.</summary>
    struct MCPixelCount
    {
        int32_t All = 0;
        int32_t Right = 0;

        void Add(bool right)
        {
            All++;
            Right += right ? 1 : 0;
        }

        /// <summary>All but a few on an edge.</summary>
        bool MostlyRight() const { return Right * 20 >= All * 19; }
    };

    /// <summary>
    /// What shows of a unit and a gate together: the unit whole in the opening and before the far post, the near post
    /// before the unit, the gate wherever the unit isn't; and the gate before the unit wherever it's drawn (a shut one).
    /// </summary>
    struct MCThrough
    {
        MCPixelCount Opening;
        MCPixelCount FarPost;
        MCPixelCount NearPost;
        MCPixelCount Around;
        MCPixelCount Behind;
    };

    /// <summary>
    /// <paramref name="both"/>, a unit and a gate with its middle at <paramref name="middle"/>, held to the unit alone,
    /// the gate alone and neither.
    /// </summary>
    MCThrough Compare(const MCPicture& both, const MCPicture& unit, const MCPicture& gate, const MCPicture& neither,
                      const MCVector2D& middle, bool nearLeft)
    {
        const int32_t width = MCMainView()->WorldWidth();
        MCThrough through;

        for (size_t at = 0; at < both.size(); at++)
        {
            const bool gateHere = gate[at] != neither[at];

            if (unit[at] == neither[at])
            {
                if (gateHere)
                {
                    through.Around.Add(both[at] == gate[at]);
                }

                continue;
            }

            if (gateHere)
            {
                through.Behind.Add(both[at] == gate[at]);
            }

            const auto across = static_cast<int32_t>(at) % width - static_cast<int32_t>(middle.X);
            const bool nearSide = (across < 0) == nearLeft;

            if (std::abs(across) <= OpeningReach)
            {
                through.Opening.Add(both[at] == unit[at]);
            }
            else if (std::abs(across) >= PostReach && gateHere)
            {
                (nearSide ? through.NearPost : through.FarPost).Add(both[at] == (nearSide ? gate[at] : unit[at]));
            }
        }

        return through;
    }
}

/// <summary>
/// A unit in an open gate is drawn over the gate's floor, before its far post and behind its near one, a 'Mech and a
/// vehicle, in every kind and heading of gate, open or destroyed; so is an enemy's wreck, but for the far post. A shut one
/// is drawn as before, its doors before what's behind them. Red before (1998's own order, the whole gate drawn as standing
/// at its middle): a unit in the half of the opening behind the middle went under the floor, and a wreck wherever it lay.
/// </summary>
TEST_CASE_ISOLATED("gates: a unit in an open gate is drawn over its floor and between its posts")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t OpenFrames = 90;
    // Tiles across the map past the view.
    constexpr int32_t OutOfView = 40;
    // Where the units stand along the line between the posts (pixels across from the middle), and how far behind or
    // before it.
    constexpr auto Along = std::to_array<int32_t>({-26, 0, 26});
    constexpr auto Behind = std::to_array<int32_t>({-8, 6});
    // On its way in or out at the far side: its middle past the floor's edge there, its near end still over the floor.
    constexpr int32_t PastFloor = -28;
    // At most this many of its pixels there are the gate's: a post's edge.
    constexpr int32_t PostEdge = 8;

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(MCBusyBattle::StageSegment));
    const std::shared_ptr<MCMover> mech = GetMoverFromPartId(MCMover::FirstPartId);
    REQUIRE(mech != nullptr);
    std::vector<std::shared_ptr<MCMover>> vehicles;

    for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(part);

        if (mover != nullptr && mover->ObjectClass == MCObjectClass::GroundVehicle && mover->IsDestroyed() == 0)
        {
            vehicles.push_back(mover);
        }
    }

    REQUIRE(vehicles.size() >= 2);
    const std::shared_ptr<MCMover>& vehicle = vehicles[0];
    // The player's own, so it shows.
    vehicle->Alignment = HomeTeam()->Alignment;
    // An enemy's wreck, which the player sees: 1998 draws one behind the living (MCGroundVehicle::Render).
    constexpr int32_t DestroyedStatus = 2;
    const std::shared_ptr<MCMover>& wreck = vehicles[1];
    REQUIRE(wreck->Alignment != HomeTeam()->Alignment);
    wreck->Status = DestroyedStatus;
    const MCVector3D start = mech->GetPosition();
    const std::array garages{vehicle->GetPosition(), wreck->GetPosition()};
    MCVector3D look = start;
    Eye()->ChangeTarget(nullptr, false);
    Eye()->SetPosition(look);
    const MCVertexCell cell = CellAt(start);
    const MCVertexCell away{.Row = cell.Row, .Col = cell.Col > OutOfView ? cell.Col - OutOfView : cell.Col + OutOfView};

    for (const MCGateOf& kind : Gates)
    {
        MCTest::Scope kindScope(kind.Name);
        const auto gate = std::static_pointer_cast<MCGate>(AddToDefaultList(CreateObject(kind.Type)));
        REQUIRE(gate != nullptr);
        PlaceGate(*gate, cell);
        gate->Alignment = 1;
        // The units out of the way: the spot is the gate's.
        MCVector3D aside(start.X + 600.0f, start.Y, start.Z);
        mech->SetPosition(aside);
        // Locked, or it opens for whoever is near.
        gate->LockedClosed = true;

        for (int32_t frame = 0; frame < OpenFrames; frame++)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        REQUIRE(gate->IsClosed);
        const auto pictures = [&](const std::string& shot, const std::shared_ptr<MCMover>& unit, const MCVector2D& spot,
                                  const MCVector2D& middle)
        {
            const MCVector3D home = unit->GetPosition();
            MCVector3D back = home;
            const MCPicture gateAlone = Picture();
            StandAt(*unit, spot);
            const MCPicture both = Picture();

            if (!shot.empty())
            {
                MCScreenInput::SaveShot(shot, MCScreenInput::ScreenHash());
            }

            PlaceGate(*gate, away);
            const MCPicture unitAlone = Picture();
            unit->SetPosition(back);
            const MCPicture neither = Picture();
            PlaceGate(*gate, cell);
            return Compare(both, unitAlone, gateAlone, neither, middle, kind.NearLeft);
        };

        for (const std::string_view state : {"shut", "open", "destroyed"})
        {
            MCTest::Scope stateScope(state);

            if (state == "open")
            {
                gate->LockedClosed = false;
                gate->BlownOpen = true;

                for (int32_t frame = 0; frame < OpenFrames && !gate->IsOpen; frame++)
                {
                    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
                }

                REQUIRE(gate->IsOpen);
            }
            else if (state == "destroyed")
            {
                gate->DestroyGate(true);
            }

            GamePaused = true;
            const std::shared_ptr<MCPotentialContact> contact = wreck->PotentialContact.lock();
            REQUIRE(contact != nullptr);
            contact->ContactStatus[static_cast<size_t>(HomeTeam()->Id)] = MCContactStatus::Visual;
            Picture();
            const MCVector2D middle = gate->Appearance->GetScreenPos();

            if (state == "shut")
            {
                // Behind its doors, a unit is hidden by them.
                const MCThrough through = pictures(std::format("gate_{}_shut", kind.Name), mech,
                                                   middle + MCVector2D(0.0f, LineMiddle - 12.0f), middle);
                CHECK(through.Behind.All > 0);
                CHECK(through.Behind.MostlyRight());
                CHECK(through.Around.All > 0);
                CHECK(through.Around.MostlyRight());
                GamePaused = false;
                continue;
            }

            for (const auto& [unit, name] :
                 {std::pair(mech, "mech"), std::pair(vehicle, "vehicle"), std::pair(wreck, "wreck")})
            {
                MCTest::Scope unitScope(name);
                const MCThrough leaving =
                    pictures("", unit, middle + MCVector2D(0.0f, LineMiddle + static_cast<float>(PastFloor)), middle);
                MCTest::Scope leavingScope(
                    std::format("past the floor, {} of {} pixels right", leaving.Opening.Right, leaving.Opening.All));
                CHECK(leaving.Opening.All > 0);
                CHECK(leaving.Opening.All - leaving.Opening.Right <= PostEdge);

                for (const int32_t along : Along)
                {
                    for (const int32_t behind : Behind)
                    {
                        MCTest::Scope spotScope(std::format("{} along, {} down", along, behind));
                        const auto across = static_cast<float>(along);
                        const float line = LineMiddle + across * (kind.NearLeft ? -LineSlope : LineSlope);
                        const MCVector2D spot = middle + MCVector2D(across, line + static_cast<float>(behind));
                        const std::string shot =
                            along == 0 && behind < 0 ? std::format("gate_{}_{}_{}", kind.Name, state, name) : "";
                        const MCThrough through = pictures(shot, unit, spot, middle);
                        CHECK(through.Opening.All > 0);
                        CHECK(through.Opening.MostlyRight());
                        // (A wreck is behind what stands about it: the far post too.)
                        CHECK((unit == wreck || through.FarPost.MostlyRight()));
                        CHECK(through.NearPost.MostlyRight());
                        CHECK(through.Around.All > 0);
                        CHECK(through.Around.MostlyRight());
                        // The one beside a post is before it or behind it.
                        const bool nearSide = (along < 0) == kind.NearLeft;
                        CHECK(along == 0 || (nearSide ? through.NearPost : through.FarPost).All > 0);
                    }
                }
            }

            GamePaused = false;
        }

        for (size_t at = 0; at < garages.size(); at++)
        {
            MCVector3D parked = garages[at];
            vehicles[at]->SetPosition(parked);
        }

        PlaceGate(*gate, away);
    }

    MCVector3D back = start;
    mech->SetPosition(back);
}
