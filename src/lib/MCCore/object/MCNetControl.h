#pragma once

#include "object/MCControl.h"

class MCMechWarrior;

/// <summary>
/// A remote player's mech in a network game: the pilot's alarms run here, but movement and weapons come from the
/// network chunks.
/// </summary>
/// <remarks>Original source: <c>object\netctrl.cpp</c>, <c>object\netctrl.h</c>.</remarks>
class MCMechNetControl : public MCControl
{
public:
    /// <summary>Controls <paramref name="mech"/>, remembering its pilot and its type's dynamics type.</summary>
    explicit MCMechNetControl(MCGameObject& mech);

    /// <summary>
    /// Resets the control data, passes a blown arm on, applies the received weapon fire, critical hit and radio
    /// chunks, then checks a conscious pilot's alarms and runs the mech's network movement.
    /// </summary>
    /// <returns>1.</returns>
    int32_t Update() override;
    uint32_t GetControlClass() override { return 3; }

    /// <summary>The mech's pilot.</summary>
    std::weak_ptr<MCMechWarrior> Pilot;
    /// <summary>The mech type's dynamics type.</summary>
    std::shared_ptr<MCDynamicsType> DynamicsType;
};

/// <summary>A remote player's ground vehicle in a network game.</summary>
/// <remarks>Original source: <c>object\netctrl.cpp</c>, <c>object\netctrl.h</c>.</remarks>
class MCGroundVehicleNetControl : public MCControl
{
public:
    /// <summary>Controls <paramref name="vehicle"/>, remembering its pilot and its type's dynamics type.</summary>
    explicit MCGroundVehicleNetControl(MCGameObject& vehicle);

    /// <summary>As <see cref="MCMechNetControl::Update"/>, without the arms or the pilot state check.</summary>
    /// <returns>1.</returns>
    int32_t Update() override;
    uint32_t GetControlClass() override { return 3; }

    /// <summary>The vehicle's pilot.</summary>
    std::weak_ptr<MCMechWarrior> Pilot;
    /// <summary>The vehicle type's dynamics type.</summary>
    std::shared_ptr<MCDynamicsType> DynamicsType;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Who decides what"): a co-op host's Elemental on a guest's game.
/// 1998's multiplayer never networked Elementals; a guest's start file gives the mission's units this control (the
/// host's game runs them), as the vehicle's.
/// </summary>
class MCElementalNetControl : public MCControl
{
public:
    /// <summary>Controls <paramref name="elemental"/>, remembering its pilot.</summary>
    explicit MCElementalNetControl(MCGameObject& elemental);

    /// <summary>As <see cref="MCGroundVehicleNetControl::Update"/>.</summary>
    /// <returns>1.</returns>
    int32_t Update() override;
    uint32_t GetControlClass() override { return 3; }

    /// <summary>The Elemental's pilot.</summary>
    std::weak_ptr<MCMechWarrior> Pilot;
};
