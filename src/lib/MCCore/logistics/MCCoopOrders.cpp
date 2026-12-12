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

#include <expected>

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

    /// <summary>A sale's answer: the store's own (<paramref name="why"/>; MCStore::Sell).</summary>
    MCCoopAnswer SaleAnswer(MCStore::MCRefusal why)
    {
        switch (why)
        {
            case MCStore::MCRefusal::None:
                return MCCoopAnswer::Done;
            case MCStore::MCRefusal::NotSpare:
                return MCCoopAnswer::NotThere;
            default:
                return MCCoopAnswer::Refused;
        }
    }

    /// <summary>The spare 'Mech <paramref name="order"/> sells.</summary>
    MCCoopAnswer DoSellMech(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogMech> mech = At(logistics.MechList->Mechs, order.Index);

        if (mech == nullptr || mech->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        return SaleAnswer(MCStore::Sell(*mech));
    }

    /// <summary>The spare vehicle <paramref name="order"/> sells.</summary>
    MCCoopAnswer DoSellVehicle(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogVehicle> vehicle = At(logistics.VehicleList->Vehicles, order.Index);

        if (vehicle == nullptr || vehicle->FileName != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        return SaleAnswer(MCStore::Sell(*vehicle));
    }

    /// <summary>The spare parts <paramref name="order"/> sells.</summary>
    MCCoopAnswer DoSellParts(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogInventoryItem> spare = ItemOf(*logistics.ComponentInventory, order.Index);

        if (spare == nullptr)
        {
            return MCCoopAnswer::NotThere;
        }

        return SaleAnswer(MCStore::Sell(*spare, order.Count));
    }

    /// <summary>The spare MechWarrior <paramref name="order"/> dismisses.</summary>
    MCCoopAnswer DoFirePilot(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogWarrior> warrior = At(logistics.WarriorList->Warriors, order.Index);

        if (warrior == nullptr || warrior->Callsign != order.Name)
        {
            return MCCoopAnswer::NotThere;
        }

        return SaleAnswer(MCStore::Sell(*warrior));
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

    /// <summary>
    /// The spare <paramref name="warrior"/> aboard the force's <paramref name="mech"/> (MCLogisticsTabs::BoardPilot's),
    /// one already aboard back to the spares first.
    /// </summary>
    void Aboard(MCLogistics& logistics, MCLogWarrior& warrior, MCLogMech& mech)
    {
        if (mech.PilotIndex >= 0 && MCMechBay::PilotOut(mech) != nullptr)
        {
            logistics.NumberPilots();
        }

        MCMechBay::Assign(warrior);
        MCMechBay::Board(warrior, mech, mech.SlotIndex);
        logistics.NumberPilots();
    }

    /// <summary>
    /// The spare MechWarrior <paramref name="order"/> puts aboard a force 'Mech (MCLogisticsTabs::BoardPilot's): both as
    /// the guest saw them (the 'Mech by its file: an order before it may have moved the force's).
    /// </summary>
    MCCoopAnswer DoBoardPilot(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogWarrior> warrior = At(logistics.WarriorList->Warriors, order.Index);
        const std::shared_ptr<MCLogMech> mech = At(logistics.ForceMechList->Mechs, order.Other);

        if (warrior == nullptr || mech == nullptr || warrior->Callsign != order.Name || warrior->Assigned ||
            mech->FileName != order.OtherName)
        {
            return MCCoopAnswer::NotThere;
        }

        if (!MCMechBay::CanBoard(*mech))
        {
            return MCCoopAnswer::Refused;
        }

        Aboard(logistics, *warrior, *mech);
        return MCCoopAnswer::Done;
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Between missions"): the MechWarrior of the force 'Mech
    /// <paramref name="order"/> names moved aboard the other it names (MCLogisticsTabs::MovePilot's): out to the spares,
    /// then aboard, both 'Mechs as the guest saw them (by their files).
    /// </summary>
    MCCoopAnswer DoMovePilot(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogMech> from = At(logistics.ForceMechList->Mechs, order.Index);
        const std::shared_ptr<MCLogMech> to = At(logistics.ForceMechList->Mechs, order.Other);

        if (from == nullptr || to == nullptr || from->FileName != order.Name || to->FileName != order.OtherName)
        {
            return MCCoopAnswer::NotThere;
        }

        // Nothing moves unless both may: two 'Mechs of the seat's own, the first carrying a MechWarrior.
        if (from == to || from->PilotIndex < 0 || !MCMechBay::CanBoard(*from) || !MCMechBay::CanBoard(*to))
        {
            return MCCoopAnswer::Refused;
        }

        const std::shared_ptr<MCLogWarrior> pilot = MCMechBay::PilotOut(*from);

        if (pilot == nullptr)
        {
            return MCCoopAnswer::Refused;
        }

        logistics.NumberPilots();
        Aboard(logistics, *pilot, *to);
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

    // The 'MECH BAY's orders, each as MCLogisticsTabs does it on the 'Mech it works on.

    /// <summary>The 'Mechs of <paramref name="logistics"/>' list <paramref name="place"/>: the force's or the spares'.</summary>
    const std::vector<std::shared_ptr<MCLogMech>>& MechsAt(const MCLogistics& logistics, MCCoopBayList place)
    {
        return place == MCCoopBayList::Force ? logistics.ForceMechList->Mechs : logistics.MechList->Mechs;
    }

    /// <summary>
    /// The 'Mech a 'Mech bay order works on, or why not: not there (not at its place, or not the one it names), refused
    /// when it's a spare (the 'MECH BAY works on the force's alone, MCLogisticsTabs::WorkedMech: a stored one is shown
    /// as it is).
    /// </summary>
    std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> WorkedMech(const MCLogistics& logistics,
                                                                       const MCCoopOrder& order)
    {
        const std::shared_ptr<MCLogMech> mech = At(MechsAt(logistics, order.Place), order.Index);

        if (mech == nullptr || mech->FileName != order.Name)
        {
            return std::unexpected(MCCoopAnswer::NotThere);
        }

        if (order.Place != MCCoopBayList::Force)
        {
            return std::unexpected(MCCoopAnswer::Refused);
        }

        return mech;
    }

    /// <summary>REPAIR ALL on the 'Mech <paramref name="order"/> names: short of points, what they pay for (done).</summary>
    MCCoopAnswer DoRepairMech(const MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        // Nothing damaged: the button does nothing.
        if (!MCMechBay::StructureDamaged(**mech))
        {
            return MCCoopAnswer::Refused;
        }

        MCMechBay::OutOfDrop(**mech);
        static_cast<void>(MCMechBay::RepairAll(**mech));
        return MCCoopAnswer::Done;
    }

    /// <summary>REPAIR FORCE: each damaged force 'Mech's REPAIR ALL in turn, until the points run short (done).</summary>
    MCCoopAnswer DoRepairForce()
    {
        const std::vector<std::shared_ptr<MCLogMech>> damaged = MCMechBay::ForceToRepair();

        if (damaged.empty())
        {
            return MCCoopAnswer::Refused;
        }

        static_cast<void>(MCMechBay::RepairEach(damaged));
        return MCCoopAnswer::Done;
    }

    /// <summary>
    /// Whether <paramref name="place"/> is one the 'MECH BAY's slider puts <paramref name="knob"/> at (MoveSlider's): on
    /// the track, the engine's at one of its levels.
    /// </summary>
    bool SliderPlace(MCMechBay::MCKnob knob, int32_t place)
    {
        if (knob != MCMechBay::MCKnob::Engine)
        {
            return place >= MCMechBay::KnobLeft && place <= MCMechBay::KnobRight;
        }

        for (uint8_t hits = 0; hits <= MCMechBay::MostEngineHits; hits++)
        {
            if (MCMechBay::EngineKnob(hits) == place)
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>The 'Mech's repair knob <paramref name="order"/> moves (MCLogisticsTabs::MoveSlider's).</summary>
    MCCoopAnswer DoMoveKnob(const MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        const auto knob = static_cast<MCMechBay::MCKnob>(order.Other);

        // A knob the bay has, at a place its slider makes, and not where it is (the slider then does nothing).
        if (order.Other > static_cast<int16_t>(MCMechBay::MCKnob::Engine) || !SliderPlace(knob, order.Value) ||
            order.Value == MCMechBay::KnobAt(**mech, knob))
        {
            return MCCoopAnswer::Refused;
        }

        // An engine level the points don't reach is refused, the 'Mech left out of the drop as the screen leaves it.
        MCMechBay::OutOfDrop(**mech);
        return MCMechBay::MoveKnob(**mech, MCMechBay::KnobsOf(**mech), knob, order.Value).has_value()
                   ? MCCoopAnswer::Done
                   : MCCoopAnswer::Refused;
    }

    /// <summary>
    /// <paramref name="mechs"/> refitted as MCLogisticsTabs::Refit does it, <paramref name="ok"/> the player's answer
    /// to its question: the store's parts too dear, the spares alone, then on OK what they didn't refit comes off;
    /// nothing to buy and nothing coming off, refitted at once (no question); else on OK the store's parts bought and
    /// what neither had comes off, on CANCEL nothing. An OK to a question whose plan has changed since
    /// (<paramref name="quote"/>, MCMechBay::RefitQuote's; empty: any) is refused: it would take off what the player
    /// was told is bought.
    /// </summary>
    MCCoopAnswer DoRefit(MCLogistics& logistics, const std::vector<std::shared_ptr<MCLogMech>>& mechs, bool ok,
                         std::string_view quote)
    {
        const MCMechBay::MCRefitPlan plan = MCMechBay::PlanRefit(mechs);

        if (ok && !quote.empty() && quote != MCMechBay::RefitQuote(plan))
        {
            return MCCoopAnswer::Refused;
        }

        if (!plan.Damaged)
        {
            return MCCoopAnswer::Refused;
        }

        if (plan.Cost > ResourcePoints)
        {
            static_cast<void>(MCMechBay::RefitEach(mechs, false));

            if (ok)
            {
                for (const std::shared_ptr<MCLogMech>& mech : mechs)
                {
                    MCMechBay::StripUnrepaired(*mech);
                }

                logistics.ReIndexInventory();
            }

            return MCCoopAnswer::Done;
        }

        if (plan.Cost == 0 && plan.Drops.empty())
        {
            static_cast<void>(MCMechBay::RefitEach(mechs, false));
            return MCCoopAnswer::Done;
        }

        if (!ok)
        {
            return MCCoopAnswer::Refused;
        }

        MCMechBay::BuyForRefit(plan);
        static_cast<void>(MCMechBay::RefitEach(mechs, true));
        return MCCoopAnswer::Done;
    }

    /// <summary>REFIT ALL on the 'Mech <paramref name="order"/> names (MCLogisticsTabs::RefitAll).</summary>
    MCCoopAnswer DoRefitMech(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        // Only with a weapon, equipment or jammer damaged, as 1998's button (its CanRepairItems).
        if (!MCMechBay::ItemsDamaged(**mech))
        {
            return MCCoopAnswer::Refused;
        }

        return DoRefit(logistics, {*mech}, order.Value != 0, order.OtherName);
    }

    /// <summary>REFIT FORCE (MCLogisticsTabs::RefitForce): the force 'Mechs with a part damaged.</summary>
    MCCoopAnswer DoRefitForce(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::vector<std::shared_ptr<MCLogMech>> damaged = MCMechBay::ForceToRefit();

        if (damaged.empty())
        {
            return MCCoopAnswer::Refused;
        }

        return DoRefit(logistics, damaged, order.Value != 0, order.OtherName);
    }

    /// <summary>The spare part <paramref name="order"/> fits into its 'Mech (MCLogisticsTabs::FitPart).</summary>
    MCCoopAnswer DoFitPart(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        const std::shared_ptr<MCLogInventoryItem> part = ItemOf(*logistics.ComponentInventory, order.Other);

        if (part == nullptr)
        {
            return MCCoopAnswer::NotThere;
        }

        const MCMechBay::MCFit why =
            MCMechBay::WhyNotFit(part->MasterID, MCMechBay::FittedTons(part->MasterID), std::cref(**mech));

        if (why != MCMechBay::MCFit::None || part->Count <= 0)
        {
            return MCCoopAnswer::Refused;
        }

        // 1998's pick-up takes one copy off the row (the last one's row goes); its drop on the 'Mech fits it, or gives it
        // back.
        if (--part->Count == 0)
        {
            logistics.ReIndexInventory();
        }

        if (!MCMechBay::Fit(**mech, part->MasterID))
        {
            ++part->Count;
            logistics.ReIndexInventory();
            return MCCoopAnswer::Refused;
        }

        return MCCoopAnswer::Done;
    }

    /// <summary>The fitted copy <paramref name="order"/> takes out of its 'Mech to the spares (MCLogisticsTabs::TakeOutPart).</summary>
    MCCoopAnswer DoTakeOutPart(MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        // A copy the 'Mech's payload lists (its weapons and equipment, by item number as the screen holds it).
        const std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(**mech);
        const auto copy = std::ranges::find_if(copies,
                                               [&order](const MCMechBay::MCFittedCopy& fitted)
                                               {
                                                   return fitted.Item->MasterID == order.Other &&
                                                          static_cast<uint8_t>(fitted.Copy->ItemNum) == order.Value;
                                               });

        if (copy == copies.end())
        {
            return MCCoopAnswer::NotThere;
        }

        const std::optional<MCMechBay::MCTaken> taken =
            MCMechBay::TakeOut(**mech, *copy->Item, static_cast<uint8_t>(copy->Copy->ItemNum));

        if (!taken.has_value())
        {
            return MCCoopAnswer::NotThere;
        }

        // Into the component inventory (a damaged part is thrown away): a spare back from none gets its row again.
        MCMechBay::OutOfDrop(**mech);
        std::shared_ptr<MCLogInventoryItem> spare;

        if (MCMechBay::ToSpares(*taken, spare) == MCMechBay::MCSpareRow::Listed)
        {
            logistics.ReIndexInventory();
        }

        return MCCoopAnswer::Done;
    }

    /// <summary>
    /// 1998's REFIT ALL on the 'Mech <paramref name="order"/> names (the CLASSIC 'MECH BAY's: MCMechBay::Refit): its
    /// damaged parts swapped for spares alone, what has none left damaged (done).
    /// </summary>
    MCCoopAnswer DoRefitSpares(const MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        std::vector<std::shared_ptr<MCLogInventoryItem>> used;
        static_cast<void>(MCMechBay::Refit(**mech, used));
        return MCCoopAnswer::Done;
    }

    /// <summary>1998's refit question's OK on the 'Mech <paramref name="order"/> names: what has no spare comes off (done).</summary>
    MCCoopAnswer DoStripUnrepaired(const MCLogistics& logistics, const MCCoopOrder& order)
    {
        const std::expected<std::shared_ptr<MCLogMech>, MCCoopAnswer> mech = WorkedMech(logistics, order);

        if (!mech.has_value())
        {
            return mech.error();
        }

        MCMechBay::StripUnrepaired(**mech);
        logistics.ReIndexInventory();
        return MCCoopAnswer::Done;
    }

    /// <summary>Whether <paramref name="op"/> gives the seat new numbered things: its 'Mechs, vehicles and MechWarriors bought.</summary>
    bool TakesNumbers(MCCoopOp op)
    {
        return op == MCCoopOp::BuyMechs || op == MCCoopOp::BuyVehicles || op == MCCoopOp::HirePilot;
    }

    /// <summary>The co-op things a seat numbers, a list's numbers in its rows' order.</summary>
    using MCRowNumbers = std::vector<uint32_t>;

    /// <summary>The numbers of <paramref name="things"/> (a list's 'Mechs, vehicles or MechWarriors), by row.</summary>
    template <class T> MCRowNumbers NumbersOf(const std::vector<std::shared_ptr<T>>& things)
    {
        MCRowNumbers numbers;
        std::ranges::transform(things, std::back_inserter(numbers),
                               [](const std::shared_ptr<T>& thing) { return thing->SeatNumber; });
        return numbers;
    }

    /// <summary>The seat's lists <paramref name="order"/>'s rows are of: its thing's (Index, Unit) and its other's (Other, OtherUnit).</summary>
    struct MCOrderLists
    {
        std::optional<MCRowNumbers> Unit;
        std::optional<MCRowNumbers> Other;
    };

    /// <summary>The lists of <paramref name="logistics"/>' seat <paramref name="order"/> works on; none for the store's or the parts'.</summary>
    MCOrderLists ListsOf(const MCLogistics& logistics, const MCCoopOrder& order)
    {
        const bool mech = order.Kind == MCCoopUnitKind::Mech;

        switch (order.Op)
        {
            case MCCoopOp::SellMech:
                return {.Unit = NumbersOf(logistics.MechList->Mechs)};
            case MCCoopOp::SellVehicle:
                return {.Unit = NumbersOf(logistics.VehicleList->Vehicles)};
            case MCCoopOp::FirePilot:
                return {.Unit = NumbersOf(logistics.WarriorList->Warriors)};
            case MCCoopOp::JoinForce:
                return {.Unit =
                            mech ? NumbersOf(logistics.MechList->Mechs) : NumbersOf(logistics.VehicleList->Vehicles)};
            case MCCoopOp::LeaveForce:
                return {.Unit = mech ? NumbersOf(logistics.ForceMechList->Mechs)
                                     : NumbersOf(logistics.ForceVehicleList->Vehicles)};
            case MCCoopOp::BoardPilot:
                return {.Unit = NumbersOf(logistics.WarriorList->Warriors),
                        .Other = NumbersOf(logistics.ForceMechList->Mechs)};
            case MCCoopOp::PilotOut:
                return {.Unit = NumbersOf(logistics.ForceMechList->Mechs)};
            case MCCoopOp::MovePilot:
                return {.Unit = NumbersOf(logistics.ForceMechList->Mechs),
                        .Other = NumbersOf(logistics.ForceMechList->Mechs)};
            case MCCoopOp::RepairMech:
            case MCCoopOp::MoveKnob:
            case MCCoopOp::RefitMech:
            case MCCoopOp::FitPart:
            case MCCoopOp::TakeOutPart:
            case MCCoopOp::RefitSpares:
            case MCCoopOp::StripUnrepaired:
                return {.Unit = NumbersOf(MechsAt(logistics, order.Place))};
            case MCCoopOp::BuyMechs:
            case MCCoopOp::BuyVehicles:
            case MCCoopOp::BuyParts:
            case MCCoopOp::HirePilot:
            case MCCoopOp::SellParts:
            case MCCoopOp::RepairForce:
            case MCCoopOp::RefitForce:
            case MCCoopOp::SaveTaken:
                break;
        }

        return {};
    }

    /// <summary>
    /// <paramref name="row"/> set to where <paramref name="numbers"/> has <paramref name="number"/>; false when it's
    /// nowhere in them (no numbers: nothing to find).
    /// </summary>
    bool FindRow(const std::optional<MCRowNumbers>& numbers, uint32_t number, int16_t& row)
    {
        if (!numbers.has_value())
        {
            return true;
        }

        const auto found = number != 0 ? std::ranges::find(*numbers, number) : numbers->end();

        if (found == numbers->end() || found - numbers->begin() > std::numeric_limits<int16_t>::max())
        {
            return false;
        }

        row = static_cast<int16_t>(found - numbers->begin());
        return true;
    }

    /// <summary>Whether <paramref name="op"/> works on whoever is aboard a force 'Mech: a MechWarrior's move or leaving.</summary>
    bool TakesPilot(MCCoopOp op)
    {
        return op == MCCoopOp::MovePilot || op == MCCoopOp::PilotOut;
    }

    /// <summary>The number of the MechWarrior aboard the force's 'Mech at <paramref name="row"/>; 0 with none.</summary>
    uint32_t PilotAt(const MCLogistics& logistics, int16_t row)
    {
        const std::shared_ptr<MCLogMech> mech = At(logistics.ForceMechList->Mechs, row);
        const std::shared_ptr<MCLogWarrior> pilot =
            mech != nullptr ? At(logistics.AssignedWarriorList->Warriors, mech->PilotIndex) : nullptr;
        return pilot != nullptr ? pilot->SeatNumber : 0;
    }

    /// <summary>The number <paramref name="numbers"/> has at <paramref name="row"/>; 0 past its end, or with none.</summary>
    uint32_t NumberAt(const std::optional<MCRowNumbers>& numbers, int16_t row)
    {
        return numbers.has_value() && row >= 0 && static_cast<size_t>(row) < numbers->size()
                   ? (*numbers)[static_cast<size_t>(row)]
                   : 0;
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

    /// <summary>
    /// A 'Mech bay order of <paramref name="op"/> on the 'Mech <paramref name="mech"/> of list <paramref name="place"/>,
    /// named as this game shows it.
    /// </summary>
    MCCoopOrder BayOrderOf(MCCoopOp op, MCCoopBayList place, int16_t mech)
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        MCCoopOrder order = OrderOf(op, mech,
                                    logistics != nullptr ? NameAt(MechsAt(*logistics, place), mech,
                                                                  [](const MCLogMech& unit) { return unit.FileName; })
                                                         : "");
        order.Place = place;
        return order;
    }

    /// <summary><paramref name="order"/> done on <paramref name="logistics"/>' seat, its things at its rows.</summary>
    MCCoopAnswer DoOrder(MCLogistics& logistics, const MCCoopOrder& order)
    {
        switch (order.Op)
        {
            case MCCoopOp::BuyMechs:
                return DoBuyMechs(logistics, order);
            case MCCoopOp::BuyVehicles:
                return DoBuyVehicles(logistics, order);
            case MCCoopOp::BuyParts:
                return DoBuyParts(logistics, order);
            case MCCoopOp::HirePilot:
                return DoHirePilot(logistics, order);
            case MCCoopOp::SellMech:
                return DoSellMech(logistics, order);
            case MCCoopOp::SellVehicle:
                return DoSellVehicle(logistics, order);
            case MCCoopOp::SellParts:
                return DoSellParts(logistics, order);
            case MCCoopOp::FirePilot:
                return DoFirePilot(logistics, order);
            case MCCoopOp::JoinForce:
                return DoJoinForce(logistics, order);
            case MCCoopOp::LeaveForce:
                return DoLeaveForce(logistics, order);
            case MCCoopOp::BoardPilot:
                return DoBoardPilot(logistics, order);
            case MCCoopOp::PilotOut:
                return DoPilotOut(logistics, order);
            case MCCoopOp::RepairMech:
                return DoRepairMech(logistics, order);
            case MCCoopOp::RepairForce:
                return DoRepairForce();
            case MCCoopOp::MoveKnob:
                return DoMoveKnob(logistics, order);
            case MCCoopOp::RefitMech:
                return DoRefitMech(logistics, order);
            case MCCoopOp::RefitForce:
                return DoRefitForce(logistics, order);
            case MCCoopOp::FitPart:
                return DoFitPart(logistics, order);
            case MCCoopOp::TakeOutPart:
                return DoTakeOutPart(logistics, order);
            case MCCoopOp::MovePilot:
                return DoMovePilot(logistics, order);
            case MCCoopOp::RefitSpares:
                return DoRefitSpares(logistics, order);
            case MCCoopOp::StripUnrepaired:
                return DoStripUnrepaired(logistics, order);
            case MCCoopOp::SaveTaken:
                // The session's (MCCoopSession::TakeOrder): nothing to do on a seat.
                break;
        }

        return MCCoopAnswer::NotThere;
    }
}

MCCoopOrder MCCoopOrders::Numbered(MCCoopOrder order)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr || logistics->NextSeatNumber == 0)
    {
        return order;
    }

    if (const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        session.has_value() && session->get().OwnSeatIn.has_value())
    {
        order.Seat = static_cast<uint8_t>(*session->get().OwnSeatIn);
    }

    const MCOrderLists lists = ListsOf(*logistics, order);
    order.Unit = order.Unit != 0 ? order.Unit : NumberAt(lists.Unit, order.Index);
    order.OtherUnit = order.OtherUnit != 0 ? order.OtherUnit : NumberAt(lists.Other, order.Other);
    order.First = TakesNumbers(order.Op) ? logistics->NextSeatNumber : 0;
    order.Pilot = TakesPilot(order.Op) ? PilotAt(*logistics, order.Index) : 0;
    return order;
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

    if (logistics->NextSeatNumber == 0)
    {
        return DoOrder(*logistics, order);
    }

    // A numbered seat: each thing where its number is now in the list the order names.
    const MCOrderLists lists = ListsOf(*logistics, order);
    MCCoopOrder found = order;

    if (!FindRow(lists.Unit, order.Unit, found.Index) || !FindRow(lists.Other, order.OtherUnit, found.Other))
    {
        SDL_Log("Co-op: operation %u: the seat's list hasn't number %u, or its force %u",
                static_cast<uint32_t>(order.Op), order.Unit, order.OtherUnit);
        return MCCoopAnswer::NotThere;
    }

    if (TakesPilot(order.Op) && PilotAt(*logistics, found.Index) != order.Pilot)
    {
        SDL_Log("Co-op: operation %u: number %u's MechWarrior isn't number %u", static_cast<uint32_t>(order.Op),
                order.Unit, order.Pilot);
        return MCCoopAnswer::NotThere;
    }

    if (!TakesNumbers(order.Op))
    {
        return DoOrder(*logistics, found);
    }

    if (order.First != logistics->NextSeatNumber)
    {
        SDL_Log("Co-op: a purchase of numbers from %u refused: the seat's next is %u", order.First,
                logistics->NextSeatNumber);
        return MCCoopAnswer::Refused;
    }

    // Its numbers used up whether it's done or not: an order its player sent after it may name what it would have made.
    const MCCoopAnswer answer = DoOrder(*logistics, found);
    logistics->GiveSeatNumbers();
    logistics->NextSeatNumber =
        std::max(logistics->NextSeatNumber, order.First + static_cast<uint32_t>(std::max<int32_t>(order.Count, 1)));
    return answer;
}

std::optional<MCCoopAnswer> MCCoopOrders::Give(MCCoopOrder order)
{
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    order = Numbered(std::move(order));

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
    order.OtherName = logistics != nullptr ? NameAt(logistics->ForceMechList->Mechs, mech,
                                                    [](const MCLogMech& held) { return held.FileName; })
                                           : "";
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

std::optional<MCCoopAnswer> MCCoopOrders::RepairMech(MCCoopBayList place, int16_t mech)
{
    return Give(BayOrderOf(MCCoopOp::RepairMech, place, mech));
}

std::optional<MCCoopAnswer> MCCoopOrders::RepairForce()
{
    return Give(OrderOf(MCCoopOp::RepairForce, 0, ""));
}

std::optional<MCCoopAnswer> MCCoopOrders::MoveKnob(MCCoopBayList place, int16_t mech, MCMechBay::MCKnob knob,
                                                   int16_t position)
{
    MCCoopOrder order = BayOrderOf(MCCoopOp::MoveKnob, place, mech);
    order.Other = static_cast<int16_t>(knob);
    order.Value = position;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::RefitMech(MCCoopBayList place, int16_t mech, bool ok)
{
    MCCoopOrder order = BayOrderOf(MCCoopOp::RefitMech, place, mech);
    order.Value = static_cast<int16_t>(ok);
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::RefitForce(bool ok)
{
    MCCoopOrder order = OrderOf(MCCoopOp::RefitForce, 0, "");
    order.Value = static_cast<int16_t>(ok);
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::FitPart(MCCoopBayList place, int16_t mech, uint8_t masterID)
{
    MCCoopOrder order = BayOrderOf(MCCoopOp::FitPart, place, mech);
    order.Other = masterID;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::TakeOutPart(MCCoopBayList place, int16_t mech, uint8_t masterID,
                                                      uint8_t itemNum)
{
    MCCoopOrder order = BayOrderOf(MCCoopOp::TakeOutPart, place, mech);
    order.Other = masterID;
    order.Value = itemNum;
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::MovePilot(int16_t from, int16_t to)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const auto fileOf = [&logistics](int16_t mech)
    {
        return logistics != nullptr
                   ? NameAt(logistics->ForceMechList->Mechs, mech, [](const MCLogMech& held) { return held.FileName; })
                   : std::string();
    };

    MCCoopOrder order = OrderOf(MCCoopOp::MovePilot, from, fileOf(from));
    order.Other = to;
    order.OtherName = fileOf(to);
    return Give(std::move(order));
}

std::optional<MCCoopAnswer> MCCoopOrders::RefitSpares(MCCoopBayList place, int16_t mech)
{
    return Give(BayOrderOf(MCCoopOp::RefitSpares, place, mech));
}

std::optional<MCCoopAnswer> MCCoopOrders::StripUnrepaired(MCCoopBayList place, int16_t mech)
{
    return Give(BayOrderOf(MCCoopOp::StripUnrepaired, place, mech));
}
