#include "stdafx.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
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

namespace
{
    /// <summary>The item of master component <paramref name="masterID"/> in <paramref name="list"/>; none when it has none.</summary>
    std::shared_ptr<MCLogInventoryItem> ItemOf(const MCInventoryList& list, int32_t masterID)
    {
        constexpr int32_t mostMasterID = std::numeric_limits<uint8_t>::max();

        if (masterID < 0 || masterID > mostMasterID)
        {
            return nullptr;
        }

        const int32_t index = list.GetIndexFromMasterID(static_cast<uint8_t>(masterID));
        return index >= 0 ? list.GetItemInfo(index) : nullptr;
    }

    /// <summary>The <paramref name="index"/>th of <paramref name="items"/>; none past its end.</summary>
    template <class T> std::shared_ptr<T> At(const std::vector<std::shared_ptr<T>>& items, int32_t index)
    {
        return index >= 0 && static_cast<size_t>(index) < items.size() ? items[static_cast<size_t>(index)] : nullptr;
    }

    /// <summary>Whether <paramref name="each"/> times <paramref name="count"/> is no more than the resource points.</summary>
    bool Pays(int32_t each, int32_t count)
    {
        return static_cast<int64_t>(each) * count <= ResourcePoints;
    }

    /// <summary>The store's 'Mech <paramref name="order"/> buys (a buy of <see cref="MCCoopOp::BuyMechs"/>).</summary>
    MCCoopAnswer DoBuyMechs(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCPurMech> purMech = At(logistics.PurMechList->Mechs, order.Index);

        if (purMech == nullptr || static_cast<size_t>(order.Other) >= purMech->Variants.size() ||
            purMech->Variants[static_cast<size_t>(order.Other)] == nullptr ||
            purMech->Variants[static_cast<size_t>(order.Other)]->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        const MCPurMechData& data = *purMech->Variants[static_cast<size_t>(order.Other)];

        if (data.NumAvailable == 0 || MaxPurchase(data.NumAvailable) < order.Count || !Pays(data.Cost, order.Count))
        {
            return MCCoopAnswer::Refused;
        }

        // The variant the order names bought, the store's shown one as it was.
        const int32_t shown = purMech->CurVariant;
        purMech->CurVariant = order.Other;
        MCStore::BuyMechs(*purMech, order.Count, data.Cost);
        purMech->CurVariant = shown;
        logistics.NumberMechs();
        return MCCoopAnswer::Done;
    }

    /// <summary>The store's vehicle <paramref name="order"/> buys.</summary>
    MCCoopAnswer DoBuyVehicles(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCPurVehicle> purVehicle = At(logistics.PurVehicleList->Vehicles, order.Index);

        if (purVehicle == nullptr || purVehicle->Data == nullptr || purVehicle->Data->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        const MCPurVehicleData& data = *purVehicle->Data;

        if (data.NumAvailable == 0 || MaxPurchase(data.NumAvailable) < order.Count || !Pays(data.Cost, order.Count))
        {
            return MCCoopAnswer::Refused;
        }

        MCStore::BuyVehicles(*purVehicle, order.Count, data.Cost);
        logistics.NumberVehicles();
        return MCCoopAnswer::Done;
    }

    /// <summary>The store's part <paramref name="order"/> buys.</summary>
    MCCoopAnswer DoBuyParts(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogInventoryItem> part = ItemOf(*logistics.PurchaseComponents, order.Index);

        if (part == nullptr || !MCStore::Lists(*part))
        {
            return MCCoopAnswer::NotThere;
        }

        const int32_t each = MasterComponentList[part->MasterID].ResourcePoints;

        if (MCStore::WhyNotBuy(*part) != MCStore::MCRefusal::None || MCStore::MostParts(part->Count) < order.Count ||
            !Pays(each, order.Count))
        {
            return MCCoopAnswer::Refused;
        }

        std::shared_ptr<MCLogInventoryItem> spare;

        // A spare new, or back from none, gets its row; a counted one keeps its own.
        if (MCStore::BuyParts(*part, order.Count, each, spare) == MCStore::MCPartRow::Listed)
        {
            logistics.ReIndexInventory();
        }

        return MCCoopAnswer::Done;
    }

    /// <summary>The store's MechWarrior <paramref name="order"/> hires.</summary>
    MCCoopAnswer DoHirePilot(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCPurPilotData> pilot = At(logistics.PurPilotList->Pilots, order.Index);

        if (pilot == nullptr || pilot->FileName != order.Name || pilot->Status != MCPurPilotData::ForHire)
        {
            return MCCoopAnswer::NotThere;
        }

        if (MCStore::WhyNotHire(*pilot) != MCStore::MCRefusal::None)
        {
            return MCCoopAnswer::Refused;
        }

        MCStore::HirePilot(*pilot, pilot->Cost);
        logistics.NumberPilots();
        return MCCoopAnswer::Done;
    }

    /// <summary>The spare 'Mech <paramref name="order"/> sells.</summary>
    MCCoopAnswer DoSellMech(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogMech> mech = At(logistics.MechList->Mechs, order.Index);

        if (mech == nullptr || mech->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        // As 1998's INVENTORY rows alone sold: a stored unit the mission doesn't need.
        if (mech->Required)
        {
            return MCCoopAnswer::Refused;
        }

        MCStore::SellMech(*mech, MCStore::SalePrice(*mech));
        logistics.ReIndexInventory();
        logistics.NumberMechs();
        return MCCoopAnswer::Done;
    }

    /// <summary>The spare vehicle <paramref name="order"/> sells.</summary>
    MCCoopAnswer DoSellVehicle(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogVehicle> vehicle = At(logistics.VehicleList->Vehicles, order.Index);

        if (vehicle == nullptr || vehicle->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        if (vehicle->Required)
        {
            return MCCoopAnswer::Refused;
        }

        MCStore::SellVehicle(*vehicle, MCStore::SalePrice(*vehicle));
        logistics.NumberVehicles();
        return MCCoopAnswer::Done;
    }

    /// <summary>The spare parts <paramref name="order"/> sells.</summary>
    MCCoopAnswer DoSellParts(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogInventoryItem> spare = ItemOf(*logistics.ComponentInventory, order.Index);

        if (spare == nullptr)
        {
            return MCCoopAnswer::NotThere;
        }

        if (spare->Count < order.Count)
        {
            return MCCoopAnswer::Refused;
        }

        if (MCStore::SellParts(*spare, order.Count, MCStore::SalePrice(*spare)))
        {
            logistics.ReIndexInventory();
        }

        return MCCoopAnswer::Done;
    }

    /// <summary>The spare MechWarrior <paramref name="order"/> dismisses.</summary>
    MCCoopAnswer DoFirePilot(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogWarrior> warrior = At(logistics.WarriorList->Warriors, order.Index);

        if (warrior == nullptr || warrior->Callsign != order.Name || warrior->Assigned)
        {
            return MCCoopAnswer::NotThere;
        }

        // 1998's sale took the MechWarrior up (assigning it) before the dialog.
        const int32_t price = MCStore::SalePrice(*warrior);
        MCMechBay::Assign(*warrior);
        MCStore::FirePilot(*warrior, price);
        logistics.NumberPilots();
        return MCCoopAnswer::Done;
    }

    /// <summary>The spare unit <paramref name="order"/> puts in the force.</summary>
    MCCoopAnswer DoJoinForce(MCLogistics& logistics, const MCCoopOrder& order)
    {
        if (order.Kind == MCCoopUnitKind::Mech)
        {
            const std::shared_ptr<MCLogMech> mech = At(logistics.MechList->Mechs, order.Index);

            if (mech == nullptr || mech->FileName != order.Name)
            {
                return MCCoopAnswer::NotThere;
            }

            const bool joined = MCMechBay::JoinForce(*mech);
            logistics.NumberMechs();
            return joined ? MCCoopAnswer::Done : MCCoopAnswer::Refused;
        }

        const std::shared_ptr<MCLogVehicle> vehicle = At(logistics.VehicleList->Vehicles, order.Index);

        if (vehicle == nullptr || vehicle->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        const bool joined = MCMechBay::JoinForce(*vehicle);
        logistics.NumberVehicles();
        return joined ? MCCoopAnswer::Done : MCCoopAnswer::Refused;
    }

    /// <summary>The force's unit <paramref name="order"/> takes out of the force.</summary>
    MCCoopAnswer DoLeaveForce(MCLogistics& logistics, const MCCoopOrder& order)
    {
        if (order.Kind == MCCoopUnitKind::Mech)
        {
            const std::shared_ptr<MCLogMech> mech = At(logistics.ForceMechList->Mechs, order.Index);

            if (mech == nullptr || mech->FileName != order.Name)
            {
                return MCCoopAnswer::NotThere;
            }

            MCMechBay::OutOfDrop(*mech);

            if (MCMechBay::LeaveForce(*mech))
            {
                logistics.NumberPilots();
            }

            logistics.NumberMechs();
            return MCCoopAnswer::Done;
        }

        const std::shared_ptr<MCLogVehicle> vehicle = At(logistics.ForceVehicleList->Vehicles, order.Index);

        if (vehicle == nullptr || vehicle->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        MCMechBay::LeaveForce(*vehicle);
        logistics.NumberVehicles();
        return MCCoopAnswer::Done;
    }

    /// <summary>The spare MechWarrior <paramref name="order"/> puts aboard a force 'Mech (MCLogisticsTabs::BoardPilot's).</summary>
    MCCoopAnswer DoBoardPilot(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogWarrior> warrior = At(logistics.WarriorList->Warriors, order.Index);
        const std::shared_ptr<MCLogMech> mech = At(logistics.ForceMechList->Mechs, order.Other);

        if (warrior == nullptr || mech == nullptr || warrior->Callsign != order.Name || warrior->Assigned)
        {
            return MCCoopAnswer::NotThere;
        }

        if (!MCMechBay::CanBoard(*mech))
        {
            return MCCoopAnswer::Refused;
        }

        // One aboard goes back to the spares first.
        if (mech->PilotIndex >= 0 && MCMechBay::PilotOut(*mech) != nullptr)
        {
            logistics.NumberPilots();
        }

        MCMechBay::Assign(*warrior);
        MCMechBay::Board(*warrior, *mech, mech->SlotIndex);
        logistics.NumberPilots();
        return MCCoopAnswer::Done;
    }

    /// <summary>The force 'Mech whose MechWarrior <paramref name="order"/> takes out.</summary>
    MCCoopAnswer DoPilotOut(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogMech> mech = At(logistics.ForceMechList->Mechs, order.Index);

        if (mech == nullptr || mech->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        if (mech->PilotIndex < 0 || MCMechBay::PilotOut(*mech) == nullptr)
        {
            return MCCoopAnswer::Refused;
        }

        logistics.NumberPilots();
        return MCCoopAnswer::Done;
    }

    /// <summary>An order of <paramref name="op"/> on <paramref name="index"/> naming <paramref name="name"/>.</summary>
    MCCoopOrder OrderOf(MCCoopOp op, int16_t index, std::string_view name)
    {
        return MCCoopOrder{.Op = op, .Index = index, .Name = std::string(name)};
    }

    /// <summary>The name of the <paramref name="index"/>th of <paramref name="items"/> by <paramref name="name"/>; none past its end.</summary>
    template <class T, class Name>
    std::string NameAt(const std::vector<std::shared_ptr<T>>& items, int32_t index, Name name)
    {
        const std::shared_ptr<T> item = At(items, index);
        return item != nullptr ? std::string(name(*item)) : std::string();
    }
}

MCCoopAnswer MCCoopOrders::Apply(const MCCoopOrder& order)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr || logistics->PurMechList == nullptr || logistics->PurVehicleList == nullptr ||
        logistics->PurPilotList == nullptr || logistics->PurchaseComponents == nullptr)
    {
        SDL_Log("Co-op: operation %u done nowhere: no logistics, or no store in it", static_cast<uint32_t>(order.Op));
        return MCCoopAnswer::NotThere;
    }

    switch (order.Op)
    {
        case MCCoopOp::BuyMechs:
            return DoBuyMechs(*logistics, order);
        case MCCoopOp::BuyVehicles:
            return DoBuyVehicles(*logistics, order);
        case MCCoopOp::BuyParts:
            return DoBuyParts(*logistics, order);
        case MCCoopOp::HirePilot:
            return DoHirePilot(*logistics, order);
        case MCCoopOp::SellMech:
            return DoSellMech(*logistics, order);
        case MCCoopOp::SellVehicle:
            return DoSellVehicle(*logistics, order);
        case MCCoopOp::SellParts:
            return DoSellParts(*logistics, order);
        case MCCoopOp::FirePilot:
            return DoFirePilot(*logistics, order);
        case MCCoopOp::JoinForce:
            return DoJoinForce(*logistics, order);
        case MCCoopOp::LeaveForce:
            return DoLeaveForce(*logistics, order);
        case MCCoopOp::BoardPilot:
            return DoBoardPilot(*logistics, order);
        case MCCoopOp::PilotOut:
            return DoPilotOut(*logistics, order);
    }

    return MCCoopAnswer::NotThere;
}

std::optional<MCCoopAnswer> MCCoopOrders::Give(MCCoopOrder order)
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();

    // Out of a co-op campaign's planning: single player's (a match's too) here.
    if (!session.has_value() || !session->get().OwnSeatIn.has_value())
    {
        return Apply(order);
    }

    if (!session->get().Hosting)
    {
        session->get().SendOrder(std::move(order));
        return std::nullopt;
    }

    const MCCoopAnswer answer = Apply(order);

    if (answer == MCCoopAnswer::Done)
    {
        session->get().OwnSeatChanged();
    }

    return answer;
}

std::optional<MCCoopAnswer> MCCoopOrders::BuyMechs(int16_t store, int16_t variant, int16_t count)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCPurMech> purMech =
        logistics != nullptr && logistics->PurMechList != nullptr ? At(logistics->PurMechList->Mechs, store) : nullptr;
    const bool shown = purMech != nullptr && variant >= 0 && static_cast<size_t>(variant) < purMech->Variants.size() &&
                       purMech->Variants[static_cast<size_t>(variant)] != nullptr;
    MCCoopOrder order =
        OrderOf(MCCoopOp::BuyMechs, store, shown ? purMech->Variants[static_cast<size_t>(variant)]->FileName : "");
    order.Other = variant;
    order.Count = count;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::BuyVehicles(int16_t store, int16_t count)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    MCCoopOrder order = OrderOf(MCCoopOp::BuyVehicles, store,
                                logistics != nullptr && logistics->PurVehicleList != nullptr
                                    ? NameAt(logistics->PurVehicleList->Vehicles, store, [](const MCPurVehicle& vehicle)
                                             { return vehicle.Data != nullptr ? vehicle.Data->FileName : ""; })
                                    : "");
    order.Count = count;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::BuyParts(uint8_t masterID, int16_t count)
{
    MCCoopOrder order = OrderOf(MCCoopOp::BuyParts, masterID, "");
    order.Count = count;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::HirePilot(int16_t store)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return Give(OrderOf(
        MCCoopOp::HirePilot, store,
        logistics != nullptr && logistics->PurPilotList != nullptr
            ? NameAt(logistics->PurPilotList->Pilots, store, [](const MCPurPilotData& pilot) { return pilot.FileName; })
            : ""));
}

std::optional<MCCoopAnswer> MCCoopOrders::SellMech(int16_t spare)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return Give(OrderOf(MCCoopOp::SellMech, spare,
                        logistics != nullptr ? NameAt(logistics->MechList->Mechs, spare,
                                                      [](const MCLogMech& mech) { return mech.FileName; })
                                             : ""));
}

std::optional<MCCoopAnswer> MCCoopOrders::SellVehicle(int16_t spare)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return Give(OrderOf(MCCoopOp::SellVehicle, spare,
                        logistics != nullptr ? NameAt(logistics->VehicleList->Vehicles, spare,
                                                      [](const MCLogVehicle& vehicle) { return vehicle.FileName; })
                                             : ""));
}

std::optional<MCCoopAnswer> MCCoopOrders::SellParts(uint8_t masterID, int16_t count)
{
    MCCoopOrder order = OrderOf(MCCoopOp::SellParts, masterID, "");
    order.Count = count;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::FirePilot(int16_t spare)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return Give(OrderOf(MCCoopOp::FirePilot, spare,
                        logistics != nullptr ? NameAt(logistics->WarriorList->Warriors, spare,
                                                      [](const MCLogWarrior& warrior) { return warrior.Callsign; })
                                             : ""));
}

std::optional<MCCoopAnswer> MCCoopOrders::JoinForce(MCCoopUnitKind kind, int16_t spare)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    std::string name;

    if (logistics != nullptr)
    {
        name = kind == MCCoopUnitKind::Mech
                   ? NameAt(logistics->MechList->Mechs, spare, [](const MCLogMech& mech) { return mech.FileName; })
                   : NameAt(logistics->VehicleList->Vehicles, spare,
                            [](const MCLogVehicle& vehicle) { return vehicle.FileName; });
    }

    MCCoopOrder order = OrderOf(MCCoopOp::JoinForce, spare, name);
    order.Kind = kind;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::LeaveForce(MCCoopUnitKind kind, int16_t force)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    std::string name;

    if (logistics != nullptr)
    {
        name = kind == MCCoopUnitKind::Mech
                   ? NameAt(logistics->ForceMechList->Mechs, force, [](const MCLogMech& mech) { return mech.FileName; })
                   : NameAt(logistics->ForceVehicleList->Vehicles, force,
                            [](const MCLogVehicle& vehicle) { return vehicle.FileName; });
    }

    MCCoopOrder order = OrderOf(MCCoopOp::LeaveForce, force, name);
    order.Kind = kind;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::BoardPilot(int16_t spare, int16_t mech)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    MCCoopOrder order =
        OrderOf(MCCoopOp::BoardPilot, spare,
                logistics != nullptr ? NameAt(logistics->WarriorList->Warriors, spare,
                                              [](const MCLogWarrior& warrior) { return warrior.Callsign; })
                                     : "");
    order.Other = mech;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::PilotOut(int16_t mech)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return Give(OrderOf(MCCoopOp::PilotOut, mech,
                        logistics != nullptr ? NameAt(logistics->ForceMechList->Mechs, mech,
                                                      [](const MCLogMech& unit) { return unit.FileName; })
                                             : ""));
}
