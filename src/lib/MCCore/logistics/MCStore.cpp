#include "stdafx.h"
#include "logistics/MCStore.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "network/MCMultiPlayer.h"
#include "object/MCMasterComponent.h"
#include "main/MCLogisticsShared.h"

namespace
{
    /// <summary>
    /// Why <paramref name="quantity"/> at <paramref name="each"/> can't be bought of the <paramref name="available"/> in the
    /// store (below zero: no limit).
    /// </summary>
    MCStore::MCRefusal WhyNotSo(int32_t available, int32_t each, int32_t quantity)
    {
        if (available == 0)
        {
            return MCStore::MCRefusal::SoldOut;
        }

        if (available > 0 && available < quantity)
        {
            return MCStore::MCRefusal::FewerLeft;
        }

        return static_cast<int64_t>(each) * quantity > ResourcePoints ? MCStore::MCRefusal::TooPoor
                                                                      : MCStore::MCRefusal::None;
    }

    /// <summary><see cref="WhyNotSo"/> of units, which the player's limit of them has room for or not first.</summary>
    MCStore::MCRefusal WhyNotUnits(int32_t available, int32_t each, int32_t quantity)
    {
        return NumUnits() + quantity > MaxUnits() ? MCStore::MCRefusal::Full : WhyNotSo(available, each, quantity);
    }

    /// <summary>The shown variant of <paramref name="purMech"/>.</summary>
    MCPurMechData& Shown(const MCPurMech& purMech)
    {
        return *purMech.Variants[static_cast<size_t>(purMech.CurVariant)];
    }

    /// <summary>Whether <paramref name="list"/> holds <paramref name="thing"/> itself.</summary>
    template <typename Listed, typename Thing>
    bool Holds(const std::vector<std::shared_ptr<Listed>>& list, const Thing& thing)
    {
        return std::ranges::any_of(list,
                                   [&thing](const std::shared_ptr<Listed>& held) { return held.get() == &thing; });
    }

    /// <summary>The offer for a thing worth <paramref name="value"/>, <paramref name="most"/> of it.</summary>
    MCStore::MCSale SaleOf(int32_t value, int32_t most = 1)
    {
        return {.Each = MCStore::SalePrice(value), .Most = most};
    }

    /// <summary>No sale, for <paramref name="why"/>.</summary>
    MCStore::MCSale NoSale(MCStore::MCRefusal why)
    {
        return {.Why = why};
    }

    /// <summary>The undamaged weapons and equipment of <paramref name="mech"/>, sold, put among the spare parts.</summary>
    void StripToSpares(const MCLogMech& mech)
    {
        MCInventoryList& spares = *GlobalLog()->ComponentInventory;

        for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
        {
            const uint8_t masterID = item->MasterID;
            const MCComponentForm form = MasterComponentList[masterID].Form;

            if (!IsWeapon(form) && !IsEquipment(form) && form != MCComponentForm::Jammer)
            {
                continue;
            }

            // Every undamaged copy goes back to the spare components.
            for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
            {
                if (stat->Hits != 0)
                {
                    continue;
                }

                std::shared_ptr<MCLogInventoryItem> stockItem =
                    spares.GetItemInfo(spares.GetIndexFromMasterID(masterID));

                if (stockItem == nullptr)
                {
                    stockItem = MCMechBay::AddSpare(masterID);
                }

                ++stockItem->Count;
            }
        }
    }

    /// <summary>The game's strings a part's texts read, and the buffer the original read them into.</summary>
    constexpr uint32_t ShortRangeString = 0x55;
    constexpr uint32_t MediumRangeString = 0x50;
    constexpr uint32_t LongRangeString = 0x6d;
    constexpr uint32_t TonsString = 0x6e;
    constexpr uint32_t NotApplicableString = 0x6c;
    /// <summary>The original's message as the resource points don't pay for a purchase.</summary>
    constexpr uint32_t TooPoorString = 0x4d;
    constexpr int StringBuffer = 0xfe;
    /// <summary>The weapons whose damage the texts show tripled (their WeaponFlags), and by how much.</summary>
    constexpr uint8_t TripledWeaponFlags = 4;
    constexpr double DamageTripled = 3.0;

    /// <summary>The range word of a weapon in <paramref name="list"/>.</summary>
    uint32_t RangeWord(MCMechBay::MCFitList list)
    {
        return list == MCMechBay::MCFitList::ShortRange    ? ShortRangeString
               : list == MCMechBay::MCFitList::MediumRange ? MediumRangeString
                                                           : LongRangeString;
    }
}

std::vector<std::shared_ptr<MCLogInventoryItem>> MCStore::ListedParts()
{
    std::vector<std::shared_ptr<MCLogInventoryItem>> parts = GlobalLog()->PurchaseComponents->Items;

    // A part with no place (-1) after the placed ones.
    std::ranges::stable_sort(parts, {}, [](const std::shared_ptr<MCLogInventoryItem>& part)
                             { return part->SortOrder >= 0 ? part->SortOrder : std::numeric_limits<int32_t>::max(); });
    return parts;
}

MCStore::MCComponentTexts MCStore::ComponentTexts(uint8_t masterID)
{
    const MCMasterComponent& component = MasterComponentList[masterID];
    const MCComponentForm form = component.Form;
    MCComponentTexts texts;
    texts.Weight = std::format("{:.1f} {}", MCMechBay::FittedTons(masterID), LoadGameString(TonsString, StringBuffer));

    if (IsWeapon(form))
    {
        // Weapons: the long range as a word, damage and recycle time.
        texts.Range = LoadGameString(RangeWord(*MCMechBay::FitListOf(masterID)), StringBuffer);
        double damage = component.Damage;

        if (component.WeaponFlags == TripledWeaponFlags)
        {
            damage *= DamageTripled;
        }

        texts.Damage = std::format("{:.2f}", damage);
        texts.Recycle = std::format("{:.2f} s", component.RecycleTime);
        return texts;
    }

    std::string notApplicable = LoadGameString(NotApplicableString, StringBuffer);

    if (form == MCComponentForm::Probe)
    {
        texts.Range = notApplicable;
    }
    else
    {
        // Original behaviour (OB-078): other equipment than ECM and sensors formats the item pointer's bits as the
        // range; for a heap address that is a denormal, so it read "0.0 m".
        const float shown =
            form == MCComponentForm::Ecm || form == MCComponentForm::Sensor ? component.RangeOrHeat : 0.0f;
        texts.Range = std::format("{:.1f} m", shown);
    }

    texts.Damage = notApplicable;
    texts.Recycle = std::move(notApplicable);
    return texts;
}

std::string MCStore::MechFile(const MCPurMech& purMech)
{
    for (const std::unique_ptr<MCPurMechData>& variant : purMech.Variants)
    {
        if (variant != nullptr)
        {
            return variant->FileName;
        }
    }

    return {};
}

std::map<std::string, int32_t> MCStore::ShownVariants()
{
    std::map<std::string, int32_t> shown;

    if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
    {
        for (const std::shared_ptr<MCPurMech>& purMech : logistics->PurMechList->Mechs)
        {
            shown[MechFile(*purMech)] = purMech->CurVariant;
        }
    }

    return shown;
}

void MCStore::ShowVariants(const std::map<std::string, int32_t>& shown)
{
    if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
    {
        for (const std::shared_ptr<MCPurMech>& purMech : logistics->PurMechList->Mechs)
        {
            if (const auto variant = shown.find(MechFile(*purMech)); variant != shown.end())
            {
                purMech->CurVariant = variant->second;
            }
        }
    }
}

int32_t MCStore::SalePrice(int32_t value)
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's store is single
    // player's campaign's, at its prices.
    if ((MultiPlayer() == nullptr || MCCoopSession::Playing()) && !Solo)
    {
        value /= 2;
    }

    return value;
}

int32_t MCStore::MostUnits(int32_t available)
{
    return MaxPurchase(available);
}

int32_t MCStore::MostParts(int32_t inStore)
{
    return inStore < 0 ? MostInADeal : inStore;
}

bool MCStore::PaysFor(int32_t each, int32_t quantity)
{
    return static_cast<int64_t>(each) * (quantity + 1) <= ResourcePoints;
}

MCStore::MCRefusal MCStore::WhyNotBuy(const MCPurMech& purMech)
{
    const MCPurMechData& data = Shown(purMech);
    return WhyNotSo(data.NumAvailable, data.Cost, 1);
}

MCStore::MCRefusal MCStore::WhyNotHire(const MCPurPilotData& pilot)
{
    return WhyNotSo(pilot.Status == MCPurPilotData::ForHire ? 1 : 0, pilot.Cost, 1);
}

MCStore::MCRefusal MCStore::WhyNotBuy(const MCLogInventoryItem& part)
{
    return WhyNotBuy(part, 1);
}

MCStore::MCRefusal MCStore::WhyNotBuy(const MCPurVehicle& purVehicle)
{
    return WhyNotSo(purVehicle.Data->NumAvailable, purVehicle.Data->Cost, 1);
}

MCStore::MCRefusal MCStore::WhyNotBuy(const MCPurMechData& variant, int32_t quantity)
{
    return WhyNotUnits(variant.NumAvailable, variant.Cost, quantity);
}

MCStore::MCRefusal MCStore::WhyNotBuy(const MCPurVehicleData& vehicle, int32_t quantity)
{
    return WhyNotUnits(vehicle.NumAvailable, vehicle.Cost, quantity);
}

MCStore::MCRefusal MCStore::WhyNotBuy(const MCLogInventoryItem& part, int32_t quantity)
{
    return WhyNotSo(part.Count, MasterComponentList[part.MasterID].ResourcePoints, quantity);
}

std::string_view MCStore::ReasonWords(MCRefusal why)
{
    switch (why)
    {
        case MCRefusal::Full:
            return "no room for more units";
        case MCRefusal::SoldOut:
            return "none left";
        case MCRefusal::FewerLeft:
            return "not that many left";
        case MCRefusal::TooPoor:
            return "not enough RP";
        case MCRefusal::None:
        case MCRefusal::Required:
        case MCRefusal::NotSpare:
            break;
    }

    return {};
}

std::string MCStore::RefusalText(MCRefusal why, std::string_view thing, std::string_view notDone)
{
    if (why == MCRefusal::TooPoor)
    {
        return LoadGameString(TooPoorString, StringBuffer);
    }

    return why == MCRefusal::Full ? UnitLimitText() : std::format("{} {}: {}.", thing, notDone, ReasonWords(why));
}

MCStore::MCSale MCStore::Offer(MCLogPart& unit)
{
    const MCLogistics& logistics = *GlobalLog();
    const bool mech = unit.PartType == MCLogPart::MechPart;

    if (mech ? !Holds(logistics.MechList->Mechs, unit) : !Holds(logistics.VehicleList->Vehicles, unit))
    {
        return NoSale(MCRefusal::NotSpare);
    }

    if (unit.Required)
    {
        return NoSale(MCRefusal::Required);
    }

    if (!mech)
    {
        return SaleOf(static_cast<const MCLogVehicle&>(unit).VehicleResourcePoints);
    }

    auto& sold = static_cast<MCLogMech&>(unit);
    sold.CalcMechCost(false);
    return SaleOf(sold.ResourcePoints);
}

MCStore::MCSale MCStore::Offer(const MCLogWarrior& warrior)
{
    const MCLogistics& logistics = *GlobalLog();

    if (warrior.Assigned || !Holds(logistics.WarriorList->Warriors, warrior))
    {
        return NoSale(MCRefusal::NotSpare);
    }

    return SaleOf(logistics.PilotCosts[warrior.Rank]);
}

MCStore::MCSale MCStore::Offer(const MCLogInventoryItem& part)
{
    if (!Holds(GlobalLog()->ComponentInventory->Items, part))
    {
        return NoSale(MCRefusal::NotSpare);
    }

    return part.Count <= 0 ? NoSale(MCRefusal::SoldOut)
                           : SaleOf(MasterComponentList[part.MasterID].ResourcePoints, part.Count);
}

void MCStore::BuyMechs(MCPurMech& purMech, int32_t quantity, int32_t each)
{
    MCPurMechData& data = Shown(purMech);

    for (int32_t count = quantity; count > 0; --count)
    {
        GlobalLog()->MechList->AddMech(data.FileName.data(), false, true, true);
    }

    GlobalLog()->ReorderMechs();
    GlobalLog()->NumberMechs();
    data.NumAvailable -= quantity;
    ResourcePoints -= each * quantity;
}

void MCStore::HirePilot(MCPurPilotData& pilot, int32_t cost)
{
    GlobalLog()->WarriorList->AddWarrior(pilot.FileName.data(), true);
    GlobalLog()->ReorderWarriors();
    GlobalLog()->NumberPilots();
    // A hired pilot (health cleared) is not drawn in the store.
    pilot.Health = 0;
    GlobalLog()->PurPilotList->SetPilotStatus(pilot.DescIndex, MCPurPilotData::Hired);
    ResourcePoints -= cost;
}

MCStore::MCPartRow MCStore::BuyParts(MCLogInventoryItem& part, int32_t quantity, int32_t each,
                                     std::shared_ptr<MCLogInventoryItem>& spare)
{
    part.Count -= quantity;
    MCInventoryList& spares = *GlobalLog()->ComponentInventory;
    spare = spares.GetItemInfo(spares.GetIndexFromMasterID(part.MasterID));
    MCPartRow row = MCPartRow::Listed;

    if (spare == nullptr)
    {
        // A new spare component: its first copy and its inventory row.
        spares.AddItem(part.MasterID, spares.CreateStat(spares.NextStatID, 0, 0, 1, 0xff), false);
        spare = spares.GetItemInfo(spares.GetIndexFromMasterID(part.MasterID));
        spare->Count = quantity;
        MCInventoryList::ListAsSpare(*spare);
        spare->InventoryIndex = spares.NumItems() - 1;
    }
    else if (spare->Count == 0)
    {
        spare->Count = quantity;
    }
    else
    {
        spare->Count += quantity;
        row = MCPartRow::Counted;
    }

    // A spare new, or back from none, gets its row; a counted one keeps its own.
    if (row == MCPartRow::Listed)
    {
        GlobalLog()->ReIndexInventory();
    }

    ResourcePoints -= each * quantity;
    return row;
}

void MCStore::BuyVehicles(MCPurVehicle& purVehicle, int32_t quantity, int32_t each)
{
    MCPurVehicleData& data = *purVehicle.Data;

    for (int32_t count = quantity; count > 0; --count)
    {
        GlobalLog()->VehicleList->AddVehicle(data.FileName.data(), false, true, true);
    }

    GlobalLog()->ReorderVehicles();
    GlobalLog()->NumberVehicles();
    data.NumAvailable -= quantity;
    ResourcePoints -= each * quantity;
}

MCStore::MCRefusal MCStore::Sell(MCLogPart& unit)
{
    const MCSale sale = Offer(unit);

    if (!sale)
    {
        return sale.Why;
    }

    const MCLogistics& logistics = *GlobalLog();
    // Held until its list has let it go.
    const std::shared_ptr<MCLogPart> held = unit.shared_from_this();

    if (unit.PartType == MCLogPart::MechPart)
    {
        const auto mech = std::static_pointer_cast<const MCLogMech>(held);
        StripToSpares(*mech);
        logistics.MechList->RemoveMech(*mech);
        logistics.ReorderMechs();
        logistics.ReIndexInventory();
        logistics.NumberMechs();
    }
    else
    {
        // Port fix: by what it is, as the 'Mech above. The original's row of 8 bits sold the 257th as the first.
        logistics.VehicleList->RemoveVehicle(static_cast<const MCLogVehicle&>(*held));
        logistics.ReorderVehicles();
        logistics.NumberVehicles();
    }

    ResourcePoints += sale.Each;
    return MCRefusal::None;
}

MCStore::MCRefusal MCStore::Sell(MCLogWarrior& warrior)
{
    const MCSale sale = Offer(warrior);

    if (!sale)
    {
        return sale.Why;
    }

    const MCLogistics& logistics = *GlobalLog();
    // Held until its list has let it go.
    const std::shared_ptr<MCLogWarrior> held =
        *std::ranges::find_if(logistics.WarriorList->Warriors, [&warrior](const std::shared_ptr<MCLogWarrior>& spare)
                              { return spare.get() == &warrior; });
    // The original's drag had taken the pilot up (among the assigned) before its dialog.
    MCMechBay::Assign(warrior);
    const int32_t row = warrior.ListIndex;
    const bool wasSold = std::exchange(warrior.Sold, true);

    // OB-098 (fixed): the pilot himself goes, whatever his id, and only one gone is paid for.
    if (logistics.AssignedWarriorList->RemoveWarrior(warrior) != 0 &&
        logistics.WarriorList->RemoveWarrior(warrior) != 0)
    {
        warrior.Sold = wasSold;
        SDL_Log("MCStore: %s isn't among the company's pilots: not dismissed, nothing paid", warrior.Callsign.c_str());
        return MCRefusal::NotSpare;
    }

    logistics.PurPilotList->SetPilotStatus(warrior.DescIndex, MCPurPilotData::SoldBack);
    logistics.ShiftPilots(row, -1);
    logistics.ReorderWarriors();
    logistics.NumberPilots();
    ResourcePoints += sale.Each;
    return MCRefusal::None;
}

MCStore::MCRefusal MCStore::Sell(MCLogInventoryItem& part, int32_t quantity)
{
    const MCSale sale = Offer(part);

    if (!sale)
    {
        return sale.Why;
    }

    if (quantity < 1 || quantity > sale.Most)
    {
        return MCRefusal::SoldOut;
    }

    part.Count -= quantity;
    ResourcePoints += sale.Each * quantity;

    // The last one's row goes.
    if (part.Count == 0)
    {
        GlobalLog()->ReIndexInventory();
    }

    return MCRefusal::None;
}
