#include "stdafx.h"
#include "logistics/MCCoopTrade.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCInventoryList.h"
#include "main/MCLogistics.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "object/MCMasterComponent.h"

namespace
{
    /// <summary>The most things one side's words name (MCCoopTrades::Words): a chat line's room.</summary>
    constexpr size_t MostNamed = 3;

    /// <summary>The one of <paramref name="things"/> numbered <paramref name="number"/>; none when there is none.</summary>
    template <class Thing>
    std::shared_ptr<Thing> Numbered(const std::vector<std::shared_ptr<Thing>>& things, uint32_t number)
    {
        const auto found = std::ranges::find(things, number, &Thing::SeatNumber);
        return number != 0 && found != things.end() ? *found : nullptr;
    }

    /// <summary>Whether <paramref name="side"/> names a thing in two of its lines.</summary>
    bool NamesTwice(const MCCoopTradeSide& side)
    {
        std::set<std::pair<MCCoopThing, uint32_t>> named;
        return !std::ranges::all_of(side.Things, [&named](const MCCoopTraded& thing)
                                    { return named.emplace(thing.Kind, thing.Thing).second; });
    }

    /// <summary>How many 'Mechs and vehicles <paramref name="side"/> hands over.</summary>
    int32_t UnitsOf(const MCCoopTradeSide& side)
    {
        return static_cast<int32_t>(
            std::ranges::count_if(side.Things, [](const MCCoopTraded& thing)
                                  { return thing.Kind == MCCoopThing::Mech || thing.Kind == MCCoopThing::Vehicle; }));
    }

    /// <summary>Whether a seat of <paramref name="holdings"/> can hand over <paramref name="gives"/> and take <paramref name="gets"/>.</summary>
    MCCoopTrades::MCWhyNot WhyNotSide(const MCCoopHoldings& holdings, const MCCoopTradeSide& gives,
                                      const MCCoopTradeSide& gets)
    {
        using MCCoopTrades::MCWhyNot;

        if (!MCCoopTrades::HasThings(holdings, gives))
        {
            return MCWhyNot::Gone;
        }

        const int64_t points = static_cast<int64_t>(holdings.Points()) - gives.Points + gets.Points;

        if (gives.Points < 0 || (gives.Points > 0 && gives.Points > holdings.Points()) ||
            points > std::numeric_limits<int32_t>::max())
        {
            return MCWhyNot::Points;
        }

        return MCCoopTrades::LacksRoom(holdings, gives, gets) ? MCWhyNot::Room : MCWhyNot::None;
    }

    /// <summary>What one side hands over, on its way to the other seat.</summary>
    struct MCOnTheWay
    {
        std::vector<std::shared_ptr<MCLogMech>> Mechs;
        std::vector<std::shared_ptr<MCLogVehicle>> Vehicles;
        std::vector<std::shared_ptr<MCLogWarrior>> MechWarriors;
        std::vector<std::pair<uint8_t, int32_t>> Parts;
        int32_t Points = 0;
    };

    /// <summary><paramref name="thing"/> out of <paramref name="list"/>, its number its old seat's no more.</summary>
    template <class Thing>
    std::shared_ptr<Thing> OutOf(std::vector<std::shared_ptr<Thing>>& list, const std::shared_ptr<Thing>& thing)
    {
        std::erase(list, thing);
        thing->SeatNumber = 0;
        return thing;
    }

    /// <summary>What <paramref name="side"/> names, out of <paramref name="company"/>.</summary>
    MCOnTheWay TakeOut(MCCoopCompany& company, const MCCoopTradeSide& side)
    {
        const MCCoopHoldings holdings(company);
        MCOnTheWay taken{.Points = side.Points};

        for (const MCCoopTraded& thing : side.Things)
        {
            switch (thing.Kind)
            {
                case MCCoopThing::Mech:
                    taken.Mechs.push_back(OutOf(company.MechList->Mechs, holdings.Mech(thing.Thing)));
                    break;
                case MCCoopThing::Vehicle:
                    taken.Vehicles.push_back(OutOf(company.VehicleList->Vehicles, holdings.Vehicle(thing.Thing)));
                    break;
                case MCCoopThing::MechWarrior:
                    taken.MechWarriors.push_back(
                        OutOf(company.WarriorList->Warriors, holdings.MechWarrior(thing.Thing)));
                    break;
                case MCCoopThing::Part:
                {
                    holdings.Part(thing.Thing)->Count -= thing.Count;
                    taken.Parts.emplace_back(static_cast<uint8_t>(thing.Thing), thing.Count);
                    break;
                }
            }
        }

        company.ResourcePoints -= side.Points;
        return taken;
    }

    /// <summary><paramref name="things"/> into <paramref name="company"/>'s spares, its rows and numbers given again.</summary>
    void PutIn(MCCoopCompany& company, MCOnTheWay things)
    {
        const MCCoopSeatInUse inUse(company);
        MCLogistics& logistics = *GlobalLog();

        for (std::shared_ptr<MCLogMech>& mech : things.Mechs)
        {
            logistics.MechList->AddMech(std::move(mech), true);
        }

        for (std::shared_ptr<MCLogVehicle>& vehicle : things.Vehicles)
        {
            logistics.VehicleList->AddVehicle(std::move(vehicle), true);
        }

        for (std::shared_ptr<MCLogWarrior>& pilot : things.MechWarriors)
        {
            // As one handed over in a mission: the shop is everyone's, and would offer their old seat a second of them.
            logistics.PurPilotList->SetPilotStatus(pilot->DescIndex, MCPurPilotData::Hired);
            logistics.WarriorList->AddWarrior(std::move(pilot), true);
        }

        for (const auto& [masterID, copies] : things.Parts)
        {
            MCMechBay::AddSpares(masterID, copies);
        }

        ResourcePoints += things.Points;
        logistics.ReorderMechs();
        logistics.ReorderVehicles();
        logistics.ReorderWarriors();
        logistics.NumberHoldings();
        logistics.GiveSeatNumbers();
    }
}

template <class Holder>
MCCoopHoldings::MCCoopHoldings(const Holder& of, int32_t points)
    : _Mechs(*of.MechList)
    , _ForceMechs(*of.ForceMechList)
    , _Vehicles(*of.VehicleList)
    , _ForceVehicles(*of.ForceVehicleList)
    , _MechWarriors(*of.WarriorList)
    , _Parts(*of.ComponentInventory)
    , _Points(points)
{
}

MCCoopHoldings::MCCoopHoldings(const MCCoopCompany& company) : MCCoopHoldings(company, company.ResourcePoints)
{
}

MCCoopHoldings MCCoopHoldings::InUse()
{
    return {*GlobalLog(), ResourcePoints};
}

std::shared_ptr<MCLogMech> MCCoopHoldings::Mech(uint32_t number) const
{
    return Numbered(_Mechs.Mechs, number);
}

std::shared_ptr<MCLogVehicle> MCCoopHoldings::Vehicle(uint32_t number) const
{
    return Numbered(_Vehicles.Vehicles, number);
}

std::shared_ptr<MCLogWarrior> MCCoopHoldings::MechWarrior(uint32_t number) const
{
    return Numbered(_MechWarriors.Warriors, number);
}

std::shared_ptr<MCLogInventoryItem> MCCoopHoldings::Part(uint32_t masterID) const
{
    const auto found = std::ranges::find_if(_Parts.Items, [masterID](const std::shared_ptr<MCLogInventoryItem>& item)
                                            { return item->MasterID == masterID; });
    return found != _Parts.Items.end() ? *found : nullptr;
}

int32_t MCCoopHoldings::Most(const MCCoopTraded& thing) const
{
    switch (thing.Kind)
    {
        case MCCoopThing::Mech:
        {
            const std::shared_ptr<MCLogMech> mech = Mech(thing.Thing);
            return mech != nullptr && !mech->Required && !mech->Assigned ? 1 : 0;
        }

        case MCCoopThing::Vehicle:
        {
            const std::shared_ptr<MCLogVehicle> vehicle = Vehicle(thing.Thing);
            return vehicle != nullptr && !vehicle->Required && !vehicle->Assigned ? 1 : 0;
        }

        case MCCoopThing::MechWarrior:
        {
            const std::shared_ptr<MCLogWarrior> pilot = MechWarrior(thing.Thing);
            return pilot != nullptr && !pilot->Assigned && pilot->Health > 0 ? 1 : 0;
        }

        case MCCoopThing::Part:
        {
            const std::shared_ptr<MCLogInventoryItem> part = Part(thing.Thing);
            return part != nullptr ? std::max(part->Count, 0) : 0;
        }
    }

    return 0;
}

std::string MCCoopHoldings::NameOf(const MCCoopTraded& thing) const
{
    switch (thing.Kind)
    {
        case MCCoopThing::Mech:
        {
            const std::shared_ptr<MCLogMech> mech = Mech(thing.Thing);
            return mech != nullptr ? mech->FileName : std::string();
        }

        case MCCoopThing::Vehicle:
        {
            const std::shared_ptr<MCLogVehicle> vehicle = Vehicle(thing.Thing);
            return vehicle != nullptr ? vehicle->FileName : std::string();
        }

        case MCCoopThing::MechWarrior:
        {
            const std::shared_ptr<MCLogWarrior> pilot = MechWarrior(thing.Thing);
            return pilot != nullptr ? pilot->Callsign : std::string();
        }

        case MCCoopThing::Part:
            return Part(thing.Thing) != nullptr ? std::string(MasterComponentList[thing.Thing].Name) : std::string();
    }

    return {};
}

int32_t MCCoopHoldings::Units() const
{
    return _Mechs.GetMechCount() + _ForceMechs.GetMechCount() + _Vehicles.GetVehicleCount() +
           _ForceVehicles.GetVehicleCount();
}

MCCoopTrades::MCWhyNot MCCoopTrades::WhyNot(const MCCoopTrade& trade, const MCCoopHoldings& from,
                                            const MCCoopHoldings& to)
{
    if ((trade.Gives.Empty() && trade.Asks.Empty()) || NamesTwice(trade.Gives) || NamesTwice(trade.Asks))
    {
        return MCWhyNot::Nothing;
    }

    const MCWhyNot why = WhyNotSide(from, trade.Gives, trade.Asks);
    return why != MCWhyNot::None ? why : WhyNotSide(to, trade.Asks, trade.Gives);
}

bool MCCoopTrades::HasThings(const MCCoopHoldings& holdings, const MCCoopTradeSide& gives)
{
    return std::ranges::all_of(gives.Things, [&holdings](const MCCoopTraded& thing)
                               { return thing.Count >= 1 && holdings.Most(thing) >= thing.Count; });
}

bool MCCoopTrades::LacksRoom(const MCCoopHoldings& holdings, const MCCoopTradeSide& gives, const MCCoopTradeSide& gets)
{
    // (A seat past the limit already, from salvage, can still hand units over, or as many as it gets.)
    const int32_t more = UnitsOf(gets) - UnitsOf(gives);
    return more > 0 && holdings.Units() + more > MaxUnits();
}

void MCCoopTrades::Do(const MCCoopTrade& trade, MCCoopCompany& from, MCCoopCompany& to)
{
    // Both out before either is in: a part both hand over, or a number both have, is told apart.
    MCOnTheWay given = TakeOut(from, trade.Gives);
    MCOnTheWay asked = TakeOut(to, trade.Asks);
    PutIn(to, std::move(given));
    PutIn(from, std::move(asked));
}

std::string MCCoopTrades::Words(const MCCoopTradeSide& side, const MCCoopHoldings& holdings)
{
    std::vector<std::string> words;

    for (const MCCoopTraded& thing : side.Things | std::views::take(MostNamed))
    {
        const std::string name = holdings.NameOf(thing);
        words.push_back(thing.Count > 1 ? std::format("{} x{}", name, thing.Count) : name);
    }

    if (side.Things.size() > MostNamed)
    {
        words.push_back(std::format("{} more", side.Things.size() - MostNamed));
    }

    if (side.Points > 0)
    {
        words.push_back(std::format("{} RP", MCGroupedPoints(side.Points)));
    }

    std::string line;

    for (const std::string& word : words)
    {
        line += line.empty() ? word : ", " + word;
    }

    return line;
}
