#include "stdafx.h"
#include "main/MCLogVehicle.h"
#include "logistics/MCPurProfile.h"
#include "main/MCLogisticsShared.h"
#include "object/MCMasterComponent.h"

MCLogVehicle::MCLogVehicle()
{
    PartType = 2;
}

MCLogVehicle::~MCLogVehicle()
{
    Inventory.reset();
}

auto MCLogVehicle::Copied() const -> std::shared_ptr<MCLogVehicle>
{
    auto copy = std::make_shared<MCLogVehicle>();
    static_cast<MCLogPartFacts&>(*copy) = *this;
    copy->Crew = Crew;
    copy->MaxMoveSpeed = MaxMoveSpeed;
    copy->CurInternalStructure = CurInternalStructure;
    copy->MaxArmorPoints = MaxArmorPoints;
    copy->CurArmorPoints = CurArmorPoints;
    copy->VehicleResourcePoints = VehicleResourcePoints;
    copy->BaseVehicleResourcePoints = BaseVehicleResourcePoints;
    copy->WeightClassName = WeightClassName;
    copy->ArmorClassName = ArmorClassName;
    copy->Inventory = Inventory->Copied();
    return copy;
}

auto MCLogVehicle::CalcVehicleCost() -> void
{
    VehicleResourcePoints = BaseVehicleResourcePoints;

    for (const std::shared_ptr<MCLogInventoryItem>& item : Inventory->Items)
    {
        VehicleResourcePoints += MasterComponentList[item->MasterID].ResourcePoints * item->Count;
    }
}

namespace
{
    /// <summary>Each location's armour left counts 60% of its share, at least 40% (release 12's SetBar).</summary>
    constexpr double ArmourShare = 0.6;
    constexpr double ArmourFloor = 0.4;
    /// <summary>The location SetBar counts whole when the vehicle has none (its maximum armour 0).</summary>
    constexpr size_t RearLocation = 4;
}

auto MCLogVehicle::CalcStatus() const -> double
{
    // The undamaged weapons' worth over all weapons' worth (whole without weapons).
    double working = 0.0;
    double total = 0.0;

    for (const std::shared_ptr<MCLogInventoryItem>& item : Inventory->Items)
    {
        const MCMasterComponent& component = MasterComponentList[item->MasterID];

        if (!IsWeapon(component.Form) || item->Stats.empty())
        {
            continue;
        }

        const int16_t value = WeaponWorth(component);

        for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
        {
            working += stat->Hits == 0 ? value : 0;
            total += value;
        }
    }

    const double firepower = total != 0.0 ? working / total : 1.0;
    const auto armour = [this](size_t location)
    { return static_cast<double>(CurArmorPoints[location]) / MaxArmorPoints[location] * ArmourShare + ArmourFloor; };

    // A vehicle without a rear location (its maximum none) counts it whole.
    const double rear = MaxArmorPoints[RearLocation] != 0 ? armour(RearLocation) : 1.0;
    return rear * armour(3) * armour(2) * armour(1) * armour(0) * firepower;
}

auto MCLogVehicle::LoadDescription(int32_t descIndex) -> void
{
    if (descIndex < 0 || !Description.empty())
    {
        return;
    }

    Description = LoadDescriptionText(DescIndex);
}
