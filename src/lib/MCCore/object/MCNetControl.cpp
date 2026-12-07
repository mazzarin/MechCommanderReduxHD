#include "stdafx.h"
#include "object/MCNetControl.h"
#include "object/MCBattleMech.h"
#include "object/MCBattleMechType.h"
#include "object/MCElemental.h"
#include "object/MCGroundVehicle.h"
#include "object/MCGroundVehicleType.h"
#include "object/MCMechControlData.h"
#include "object/MCMechWarrior.h"

namespace
{
    /// <summary>The most wounds a pilot can take and still drive (a sixth knocks it out).</summary>
    constexpr float MostWoundsDriving = 6.0f;

    /// <summary>
    /// A remote vehicle's or Elemental's frame: the received weapon fire, critical hit and radio chunks, then, while it
    /// can move, its pilot's alarms and <paramref name="move"/> (its network movement); a unit shutting down or
    /// disabled this frame moves once more, to stop.
    /// </summary>
    /// <returns>1.</returns>
    int32_t UpdateNetMover(MCMover& mover, const std::weak_ptr<MCMechWarrior>& pilot, const std::function<void()>& move)
    {
        if (mover.GetAwake())
        {
            mover.UpdateWeaponFireChunks(1);
            mover.UpdateCriticalHitChunks(1);
            mover.UpdateRadioChunks(1);

            if (!mover.IsDisabled() && pilot.lock()->Wounds < MostWoundsDriving)
            {
                pilot.lock()->CheckAlarms();
                move();
                return 1;
            }

            if (mover.ShutDownThisFrame || mover.DisableThisFrame)
            {
                move();
            }
        }

        return 1;
    }
}

MCMechNetControl::MCMechNetControl(MCGameObject& mech)
    : MCControl(mech.WeakAs<MCGameObject>())
    , Pilot(mech.GetPilot())
    , DynamicsType(static_cast<MCBattleMechType&>(*mech.GetObjectType()).DynamicsType)
{
}

auto MCMechNetControl::Update() -> int32_t
{
    auto& data = static_cast<MCMechControlData&>(*ControlData);
    data.Reset();
    auto mech = std::static_pointer_cast<MCBattleMech>(LockObject(Me));

    if (mech->GetAwake())
    {
        if (mech->LeftArmBlownThisFrame)
        {
            mech->LeftArmBlownThisFrame = false;
            data.BlowLeftArm = 1;
        }

        if (mech->RightArmBlownThisFrame)
        {
            mech->RightArmBlownThisFrame = false;
            data.BlowRightArm = 1;
        }

        mech->UpdateWeaponFireChunks(1);
        mech->UpdateCriticalHitChunks(1);
        mech->UpdateRadioChunks(1);

        if (!mech->IsDisabled() && Pilot.lock()->Wounds < 6.0f && Pilot.lock()->Status != 3 &&
            Pilot.lock()->Status != 5 && Pilot.lock()->Status != 6)
        {
            Pilot.lock()->CheckAlarms();
            mech->NetUpdateMovement();
            return 1;
        }

        if (mech->ShutDownThisFrame || mech->DisableThisFrame)
        {
            mech->NetUpdateMovement();
        }
    }

    return 1;
}

MCGroundVehicleNetControl::MCGroundVehicleNetControl(MCGameObject& vehicle)
    : MCControl(vehicle.WeakAs<MCGameObject>())
    , Pilot(vehicle.GetPilot())
    , DynamicsType(static_cast<MCGroundVehicleType&>(*vehicle.GetObjectType()).DynamicsType)
{
}

auto MCGroundVehicleNetControl::Update() -> int32_t
{
    ControlData->Reset();
    auto vehicle = std::static_pointer_cast<MCGroundVehicle>(LockObject(Me));
    return UpdateNetMover(*vehicle, Pilot, [&vehicle] { vehicle->NetUpdateMovement(); });
}

MCElementalNetControl::MCElementalNetControl(MCGameObject& elemental)
    : MCControl(elemental.WeakAs<MCGameObject>()), Pilot(elemental.GetPilot())
{
}

auto MCElementalNetControl::Update() -> int32_t
{
    ControlData->Reset();
    auto elemental = std::static_pointer_cast<MCElemental>(LockObject(Me));
    return UpdateNetMover(*elemental, Pilot, [&elemental] { elemental->NetUpdateMovement(); });
}
