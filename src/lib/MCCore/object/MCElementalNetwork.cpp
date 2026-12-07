#include "stdafx.h"
#include "object/MCElemental.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "mission/MCCoopIds.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMechWarrior.h"

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): 1998's multiplayer never sent an Elemental's
// moves or status (the mover's empty chunks). In co-op the host's go to the guests, as a vehicle's: its path's steps,
// its target, its jumps and whether it rides in its carrier. Outside co-op nothing changes.

auto MCElemental::BuildStatusChunk() -> int32_t
{
    if (!MCCoopIds::InForce())
    {
        return 0;
    }

    StatusChunk.Reset();
    StatusChunk.BodyState = InTransport() != 0 ? InCarrierBodyState : 0;

    if (Pilot.lock() != nullptr)
    {
        if (InJump)
        {
            SetStatusChunkJump(JumpGoal);
        }
        else
        {
            SetStatusChunkTarget(" Elemental.buildStatusChunk: bad target type ");
        }
    }

    PackStatusChunk(" BAD status chunk in elemental: save stchunk.dbg file! ");
    return 0;
}

auto MCElemental::HandleStatusChunk(int32_t updateAge, uint32_t chunk) -> int32_t
{
    if (!MCCoopIds::InForce() || !TakeStatusChunk(chunk) || Pilot.lock() == nullptr)
    {
        return 0;
    }

    // Out of its carrier where the host's is: the move chunk (handled first) starts at its cell.
    if (InTransport() != 0 && StatusChunk.BodyState != InCarrierBodyState)
    {
        const MCMovePath& path = Pilot.lock()->GetMovePath();
        MCVector3D place = path.NumStepsWhenNotPaused > 0 ? path.StepList[0].Destination : GetPosition();
        place.Z = GameMap().GetTerrainElevation(place);
        LeaveCarrier(place);
    }

    return 0;
}

auto MCElemental::BuildMoveChunk() -> int32_t
{
    if (!MCCoopIds::InForce())
    {
        return 0;
    }

    constexpr std::string_view badChunk = " Bad elemental movechunk: save mvchunk.dbg file! ";

    if (InJump)
    {
        // In the air: where it lands (the status chunk carries the jump).
        MoveChunk.Reset();
        MoveChunk.Build(*this, JumpGoal);
        PackMoveChunk(badChunk);
    }
    else
    {
        BuildPathMoveChunk(badChunk);
    }

    return 0;
}

auto MCElemental::HandleMoveChunk(uint32_t chunk) -> int32_t
{
    if (MCCoopIds::InForce())
    {
        FollowMoveChunk(chunk);
    }

    return 0;
}

auto MCElemental::LeaveCarrier(MCVector3D place) -> void
{
    if (const auto carrier = std::dynamic_pointer_cast<MCGroundVehicle>(LockObject(Transport)); carrier != nullptr)
    {
        for (std::weak_ptr<MCMover>& slot : carrier->Elementals)
        {
            if (LockObject(slot).get() == this)
            {
                slot.reset();
            }
        }
    }

    Transport.reset();
    SetPosition(place);
}
