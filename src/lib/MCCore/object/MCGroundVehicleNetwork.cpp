#include "stdafx.h"
#include "object/MCGroundVehicle.h"
#include "ai/MCTacticalOrder.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCAIControl.h"
#include "object/MCArtillery.h"
#include "object/MCArtilleryType.h"
#include "object/MCArtilleryChunk.h"
#include "object/MCCameraDrone.h"
#include "object/MCCameraDroneType.h"
#include "object/MCBuilding.h"
#include "object/MCBuildingType.h"
#include "object/MCBuildingMarines.h"
#include "object/MCObjectDrawing.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMiscTerrainObjectType.h"
#include "object/MCBullet.h"
#include "object/MCBulletType.h"
#include "object/MCCollisionSystem.h"
#include "object/MCExplosion.h"
#include "object/MCExplosionType.h"
#include "object/MCMoverGroup.h"
#include "object/MCGroundVehicleControlData.h"
#include "object/MCJet.h"
#include "object/MCJetType.h"
#include "object/MCLaser.h"
#include "object/MCLaserType.h"
#include "object/MCMechGameSystem.h"
#include "object/MCProjectileLaser.h"
#include "object/MCProjectileLaserType.h"
#include "object/MCNetControl.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectQueue.h"
#include "object/MCSmoke.h"
#include "object/MCSmokeType.h"
#include "object/MCEffectSystem.h"
#include "object/MCMechWarrior.h"
#include "sound/MCSoundSystem.h"
#include "object/MCObjectType.h"
#include "object/MCWeaponChunkDebug.h"
#include "object/MCWeaponShotInfo.h"

auto MCGroundVehicle::NetUpdateMovement() -> void
{
    auto& controlData = static_cast<MCGroundVehicleControlData&>(*Control->ControlData);
    MCMovePath& path = Pilot.lock()->GetMovePath();
    std::optional<MCVector3D> destination = path.CurrentDestination();

    if (path.CurStep == path.NumSteps - 1 && destination &&
        static_cast<float>(DistanceFrom(*destination)) < MoveMarginOfError[1])
    {
        // At the end of the path: stop once the server says the vehicle has.
        GetBodyState();

        if (StatusChunk.BodyState == 0)
        {
            Pilot.lock()->ClearMoveOrders();
            controlData.Throttle = 0;
        }
    }

    if (DisableThisFrame != 0)
    {
        DisableThisFrame = false;
        ShutDownThisFrame = false;
        StartUpThisFrame = false;
        Status = 1;
        controlData.Throttle = 0;
        return;
    }

    if (ShutDownThisFrame != 0)
    {
        controlData.Throttle = 0;
        ShutDownThisFrame = false;
        StartUpThisFrame = false;
        Status = 5;
        return;
    }

    if (StartUpThisFrame != 0)
    {
        controlData.Throttle = 100;
        StartUpThisFrame = false;
        Status = 0;
        return;
    }

    if (IsCaptured() != 0 || IsDisabled() != 0)
    {
        controlData.Throttle = 0;
        return;
    }

    if (EngineBlowTime > -1.0f)
    {
        return;
    }

    float newRotatePerSec = static_cast<float>(PivotTo());

    if (newRotatePerSec != 0.0f)
    {
        return;
    }

    int32_t minThrottle = -100;
    int32_t maxThrottle = 100;
    char newRotate = 0;
    char newThrottleSetting = 0;
    MCMoveState newMoveState = MCMoveState::NoChange;
    CalcThrottleLimits(minThrottle, maxThrottle);
    UpdateMoveStateGoal();
    NetUpdateMovePath(newRotate, newThrottleSetting, newRotatePerSec, newMoveState, minThrottle, maxThrottle);

    if (newMoveState != MCMoveState::NoChange)
    {
        Pilot.lock()->MoveOrders.MoveState = newMoveState;
    }

    SetControlSettings(newRotate, newThrottleSetting, newRotatePerSec, minThrottle, maxThrottle);
    UpdateTurret(newRotatePerSec);
}

auto MCGroundVehicle::BuildStatusChunk() -> int32_t
{
    StatusChunk.Reset();
    const int32_t bodyState = GetBodyState();
    StatusChunk.BodyState = bodyState < 0 || bodyState > 3 ? 0 : static_cast<uint32_t>(bodyState);
    SetStatusChunkTarget(" GroundVehicle.buildStatusChunk: bad target object class ");
    StatusChunk.EjectOrderGiven = EjectOrderGiven;
    PackStatusChunk(" BAD Statuschunk: save stchunk.dbg file! ");
    return 0;
}

auto MCGroundVehicle::HandleStatusChunk(int32_t updateAge, uint32_t chunk) -> int32_t
{
    if (!TakeStatusChunk(chunk) || Pilot.lock() == nullptr)
    {
        return 0;
    }

    if (EjectOrderGiven == 0 && StatusChunk.EjectOrderGiven != 0)
    {
        EjectOrderGiven = 1;
        HandleEjection();
    }

    return 0;
}

auto MCGroundVehicle::BuildMoveChunk() -> int32_t
{
    BuildPathMoveChunk(" Bad gvehicl movechunk: save mvchunk.dbg file! ");
    return 0;
}

auto MCGroundVehicle::HandleMoveChunk(uint32_t chunk) -> int32_t
{
    FollowMoveChunk(chunk);
    return 0;
}
