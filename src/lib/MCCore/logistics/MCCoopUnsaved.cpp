#include "stdafx.h"
#include "logistics/MCCoopUnsaved.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCMechBay.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"

#include <algorithm>

namespace
{
    /// <summary>The thing numbered <paramref name="number"/> in <paramref name="force"/>, else in <paramref name="spares"/>; none when in neither.</summary>
    template <class Thing>
    std::shared_ptr<Thing> Numbered(const std::vector<std::shared_ptr<Thing>>& force,
                                    const std::vector<std::shared_ptr<Thing>>& spares, uint32_t number)
    {
        for (const std::vector<std::shared_ptr<Thing>>* list : {&force, &spares})
        {
            if (const auto found = std::ranges::find(*list, number, &Thing::SeatNumber); found != list->end())
            {
                return *found;
            }
        }

        return nullptr;
    }

    /// <summary><paramref name="mech"/>'s engine damage (0 with no engine), as MCLogMech::TakeArrivalState reads it.</summary>
    uint8_t EngineHits(const MCLogMech& mech)
    {
        const std::shared_ptr<MCLogInventoryStat> engine =
            mech.Inventory != nullptr ? MCMechBay::EngineOf(mech) : nullptr;
        return engine != nullptr ? engine->Hits : 0;
    }

    /// <summary>
    /// Whether <paramref name="mech"/> could have arrived as <paramref name="arrived"/> says: nothing then past what it has
    /// (the planning only mends, and the sliders take back no further than it).
    /// </summary>
    bool CouldHaveArrived(const MCLogMech& mech, const MCLogMech::ArrivalState& arrived)
    {
        const auto under = [](const auto& then, const auto& now)
        {
            return std::ranges::equal(then, now, [](int32_t had, const MCLogMech::ArmorPoints& points)
                                      { return had <= points.CurArmor; });
        };

        return under(arrived.Armor, mech.Armor) && under(arrived.Internals, mech.Internals) &&
               arrived.EngineHits >= EngineHits(mech);
    }
}

namespace
{
    void Give(const MCCoopUnsaved::MCMech& of, MCLogMech& mech)
    {
        mech.BaseResourcePoints = of.Price;
        mech.ChassisBR = of.Rating;
        mech.Arrived = of.Arrived;
        mech.RepairSliders = of.Sliders;
        // (What it sells for is worked out as it's offered: MCStore::Offer.)
        mech.CalcBR();
    }

    void Give(const MCCoopUnsaved::MCVehicle& of, MCLogVehicle& vehicle)
    {
        vehicle.BaseVehicleResourcePoints = of.Price;
        vehicle.CalcVehicleCost();
    }
}

void MCCoopUnsaved::GiveTo(MCLogMech& mech) const
{
    if (const auto of = std::ranges::find(Mechs, mech.SeatNumber, &MCMech::Number);
        of != Mechs.end() && CouldHaveArrived(mech, of->Arrived))
    {
        Give(*of, mech);
    }
}

void MCCoopUnsaved::GiveTo(MCLogVehicle& vehicle) const
{
    if (const auto of = std::ranges::find(Vehicles, vehicle.SeatNumber, &MCVehicle::Number); of != Vehicles.end())
    {
        Give(*of, vehicle);
    }
}

MCCoopUnsaved MCCoopUnsaved::Of(const MCCoopCompany& company)
{
    MCCoopUnsaved unsaved;

    for (const MCLogMechList* list : {company.ForceMechList.get(), company.MechList.get()})
    {
        for (const std::shared_ptr<MCLogMech>& mech : list->Mechs)
        {
            unsaved.Mechs.push_back({.Number = mech->SeatNumber,
                                     .Price = mech->BaseResourcePoints,
                                     .Rating = mech->ChassisBR,
                                     .Arrived = mech->Arrived,
                                     .Sliders = mech->RepairSliders});
        }
    }

    for (const MCLogVehicleList* list : {company.ForceVehicleList.get(), company.VehicleList.get()})
    {
        for (const std::shared_ptr<MCLogVehicle>& vehicle : list->Vehicles)
        {
            unsaved.Vehicles.push_back({.Number = vehicle->SeatNumber, .Price = vehicle->BaseVehicleResourcePoints});
        }
    }

    return unsaved;
}

void MCCoopUnsaved::GiveTo(const MCCoopCompany& company) const
{
    for (const MCMech& of : Mechs)
    {
        const std::shared_ptr<MCLogMech> mech =
            Numbered(company.ForceMechList->Mechs, company.MechList->Mechs, of.Number);

        if (mech == nullptr || !CouldHaveArrived(*mech, of.Arrived))
        {
            SDL_Log(
                "Co-op: a seat's 'Mech number %u isn't as its state says (%s): what its save doesn't say is left out",
                of.Number, mech == nullptr ? "not in its image" : "arrived with more than it has");
            continue;
        }

        Give(of, *mech);
    }

    for (const MCVehicle& of : Vehicles)
    {
        if (const std::shared_ptr<MCLogVehicle> vehicle =
                Numbered(company.ForceVehicleList->Vehicles, company.VehicleList->Vehicles, of.Number);
            vehicle != nullptr)
        {
            Give(of, *vehicle);
        }
        else
        {
            SDL_Log("Co-op: a seat's vehicle number %u isn't in its image: its price is left out", of.Number);
        }
    }
}
