#include "stdafx.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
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

#include <algorithm>
#include <deque>
#include <format>
#include <limits>
#include <type_traits>
#include <variant>

namespace
{
    using MCPlanningActions::MCAway;

    /// <summary>A co-op guest's order out, as the screen named its things, for the sentence its refusal says.</summary>
    struct MCOut
    {
        /// <summary>Its number (MCCoopSession::OrdersSent then): the seat state answering it names it.</summary>
        uint16_t Number = 0;
        MCCoopOrder Order;
        /// <summary>What it acts on (a unit's file, a MechWarrior's callsign, a part's name), and what on (a 'Mech boarded).</summary>
        std::string Thing;
        std::string Other;
    };

    /// <summary>
    /// This game's orders out (a co-op guest's), oldest first, each shown here at once: until its answer comes they're
    /// done again on each seat state the host sends (Reconcile).
    /// </summary>
    std::deque<MCOut> TheOut;
    /// <summary>
    /// A guest's repair knob moved and shown, its order not yet sent: a drag moves it every frame, so its last place
    /// goes at most every <c>OwnSeatGap</c> (Tend), and before any other order (Send).
    /// </summary>
    std::optional<MCOut> TheKnobWanted;
    /// <summary>When a guest's knob order last went (SDL_GetTicks); none yet.</summary>
    std::optional<uint64_t> TheKnobSent;
    /// <summary>Whether a screen said it holds something (Busy) this frame, and the last.</summary>
    bool TheBusy = false;
    bool TheWasBusy = false;
    /// <summary>The refusals answered and not yet taken (TakeAnswer), oldest first.</summary>
    std::deque<MCPlanningActions::MCAnswered> TheAnswers;
    /// <summary>
    /// A pick-up held (Assign, TakeOut): a guest's, its order begun (the MechWarrior's spare place and callsign; the
    /// 'Mech's place and file, the part and copy), for its put-down to send.
    /// </summary>
    std::optional<MCCoopOrder> TheLift;

    /// <summary>A part taken out of its 'Mech (TakeOut) and held.</summary>
    struct MCTakenOut
    {
        std::weak_ptr<MCLogMech> Mech;
        MCMechBay::MCTaken Taken;
    };

    /// <summary>
    /// Port-only (Redux HD): what a screen holds in hand out of its place, on any game (a part taken out of its 'Mech, a
    /// MechWarrior picked up off the spares, a spare's copy off its row), put back for a save made meanwhile
    /// (MCHandEmptied). The host's own seat isn't sent mid-carry (Tend): a save its disk didn't take would read the
    /// seat back under it.
    /// </summary>
    std::variant<std::monostate, MCTakenOut, std::weak_ptr<MCLogWarrior>, std::weak_ptr<MCLogInventoryItem>> TheHand;

    /// <summary>Whether a screen holds something in hand (TheHand).</summary>
    bool HandHeld()
    {
        return !std::holds_alternative<std::monostate>(TheHand);
    }

    /// <summary>The one of <paramref name="lists"/>' things that is <paramref name="thing"/>; none when it's in none of them.</summary>
    template <class Thing>
    std::shared_ptr<Thing> SharedOf(std::initializer_list<const std::vector<std::shared_ptr<Thing>>*> lists,
                                    const Thing& thing)
    {
        for (const std::vector<std::shared_ptr<Thing>>* list : lists)
        {
            if (const auto found = std::ranges::find_if(*list, [&thing](const std::shared_ptr<Thing>& in)
                                                        { return in.get() == &thing; });
                found != list->end())
            {
                return *found;
            }
        }

        return nullptr;
    }

    /// <summary>The co-op host's own seat changed by its actions since it was last sent (Tend).</summary>
    bool TheOwnSeatChanged = false;
    /// <summary>The co-op guests' orders the host has done on the shop its screens show (ChangedElsewhere).</summary>
    uint64_t TheChangesElsewhere = 0;
    /// <summary>
    /// The least time between two sends of the co-op host's own seat while it changes, in milliseconds (SDL_GetTicks):
    /// a slider dragged would otherwise save the campaign, and keep it on disk, every frame.
    /// </summary>
    constexpr uint64_t OwnSeatGap = 250;
    /// <summary>When the co-op host's own seat was last sent (SDL_GetTicks); none yet.</summary>
    std::optional<uint64_t> TheOwnSeatSent;

    /// <summary>The most a list's row an order names can be (its index is an int16_t).</summary>
    constexpr size_t MostRow = static_cast<size_t>(std::numeric_limits<int16_t>::max());

    /// <summary>The co-op session whose planning this game's seat is in (MCCoopSession::OwnSeatIn); none outside one.</summary>
    MCOptionalRef<MCCoopSession> Planning()
    {
        const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
        return session.has_value() && session->get().OwnSeatIn.has_value() ? session : std::nullopt;
    }

    /// <summary>Whether this game hosts the co-op campaign it plans.</summary>
    bool Hosting()
    {
        const MCOptionalRef<MCCoopSession> session = Planning();
        return session.has_value() && session->get().Hosting;
    }

    /// <summary>The co-op host's own seat changed here: sent at a frame's end (Tend).</summary>
    void Changed()
    {
        if (Hosting())
        {
            TheOwnSeatChanged = true;
        }
    }

    /// <summary>
    /// What was just bought or hired on a co-op seat numbered (the workspace's SPEC-coop.md, "Planning orders"): the
    /// numbers its order took (MCCoopOrders::Numbered), as the host gives them.
    /// </summary>
    void NumberBought()
    {
        if (Planning().has_value())
        {
            GlobalLog()->GiveSeatNumbers();
        }
    }

    /// <summary>The row of <paramref name="thing"/> in <paramref name="list"/>; none when it isn't there.</summary>
    template <class Listed, class Thing>
    std::optional<int16_t> RowOf(const std::vector<std::shared_ptr<Listed>>& list, const Thing& thing)
    {
        const auto found = std::ranges::find_if(list, [&thing](const std::shared_ptr<Listed>& in)
                                                { return static_cast<const void*>(in.get()) == &thing; });

        if (found == list.end() || static_cast<size_t>(found - list.begin()) > MostRow)
        {
            return std::nullopt;
        }

        return static_cast<int16_t>(found - list.begin());
    }

    /// <summary>The callsign of the MechWarrior aboard <paramref name="mech"/>; empty with none.</summary>
    std::string CallsignAboard(const MCLogistics& logistics, const MCLogMech& mech)
    {
        std::shared_ptr<MCLogWarrior> pilot;

        if (mech.PilotIndex >= 0)
        {
            logistics.AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);
        }

        return pilot != nullptr ? pilot->Callsign : std::string();
    }

    /// <summary>
    /// <paramref name="warrior"/> aboard <paramref name="mech"/> as the 'MECH BAY's drag does it: one aboard back to the
    /// spares first, then the pick-up's Assign and the put-down's Board.
    /// </summary>
    void BoardPilotHere(MCLogWarrior& warrior, MCLogMech& mech)
    {
        const MCLogistics& logistics = *GlobalLog();

        if (mech.PilotIndex >= 0 && MCMechBay::PilotOut(mech) != nullptr)
        {
            logistics.NumberPilots();
        }

        MCMechBay::Assign(warrior);
        MCMechBay::Board(warrior, mech, mech.SlotIndex);
        logistics.NumberPilots();
    }

    /// <summary>
    /// A guest's order sent to the host, numbered, kept as out with its things' names (<paramref name="thing"/>,
    /// <paramref name="other"/>) until its answer.
    /// </summary>
    void SendNow(MCCoopOrder order, std::string thing, std::string other = {})
    {
        MCCoopSession& session = *Planning();
        order = MCCoopOrders::Numbered(std::move(order));
        session.SendOrder(order);
        order.Number = session.OrdersSent;
        SDL_Log("Planning: order %u (operation %u on %s) sent to the co-op host", order.Number,
                static_cast<uint32_t>(order.Op), thing.c_str());
        TheOut.push_back(MCOut{
            .Number = order.Number, .Order = std::move(order), .Thing = std::move(thing), .Other = std::move(other)});
    }

    /// <summary>Whether <paramref name="order"/> was made on the seat this game plans now (the host may have moved its player).</summary>
    bool OnThisSeat(const MCCoopOrder& order)
    {
        const MCOptionalRef<MCCoopSession> session = Planning();
        return session.has_value() && session->get().OwnSeatIn == size_t{order.Seat};
    }

    /// <summary>The knob's last place waiting (<c>TheKnobWanted</c>) sent now; one of another seat's 'Mech goes nowhere.</summary>
    void SendKnob()
    {
        if (std::optional<MCOut> knob = std::exchange(TheKnobWanted, std::nullopt);
            knob.has_value() && OnThisSeat(knob->Order))
        {
            SendNow(std::move(knob->Order), std::move(knob->Thing));
            TheKnobSent = SDL_GetTicks();
        }
    }

    /// <summary>A guest's order sent as <see cref="SendNow"/>, after the knob's last place if one waits.</summary>
    void Send(MCCoopOrder order, std::string thing, std::string other = {})
    {
        SendKnob();
        SendNow(std::move(order), std::move(thing), std::move(other));
    }

    /// <summary>
    /// A guest's buy or sale (<paramref name="op"/>) of <paramref name="quantity"/> of <paramref name="part"/>, in as many
    /// orders as it takes: a host reads no order for more than a deal's most (MCStore::MostInADeal).
    /// </summary>
    void SendParts(MCCoopOp op, const MCLogInventoryItem& part, int32_t quantity)
    {
        for (int32_t left = quantity; left > 0; left -= MCStore::MostInADeal)
        {
            const int32_t count = std::min(left, MCStore::MostInADeal);
            Send(MCCoopOrder{.Op = op, .Index = part.MasterID, .Count = static_cast<int16_t>(count)},
                 MasterComponentList[part.MasterID].Name);
        }
    }

    /// <summary>A guest's action on a thing its seat's lists don't hold: nothing sent (logged).</summary>
    std::unexpected<MCAway> NotHeld(std::string_view action, std::string_view thing)
    {
        SDL_Log("Planning: %.*s of %.*s not sent to the co-op host: this seat's lists don't hold it",
                static_cast<int>(action.size()), action.data(), static_cast<int>(thing.size()), thing.data());
        return std::unexpected(MCAway::NotHeld);
    }

    /// <summary>What a sale did here: the seat changed, or the store's refusal (<paramref name="why"/>).</summary>
    std::expected<void, MCAway> Sold(MCStore::MCRefusal why)
    {
        if (why != MCStore::MCRefusal::None)
        {
            return std::unexpected(MCAway::Refused);
        }

        Changed();
        return {};
    }

    /// <summary>
    /// The force's or the spares' 'Mech <paramref name="mech"/> as an order names it: its list, row and file; none when
    /// this seat holds it in neither.
    /// </summary>
    std::optional<MCCoopOrder> MechOrder(MCCoopOp op, const MCLogMech& mech)
    {
        const MCLogistics& logistics = *GlobalLog();

        if (const std::optional<int16_t> row = RowOf(logistics.ForceMechList->Mechs, mech); row.has_value())
        {
            return MCCoopOrder{
                .Op = op, .Index = *row, .Unit = mech.SeatNumber, .Name = mech.FileName, .Place = MCCoopBayList::Force};
        }

        if (const std::optional<int16_t> row = RowOf(logistics.MechList->Mechs, mech); row.has_value())
        {
            return MCCoopOrder{
                .Op = op, .Index = *row, .Unit = mech.SeatNumber, .Name = mech.FileName, .Place = MCCoopBayList::Spare};
        }

        return std::nullopt;
    }

    /// <summary>
    /// The spare MechWarrior <paramref name="warrior"/> as an order names them: the place the pick-up took them from
    /// (Assign moved them out of the spares), else theirs among the spares; none when neither.
    /// </summary>
    std::optional<int16_t> SpareRow(const MCLogWarrior& warrior)
    {
        if (TheLift.has_value() && TheLift->Op == MCCoopOp::BoardPilot && TheLift->Unit == warrior.SeatNumber)
        {
            return TheLift->Index;
        }

        return RowOf(GlobalLog()->WarriorList->Warriors, warrior);
    }

    /// <summary>What a refusal of <paramref name="out"/> says it did not do ("wasn't bought"), after its thing.</summary>
    std::string NotDone(const MCOut& out)
    {
        switch (out.Order.Op)
        {
            case MCCoopOp::BuyMechs:
            case MCCoopOp::BuyVehicles:
            case MCCoopOp::BuyParts:
                return "wasn't bought";
            case MCCoopOp::HirePilot:
                return "wasn't hired";
            case MCCoopOp::SellMech:
            case MCCoopOp::SellVehicle:
            case MCCoopOp::SellParts:
                return "wasn't sold";
            case MCCoopOp::FirePilot:
                return "wasn't dismissed";
            case MCCoopOp::JoinForce:
                return "didn't join the force";
            case MCCoopOp::LeaveForce:
                return "didn't leave the force";
            case MCCoopOp::BoardPilot:
                return std::format("didn't board the {}", out.Other);
            case MCCoopOp::MovePilot:
                return std::format("didn't move to the {}", out.Other);
            case MCCoopOp::PilotOut:
                return std::format("didn't leave the {}", out.Other);
            case MCCoopOp::RepairMech:
            case MCCoopOp::RepairForce:
            case MCCoopOp::MoveKnob:
                return "wasn't repaired";
            case MCCoopOp::RefitMech:
            case MCCoopOp::RefitForce:
            case MCCoopOp::RefitSpares:
                return "wasn't refitted";
            case MCCoopOp::StripUnrepaired:
                return "kept its damaged parts";
            case MCCoopOp::FitPart:
                return "wasn't fitted";
            case MCCoopOp::TakeOutPart:
                return "wasn't taken out";
            case MCCoopOp::SaveTaken:
                break;
        }

        return "wasn't changed";
    }

    /// <summary>
    /// Why the buy <paramref name="order"/> can't be made, asked of this game's shop and seat: the host's own, as its answer
    /// left them (Reconcile); none when they'd allow it now, or have no such thing.
    /// </summary>
    MCStore::MCRefusal WhyNotBought(const MCCoopOrder& order)
    {
        const MCLogistics& logistics = *GlobalLog();
        const auto row = static_cast<size_t>(order.Index);

        if (order.Op == MCCoopOp::BuyMechs && row < logistics.PurMechList->Mechs.size())
        {
            const auto& variants = logistics.PurMechList->Mechs[row]->Variants;
            const auto variant = static_cast<size_t>(order.Other);

            if (variant < variants.size() && variants[variant] != nullptr)
            {
                return MCStore::WhyNotBuy(*variants[variant], order.Count);
            }
        }
        else if (order.Op == MCCoopOp::BuyVehicles && row < logistics.PurVehicleList->Vehicles.size() &&
                 logistics.PurVehicleList->Vehicles[row]->Data != nullptr)
        {
            return MCStore::WhyNotBuy(*logistics.PurVehicleList->Vehicles[row]->Data, order.Count);
        }
        else if (order.Op == MCCoopOp::BuyParts)
        {
            const MCInventoryList& parts = *logistics.PurchaseComponents;

            if (const std::shared_ptr<MCLogInventoryItem> part =
                    parts.GetItemInfo(parts.GetIndexFromMasterID(static_cast<uint8_t>(order.Index)));
                part != nullptr)
            {
                return MCStore::WhyNotBuy(*part, order.Count);
            }
        }
        else if (order.Op == MCCoopOp::HirePilot && row < logistics.PurPilotList->Pilots.size())
        {
            return MCStore::WhyNotHire(*logistics.PurPilotList->Pilots[row]);
        }

        return MCStore::MCRefusal::None;
    }

    /// <summary>A refused buy's why, as a sentence ends with it; empty for none.</summary>
    std::string_view BuyWords(MCStore::MCRefusal why)
    {
        switch (why)
        {
            case MCStore::MCRefusal::Full:
                return "no room for more units";
            case MCStore::MCRefusal::SoldOut:
                return "none left";
            case MCStore::MCRefusal::FewerLeft:
                return "not that many left";
            case MCStore::MCRefusal::TooPoor:
                return "not enough RP";
            case MCStore::MCRefusal::None:
            case MCStore::MCRefusal::Required:
            case MCStore::MCRefusal::NotSpare:
                break;
        }

        return {};
    }

    /// <summary>Why the host refused <paramref name="out"/>, as single player's rules would have (its likely why).</summary>
    std::string_view RefusedWhy(const MCOut& out)
    {
        switch (out.Order.Op)
        {
            case MCCoopOp::BuyMechs:
            case MCCoopOp::BuyVehicles:
            case MCCoopOp::BuyParts:
            case MCCoopOp::HirePilot:
            {
                if (const std::string_view why = BuyWords(WhyNotBought(out.Order)); !why.empty())
                {
                    return why;
                }

                break;
            }
            case MCCoopOp::SellMech:
            case MCCoopOp::SellVehicle:
                return "the mission needs it";
            case MCCoopOp::SellParts:
                return "not that many left";
            case MCCoopOp::JoinForce:
                return "the force is full";
            case MCCoopOp::RepairMech:
            case MCCoopOp::RepairForce:
                return "nothing to repair";
            case MCCoopOp::MoveKnob:
                return "not enough RP";
            case MCCoopOp::RefitMech:
            case MCCoopOp::RefitForce:
                return out.Order.OtherName.empty() ? "nothing to refit" : "the store's parts or your RP have changed";
            case MCCoopOp::RefitSpares:
            case MCCoopOp::StripUnrepaired:
                return "nothing to refit";
            case MCCoopOp::FitPart:
                return "it doesn't fit";
            case MCCoopOp::BoardPilot:
            case MCCoopOp::MovePilot:
                return "it can't take a MechWarrior";
            case MCCoopOp::FirePilot:
            case MCCoopOp::LeaveForce:
            case MCCoopOp::PilotOut:
            case MCCoopOp::TakeOutPart:
            case MCCoopOp::SaveTaken:
                break;
        }

        return "the host refused it";
    }

    /// <summary>
    /// Whether the co-op host's buy of <paramref name="quantity"/> of <paramref name="thing"/> (<paramref name="op"/>'s)
    /// finds <paramref name="left"/> in the store (StillSold); when not, its refusal answered, naming it.
    /// </summary>
    bool StockHolds(MCCoopOp op, std::string_view thing, int32_t quantity, int32_t left)
    {
        if (!Hosting() || left >= quantity)
        {
            return true;
        }

        const MCOut out{.Order = {.Op = op}, .Thing = std::string(thing)};
        TheAnswers.push_back(
            MCPlanningActions::MCAnswered{.Order = out.Order,
                                          .Answer = MCCoopAnswer::Refused,
                                          .Sentence = std::format("{} {}: {}.", out.Thing, NotDone(out),
                                                                  left == 0 ? "none left" : "not that many left")});
        return false;
    }

    /// <summary>The one sentence a refused <paramref name="out"/> says, naming its thing.</summary>
    std::string Sentence(const MCOut& out, MCCoopAnswer answer)
    {
        const std::string_view why = answer == MCCoopAnswer::NotThere ? "it isn't there any more" : RefusedWhy(out);
        return std::format("{} {}: {}.", out.Thing, NotDone(out), why);
    }

    /// <summary>Of <paramref name="list"/>'s rows matching <paramref name="matches"/>, the one nearest <paramref name="row"/>.</summary>
    template <class Unit, class Matches>
    std::shared_ptr<MCLogPart> Nearest(const std::vector<std::shared_ptr<Unit>>& list, size_t row, Matches matches)
    {
        std::shared_ptr<MCLogPart> best;
        size_t bestDistance = std::numeric_limits<size_t>::max();

        for (size_t at = 0; at < list.size(); at++)
        {
            const size_t distance = at > row ? at - row : row - at;

            if (matches(*list[at]) && distance < bestDistance)
            {
                best = list[at];
                bestDistance = distance;
            }
        }

        return best;
    }

    /// <summary>The unit of <paramref name="key"/> in <paramref name="list"/> (its file and MechWarrior, else its file), nearest its row.</summary>
    template <class Unit>
    std::shared_ptr<MCLogPart> Matching(const MCLogistics& logistics, const std::vector<std::shared_ptr<Unit>>& list,
                                        const MCPlanningActions::MCUnitKey& key, bool callsign)
    {
        return Nearest(list, key.Row,
                       [&](const Unit& unit)
                       {
                           if (unit.FileName != key.File)
                           {
                               return false;
                           }

                           if constexpr (std::is_same_v<Unit, MCLogMech>)
                           {
                               return !callsign || CallsignAboard(logistics, unit) == key.Callsign;
                           }

                           return true;
                       });
    }

    /// <summary>
    /// <paramref name="key"/> found by its number in either list, where it has one; else in its own list (<paramref
    /// name="same"/>), its file and MechWarrior's, else (with <paramref name="nearest"/>) its file's alone; then so in the
    /// other; with <paramref name="nearest"/>, else its own list's nearest row. A numbered one gone is found no further
    /// without <paramref name="nearest"/>; with it, as one with no number.
    /// </summary>
    template <class Unit>
    std::shared_ptr<MCLogPart> FindIn(const MCLogistics& logistics, const std::vector<std::shared_ptr<Unit>>& same,
                                      const std::vector<std::shared_ptr<Unit>>& other,
                                      const MCPlanningActions::MCUnitKey& key, bool nearest)
    {
        if (key.Number != 0)
        {
            for (const std::vector<std::shared_ptr<Unit>>* list : {&same, &other})
            {
                if (const auto found = std::ranges::find(*list, key.Number, &Unit::SeatNumber); found != list->end())
                {
                    return *found;
                }
            }

            if (!nearest)
            {
                return nullptr;
            }
        }

        for (const std::vector<std::shared_ptr<Unit>>* list : {&same, &other})
        {
            for (const bool callsign : {true, false})
            {
                if (std::shared_ptr<MCLogPart> found = Matching(logistics, *list, key, callsign);
                    found != nullptr && (callsign || nearest))
                {
                    return found;
                }
            }
        }

        return same.empty() || !nearest ? nullptr : same[std::min(key.Row, same.size() - 1)];
    }
}

bool MCPlanningActions::Guest()
{
    const MCOptionalRef<MCCoopSession> session = Planning();
    return session.has_value() && !session->get().Hosting;
}

bool MCPlanningActions::Repairs()
{
    return MultiPlayer() == nullptr || Planning().has_value();
}

bool MCPlanningActions::Waiting()
{
    const MCOptionalRef<MCCoopSession> session = Planning();
    return session.has_value() && !session->get().Hosting && session->get().OrdersSent != session->get().OrdersAnswered;
}

bool MCPlanningActions::AheadOfHost()
{
    return Waiting() || Holding() || TheKnobWanted.has_value();
}

uint64_t MCPlanningActions::Replaced()
{
    return MCCoopCompany::ImagesRead() + TheChangesElsewhere;
}

void MCPlanningActions::ChangedElsewhere()
{
    ++TheChangesElsewhere;
}

void MCPlanningActions::Busy()
{
    TheBusy = true;
}

bool MCPlanningActions::Holding()
{
    return TheBusy || TheWasBusy;
}

void MCPlanningActions::Tend()
{
    const MCOptionalRef<MCCoopSession> session = Planning();
    TheWasBusy = std::exchange(TheBusy, false);

    // A guest's seat states held under the player's hand, taken on the first frame it holds nothing; its copy kept
    // once the seat is the host's.
    if (session.has_value() && !TheWasBusy)
    {
        session->get().TakeHeldSeatStates();
        session->get().KeepIfDue();
    }

    // Outside a co-op planning nothing is out, held or to send.
    if (!session.has_value())
    {
        TheOut.clear();
        TheAnswers.clear();
        TheKnobWanted.reset();
        TheKnobSent.reset();
        TheLift.reset();
        TheHand = {};
        TheOwnSeatChanged = false;
        TheOwnSeatSent.reset();
        return;
    }

    if (session->get().Hosting)
    {
        session->get().TellTopUps();
    }

    // A guest's knob dragged: its last place sent at most every OwnSeatGap.
    if (TheKnobWanted.has_value() && (!TheKnobSent.has_value() || SDL_GetTicks() - *TheKnobSent >= OwnSeatGap))
    {
        SendKnob();
    }

    if (TheOwnSeatSent.has_value() && SDL_GetTicks() - *TheOwnSeatSent < OwnSeatGap)
    {
        return;
    }

    SendOwnSeat();
}

void MCPlanningActions::SendOwnSeat()
{
    const MCOptionalRef<MCCoopSession> session = Planning();

    // Nor under the host's hand (a deal's window, a carry, a knob): a save its disk doesn't take undoes the change, its
    // lists read back.
    if (!session.has_value() || !TheOwnSeatChanged || HandHeld() || Holding() || !session->get().Hosting)
    {
        return;
    }

    TheOwnSeatChanged = false;
    TheOwnSeatSent = SDL_GetTicks();
    session->get().OwnSeatChanged();
}

std::optional<MCPlanningActions::MCAnswered> MCPlanningActions::TakeAnswer()
{
    if (TheAnswers.empty())
    {
        return std::nullopt;
    }

    MCAnswered answered = std::move(TheAnswers.front());
    TheAnswers.pop_front();
    return answered;
}

void MCPlanningActions::Reconcile(uint16_t order, MCCoopAnswer answer, bool replaced)
{
    // The answered order (and any before it, whose answers this game missed) no longer out; a refusal's sentence kept.
    if (order != 0 && std::ranges::any_of(TheOut, [order](const MCOut& out) { return out.Number == order; }))
    {
        while (!TheOut.empty())
        {
            const MCOut out = std::move(TheOut.front());
            TheOut.pop_front();

            if (out.Number == order)
            {
                if (answer != MCCoopAnswer::Done)
                {
                    TheAnswers.push_back(
                        MCAnswered{.Order = out.Order, .Answer = answer, .Sentence = Sentence(out, answer)});
                }

                break;
            }
        }
    }

    if (!replaced)
    {
        return;
    }

    // The orders still out shown again on the host's seat, as the host will do them: those made on this seat (one made
    // before the host moved this player to another is refused).
    for (const MCOut& out : TheOut)
    {
        if (!OnThisSeat(out.Order))
        {
            continue;
        }

        if (const MCCoopAnswer again = MCCoopOrders::Apply(out.Order); again != MCCoopAnswer::Done)
        {
            SDL_Log("Planning: order %u (operation %u) not shown again on the host's seat: answer %u", out.Number,
                    static_cast<uint32_t>(out.Order.Op), static_cast<uint32_t>(again));
        }
    }

    // A knob's place not yet sent, too.
    if (TheKnobWanted.has_value() && OnThisSeat(TheKnobWanted->Order))
    {
        MCCoopOrders::Apply(TheKnobWanted->Order);
    }
}

std::string MCPlanningActions::WaitingOn()
{
    return TheOut.empty() ? std::string() : TheOut.front().Thing;
}

std::vector<MCCoopOrder> MCPlanningActions::OrdersOut()
{
    std::vector<MCCoopOrder> orders;
    std::ranges::transform(TheOut, std::back_inserter(orders), &MCOut::Order);
    return orders;
}

// MCStore's

bool MCPlanningActions::StillSold(const MCPurMech& purMech, int32_t quantity)
{
    const bool shown = purMech.CurVariant >= 0 && static_cast<size_t>(purMech.CurVariant) < purMech.Variants.size() &&
                       purMech.Variants[static_cast<size_t>(purMech.CurVariant)] != nullptr;
    const MCPurMechData* data = shown ? purMech.Variants[static_cast<size_t>(purMech.CurVariant)].get() : nullptr;
    return data == nullptr ||
           StockHolds(MCCoopOp::BuyMechs, data->Name, quantity,
                      data->NumAvailable == 0 ? 0 : std::min(MaxPurchase(data->NumAvailable), quantity));
}

bool MCPlanningActions::StillSold(const MCPurPilotData& pilot)
{
    return StockHolds(MCCoopOp::HirePilot, pilot.Callsign, 1, pilot.Status == MCPurPilotData::ForHire ? 1 : 0);
}

bool MCPlanningActions::StillSold(const MCLogInventoryItem& part, int32_t quantity)
{
    return StockHolds(MCCoopOp::BuyParts, MasterComponentList[part.MasterID].Name, quantity,
                      MCStore::MostParts(part.Count));
}

bool MCPlanningActions::StillSold(const MCPurVehicle& purVehicle, int32_t quantity)
{
    const MCPurVehicleData* data = purVehicle.Data.get();
    return data == nullptr ||
           StockHolds(MCCoopOp::BuyVehicles, data->Name, quantity,
                      data->NumAvailable == 0 ? 0 : std::min(MaxPurchase(data->NumAvailable), quantity));
}

MCPlanningActions::MCActed<void> MCPlanningActions::BuyMechs(MCPurMech& purMech, int32_t quantity, int32_t each)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->PurMechList->Mechs, purMech);
        const bool shown = purMech.CurVariant >= 0 &&
                           static_cast<size_t>(purMech.CurVariant) < purMech.Variants.size() &&
                           purMech.Variants[static_cast<size_t>(purMech.CurVariant)] != nullptr;

        if (!row.has_value() || !shown)
        {
            return NotHeld("a buy", "a store 'Mech");
        }

        const MCPurMechData& data = *purMech.Variants[static_cast<size_t>(purMech.CurVariant)];
        Send(MCCoopOrder{.Op = MCCoopOp::BuyMechs,
                         .Index = *row,
                         .Other = static_cast<int16_t>(purMech.CurVariant),
                         .Count = static_cast<int16_t>(quantity),
                         .Name = data.FileName},
             data.Name);
    }

    MCStore::BuyMechs(purMech, quantity, each);
    NumberBought();
    Changed();
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::HirePilot(MCPurPilotData& pilot, int32_t cost)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->PurPilotList->Pilots, pilot);

        if (!row.has_value())
        {
            return NotHeld("a hire", pilot.Callsign);
        }

        Send(MCCoopOrder{.Op = MCCoopOp::HirePilot, .Index = *row, .Name = pilot.FileName}, pilot.Callsign);
    }

    MCStore::HirePilot(pilot, cost);
    NumberBought();
    Changed();
    return {};
}

MCPlanningActions::MCActed<MCStore::MCPartRow> MCPlanningActions::BuyParts(MCLogInventoryItem& part, int32_t quantity,
                                                                           int32_t each,
                                                                           std::shared_ptr<MCLogInventoryItem>& spare)
{
    if (Guest())
    {
        SendParts(MCCoopOp::BuyParts, part, quantity);
    }

    const MCStore::MCPartRow row = MCStore::BuyParts(part, quantity, each, spare);
    Changed();
    return row;
}

MCPlanningActions::MCActed<void> MCPlanningActions::BuyVehicles(MCPurVehicle& purVehicle, int32_t quantity,
                                                                int32_t each)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->PurVehicleList->Vehicles, purVehicle);

        if (!row.has_value() || purVehicle.Data == nullptr)
        {
            return NotHeld("a buy", "a store vehicle");
        }

        Send(MCCoopOrder{.Op = MCCoopOp::BuyVehicles,
                         .Index = *row,
                         .Count = static_cast<int16_t>(quantity),
                         .Name = purVehicle.Data->FileName},
             purVehicle.Data->Name);
    }

    MCStore::BuyVehicles(purVehicle, quantity, each);
    NumberBought();
    Changed();
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::SellUnit(MCLogPart& sold)
{
    if (!MCStore::Offer(sold))
    {
        return std::unexpected(MCAway::Refused);
    }

    if (Guest())
    {
        const bool mech = sold.PartType == MCLogPart::MechPart;
        const std::optional<int16_t> row =
            mech ? RowOf(GlobalLog()->MechList->Mechs, sold) : RowOf(GlobalLog()->VehicleList->Vehicles, sold);

        if (!row.has_value())
        {
            return NotHeld("a sale", sold.FileName);
        }

        Send(MCCoopOrder{.Op = mech ? MCCoopOp::SellMech : MCCoopOp::SellVehicle, .Index = *row, .Name = sold.FileName},
             sold.FileName);
    }

    return Sold(MCStore::Sell(sold));
}

MCPlanningActions::MCActed<void> MCPlanningActions::FirePilot(MCLogWarrior& warrior)
{
    if (!MCStore::Offer(warrior))
    {
        return std::unexpected(MCAway::Refused);
    }

    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->WarriorList->Warriors, warrior);

        if (!row.has_value())
        {
            return NotHeld("a dismissal", warrior.Callsign);
        }

        Send(
            MCCoopOrder{.Op = MCCoopOp::FirePilot, .Index = *row, .Unit = warrior.SeatNumber, .Name = warrior.Callsign},
            warrior.Callsign);
    }

    return Sold(MCStore::Sell(warrior));
}

MCPlanningActions::MCActed<void> MCPlanningActions::SellParts(MCLogInventoryItem& sold, int32_t quantity)
{
    if (quantity < 1 || quantity > MCStore::Offer(sold).Most)
    {
        return std::unexpected(MCAway::Refused);
    }

    if (Guest())
    {
        SendParts(MCCoopOp::SellParts, sold, quantity);
    }

    return Sold(MCStore::Sell(sold, quantity));
}

// MCMechBay's

MCPlanningActions::MCActed<void> MCPlanningActions::Assign(MCLogWarrior& warrior)
{
    if (Guest())
    {
        // The pick-up's place among the spares, before it moves them out of it, for the put-down's order.
        const std::optional<int16_t> row = RowOf(GlobalLog()->WarriorList->Warriors, warrior);
        TheLift =
            row.has_value()
                ? std::optional(MCCoopOrder{
                      .Op = MCCoopOp::BoardPilot, .Index = *row, .Unit = warrior.SeatNumber, .Name = warrior.Callsign})
                : std::nullopt;
    }

    TheHand = std::weak_ptr(SharedOf({&GlobalLog()->WarriorList->Warriors}, warrior));
    MCMechBay::Assign(warrior);
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::Unassign(MCLogWarrior& warrior)
{
    MCMechBay::Unassign(warrior);
    TheLift.reset();
    TheHand = {};
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::Board(MCLogWarrior& warrior, MCLogMech& mech, int32_t row)
{
    TheHand = {};

    if (Guest())
    {
        const std::optional<int16_t> spare = SpareRow(warrior);
        const std::optional<int16_t> force = RowOf(GlobalLog()->ForceMechList->Mechs, mech);
        TheLift.reset();

        if (!spare.has_value() || !force.has_value())
        {
            return NotHeld("a boarding", warrior.Callsign);
        }

        Send(MCCoopOrder{.Op = MCCoopOp::BoardPilot,
                         .Index = *spare,
                         .Other = *force,
                         .Unit = warrior.SeatNumber,
                         .Name = warrior.Callsign,
                         .OtherName = mech.FileName},
             warrior.Callsign, mech.FileName);
    }

    MCMechBay::Board(warrior, mech, row);
    Changed();
    return {};
}

MCPlanningActions::MCActed<std::shared_ptr<MCLogWarrior>> MCPlanningActions::PilotOut(MCLogMech& mech)
{
    if (Guest())
    {
        const std::optional<int16_t> force = RowOf(GlobalLog()->ForceMechList->Mechs, mech);

        if (!force.has_value())
        {
            return NotHeld("a MechWarrior's leaving", mech.FileName);
        }

        Send(MCCoopOrder{.Op = MCCoopOp::PilotOut, .Index = *force, .Name = mech.FileName},
             CallsignAboard(*GlobalLog(), mech), mech.FileName);
    }

    std::shared_ptr<MCLogWarrior> pilot = MCMechBay::PilotOut(mech);

    if (pilot != nullptr)
    {
        Changed();
    }

    return pilot;
}

MCPlanningActions::MCActed<std::optional<MCMechBay::MCTaken>> MCPlanningActions::TakeOut(MCLogMech& mech,
                                                                                         const MCLogInventoryItem& item,
                                                                                         uint8_t itemNum)
{
    // Port-only (the workspace's SPEC-coop.md, "Between missions"): the copy by its number as a save would give it now, as
    // the host's, which saves after each order, has it by then (the last order's may not have come back yet).
    if (Planning().has_value())
    {
        const auto copy = std::ranges::find(item.Stats, int32_t{itemNum}, &MCLogInventoryStat::ItemNum);

        if (copy != item.Stats.end())
        {
            const std::shared_ptr<MCLogInventoryStat> picked = *copy;
            MCMissionLogisticsBridge::NumberMechItems(mech);
            itemNum = static_cast<uint8_t>(picked->ItemNum);
        }
    }

    if (Guest())
    {
        // The 'Mech and the copy as they are before the pick-up, for the put-down's order.
        std::optional<MCCoopOrder> lift = MechOrder(MCCoopOp::TakeOutPart, mech);

        if (lift.has_value())
        {
            lift->Other = item.MasterID;
            lift->Value = itemNum;
        }

        TheLift = std::move(lift);
    }

    std::optional<MCMechBay::MCTaken> taken = MCMechBay::TakeOut(mech, item, itemNum);
    const MCLogistics& logistics = *GlobalLog();

    if (const std::shared_ptr<MCLogMech> held =
            SharedOf({&logistics.ForceMechList->Mechs, &logistics.MechList->Mechs}, mech);
        taken.has_value() && held != nullptr)
    {
        TheHand = MCTakenOut{.Mech = held, .Taken = *taken};
    }

    return taken;
}

MCPlanningActions::MCActed<MCMechBay::MCSpareRow> MCPlanningActions::ToSpares(
    const MCMechBay::MCTaken& taken, std::shared_ptr<MCLogInventoryItem>& spare)
{
    TheHand = {};

    if (Guest())
    {
        const std::optional<MCCoopOrder> lift = std::exchange(TheLift, std::nullopt);
        const std::string name = MasterComponentList[taken.MasterID].Name;

        if (!lift.has_value() || lift->Op != MCCoopOp::TakeOutPart || lift->Other != taken.MasterID ||
            lift->Value != taken.ItemNum)
        {
            return NotHeld("a part's taking out", name);
        }

        Send(*lift, name);
    }

    const MCMechBay::MCSpareRow row = MCMechBay::ToSpares(taken, spare);
    Changed();
    return row;
}

MCPlanningActions::MCActed<void> MCPlanningActions::PutBack(MCLogMech& mech, const MCMechBay::MCTaken& taken)
{
    // (A save made while it was out, another player's order's, numbered it in its place: MCHandEmptied.)
    MCMechBay::PutBack(mech, taken);
    TheLift.reset();
    TheHand = {};
    return {};
}

int32_t MCPlanningActions::PickUpSpare(const std::shared_ptr<MCLogInventoryItem>& part)
{
    TheHand = std::weak_ptr(part);
    return --part->Count;
}

int32_t MCPlanningActions::PutDownSpare(MCLogInventoryItem& part, bool back)
{
    TheHand = {};
    return back ? ++part.Count : part.Count;
}

MCPlanningActions::MCHandEmptied::MCHandEmptied()
{
    const std::shared_ptr<MCLogistics> held = GlobalLog();

    if (!HandHeld() || held == nullptr)
    {
        return;
    }

    const MCLogistics& logistics = *held;

    // Put back only into the lists it came from: a seat's lists in the logistics now (MCCoopSeatInUse) aren't.
    if (const MCTakenOut* out = std::get_if<MCTakenOut>(&TheHand); out != nullptr)
    {
        if (const std::shared_ptr<MCLogMech> mech = out->Mech.lock();
            mech != nullptr &&
            SharedOf({&logistics.ForceMechList->Mechs, &logistics.MechList->Mechs}, *mech) != nullptr)
        {
            MCMechBay::PutBack(*mech, out->Taken);
            _Emptied = true;
        }
    }
    else if (const auto* warrior = std::get_if<std::weak_ptr<MCLogWarrior>>(&TheHand); warrior != nullptr)
    {
        if (const std::shared_ptr<MCLogWarrior> held = warrior->lock();
            held != nullptr && SharedOf({&logistics.AssignedWarriorList->Warriors}, *held) != nullptr)
        {
            MCMechBay::Unassign(*held);
            _Emptied = true;
        }
    }
    else if (const auto* spare = std::get_if<std::weak_ptr<MCLogInventoryItem>>(&TheHand); spare != nullptr)
    {
        if (const std::shared_ptr<MCLogInventoryItem> held = spare->lock();
            held != nullptr && std::ranges::contains(logistics.ComponentInventory->Items, held))
        {
            ++held->Count;
            _Emptied = true;
        }
    }
}

MCPlanningActions::MCHandEmptied::~MCHandEmptied()
{
    if (!_Emptied)
    {
        return;
    }

    // Taken again as it was: the part by its record (the save numbered it anew), its place and ammunition the same.
    // (The constructor put it back into that 'Mech, still in its lists, so it's there to take.)
    if (MCTakenOut* out = std::get_if<MCTakenOut>(&TheHand); out != nullptr)
    {
        const std::shared_ptr<MCLogMech> mech = out->Mech.lock();

        if (std::optional<MCMechBay::MCTaken> again =
                mech != nullptr ? MCMechBay::TakeOut(*mech, out->Taken.Copy) : std::nullopt;
            again.has_value())
        {
            out->Taken = std::move(*again);
        }
        else
        {
            SDL_Log("Planning: part %u wasn't taken out of its 'Mech again after the save: it stays in the 'Mech",
                    out->Taken.MasterID);
        }
    }
    else if (const auto* warrior = std::get_if<std::weak_ptr<MCLogWarrior>>(&TheHand); warrior != nullptr)
    {
        if (const std::shared_ptr<MCLogWarrior> held = warrior->lock(); held != nullptr)
        {
            MCMechBay::Assign(*held);
        }
    }
    else if (const auto* spare = std::get_if<std::weak_ptr<MCLogInventoryItem>>(&TheHand); spare != nullptr)
    {
        if (const std::shared_ptr<MCLogInventoryItem> held = spare->lock(); held != nullptr)
        {
            --held->Count;
        }
    }
}

MCPlanningActions::MCActed<void> MCPlanningActions::OutOfDrop(MCLogMech& mech)
{
    MCMechBay::OutOfDrop(mech);
    return {};
}

MCPlanningActions::MCActed<bool> MCPlanningActions::Fit(MCLogMech& mech, uint8_t masterID)
{
    if (Guest())
    {
        std::optional<MCCoopOrder> order = MechOrder(MCCoopOp::FitPart, mech);

        if (!order.has_value())
        {
            return NotHeld("a part's fitting", mech.FileName);
        }

        order->Other = masterID;
        Send(*order, MasterComponentList[masterID].Name, mech.FileName);
    }

    const bool fitted = MCMechBay::Fit(mech, masterID);

    if (fitted)
    {
        Changed();
    }

    return fitted;
}

MCPlanningActions::MCActed<std::string> MCPlanningActions::Refit(MCLogMech& mech,
                                                                 std::vector<std::shared_ptr<MCLogInventoryItem>>& used)
{
    if (Guest())
    {
        const std::optional<MCCoopOrder> order = MechOrder(MCCoopOp::RefitSpares, mech);

        if (!order.has_value())
        {
            return NotHeld("a refit", mech.FileName);
        }

        Send(*order, mech.FileName);
    }

    std::string missing = MCMechBay::Refit(mech, used);
    Changed();
    return missing;
}

MCPlanningActions::MCActed<void> MCPlanningActions::StripUnrepaired(MCLogMech& mech)
{
    if (Guest())
    {
        const std::optional<MCCoopOrder> order = MechOrder(MCCoopOp::StripUnrepaired, mech);

        if (!order.has_value())
        {
            return NotHeld("a refit's stripping", mech.FileName);
        }

        Send(*order, mech.FileName);
    }

    MCMechBay::StripUnrepaired(mech);
    Changed();
    return {};
}

MCPlanningActions::MCActed<bool> MCPlanningActions::RepairAll(MCLogMech& mech)
{
    if (Guest())
    {
        const std::optional<MCCoopOrder> order = MechOrder(MCCoopOp::RepairMech, mech);

        if (!order.has_value())
        {
            return NotHeld("a repair", mech.FileName);
        }

        Send(*order, mech.FileName);
    }

    const bool shortOfPoints = MCMechBay::RepairAll(mech);
    Changed();
    return shortOfPoints;
}

MCPlanningActions::MCActed<std::optional<int32_t>> MCPlanningActions::MoveKnob(MCLogMech& mech,
                                                                               const MCMechBay::MCKnobs& knobs,
                                                                               MCMechBay::MCKnob knob, int32_t position)
{
    if (Guest())
    {
        std::optional<MCCoopOrder> order = MechOrder(MCCoopOp::MoveKnob, mech);

        if (!order.has_value())
        {
            return NotHeld("a repair", mech.FileName);
        }

        order->Other = static_cast<int16_t>(knob);
        // (CLASSIC's drag is at any place of the mouse's; the host takes the slider's.)
        order->Value = static_cast<int16_t>(MCMechBay::SliderPlace(knob, position));
        std::optional<int32_t> moved = MCMechBay::MoveKnob(mech, knobs, knob, position);

        // Another knob's, or another 'Mech's, waiting goes first.
        if (TheKnobWanted.has_value() &&
            (TheKnobWanted->Order.Other != order->Other || TheKnobWanted->Order.Unit != order->Unit ||
             TheKnobWanted->Order.Place != order->Place))
        {
            SendKnob();
        }

        if (moved.has_value())
        {
            TheKnobWanted = MCOut{.Order = MCCoopOrders::Numbered(std::move(*order)), .Thing = mech.FileName};
        }

        return moved;
    }

    std::optional<int32_t> moved = MCMechBay::MoveKnob(mech, knobs, knob, position);

    if (moved.has_value())
    {
        Changed();
    }

    return moved;
}

MCPlanningActions::MCActed<bool> MCPlanningActions::JoinForce(MCLogMech& mech)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->MechList->Mechs, mech);

        if (!row.has_value())
        {
            return NotHeld("a 'Mech's joining", mech.FileName);
        }

        Send(MCCoopOrder{.Op = MCCoopOp::JoinForce, .Kind = MCCoopUnitKind::Mech, .Index = *row, .Name = mech.FileName},
             mech.FileName);
    }

    const bool joined = MCMechBay::JoinForce(mech);

    if (joined)
    {
        Changed();
    }

    return joined;
}

MCPlanningActions::MCActed<bool> MCPlanningActions::JoinForce(MCLogVehicle& vehicle)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->VehicleList->Vehicles, vehicle);

        if (!row.has_value())
        {
            return NotHeld("a vehicle's joining", vehicle.FileName);
        }

        Send(
            MCCoopOrder{
                .Op = MCCoopOp::JoinForce, .Kind = MCCoopUnitKind::Vehicle, .Index = *row, .Name = vehicle.FileName},
            vehicle.FileName);
    }

    const bool joined = MCMechBay::JoinForce(vehicle);

    if (joined)
    {
        Changed();
    }

    return joined;
}

MCPlanningActions::MCActed<bool> MCPlanningActions::LeaveForce(MCLogMech& mech)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->ForceMechList->Mechs, mech);

        if (!row.has_value())
        {
            return NotHeld("a 'Mech's leaving", mech.FileName);
        }

        Send(
            MCCoopOrder{.Op = MCCoopOp::LeaveForce, .Kind = MCCoopUnitKind::Mech, .Index = *row, .Name = mech.FileName},
            mech.FileName);
    }

    const bool freed = MCMechBay::LeaveForce(mech);
    Changed();
    return freed;
}

MCPlanningActions::MCActed<void> MCPlanningActions::LeaveForce(MCLogVehicle& vehicle)
{
    if (Guest())
    {
        const std::optional<int16_t> row = RowOf(GlobalLog()->ForceVehicleList->Vehicles, vehicle);

        if (!row.has_value())
        {
            return NotHeld("a vehicle's leaving", vehicle.FileName);
        }

        Send(
            MCCoopOrder{
                .Op = MCCoopOp::LeaveForce, .Kind = MCCoopUnitKind::Vehicle, .Index = *row, .Name = vehicle.FileName},
            vehicle.FileName);
    }

    MCMechBay::LeaveForce(vehicle);
    Changed();
    return {};
}

// The remade 'MECH BAY's own

MCPlanningActions::MCActed<bool> MCPlanningActions::RepairEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs)
{
    if (Guest())
    {
        Send(MCCoopOrder{.Op = MCCoopOp::RepairForce}, "The force");
    }

    const bool shortOfPoints = MCMechBay::RepairEach(mechs);
    Changed();
    return shortOfPoints;
}

MCPlanningActions::MCActed<std::vector<std::vector<std::string>>> MCPlanningActions::RefitEach(
    const std::vector<std::shared_ptr<MCLogMech>>& mechs, bool strip)
{
    if (Guest())
    {
        return NotHeld("a refit's step", "the force");
    }

    std::vector<std::vector<std::string>> missing = MCMechBay::RefitEach(mechs, strip);
    Changed();
    return missing;
}

MCPlanningActions::MCActed<void> MCPlanningActions::BuyForRefit(const MCMechBay::MCRefitPlan& plan)
{
    if (Guest())
    {
        return NotHeld("a refit's buy", "the store's parts");
    }

    MCMechBay::BuyForRefit(plan);
    Changed();
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::BoardPilot(MCLogWarrior& warrior, MCLogMech& mech)
{
    if (Guest())
    {
        const MCLogistics& logistics = *GlobalLog();
        const std::optional<int16_t> spare = RowOf(logistics.WarriorList->Warriors, warrior);
        const std::optional<int16_t> force = RowOf(logistics.ForceMechList->Mechs, mech);
        TheLift.reset();
        TheHand = {};

        if (!spare.has_value() || !force.has_value())
        {
            return NotHeld("a boarding", warrior.Callsign);
        }

        Send(MCCoopOrder{.Op = MCCoopOp::BoardPilot,
                         .Index = *spare,
                         .Other = *force,
                         .Unit = warrior.SeatNumber,
                         .Name = warrior.Callsign,
                         .OtherName = mech.FileName},
             warrior.Callsign, mech.FileName);
    }

    BoardPilotHere(warrior, mech);
    Changed();
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::MovePilot(MCLogMech& from, MCLogMech& to)
{
    const MCLogistics& logistics = *GlobalLog();

    if (Guest())
    {
        const std::optional<int16_t> source = RowOf(logistics.ForceMechList->Mechs, from);
        const std::optional<int16_t> target = RowOf(logistics.ForceMechList->Mechs, to);

        if (!source.has_value() || !target.has_value())
        {
            return NotHeld("a MechWarrior's move", from.FileName);
        }

        Send(MCCoopOrder{.Op = MCCoopOp::MovePilot,
                         .Index = *source,
                         .Other = *target,
                         .Name = from.FileName,
                         .OtherName = to.FileName},
             CallsignAboard(logistics, from), to.FileName);
    }

    // One carrying none moves none (its PilotIndex, -1, reads as the first MechWarrior aboard: MCLogWarriorList's).
    const std::shared_ptr<MCLogWarrior> pilot = from.PilotIndex >= 0 ? MCMechBay::PilotOut(from) : nullptr;

    if (pilot == nullptr)
    {
        return {};
    }

    logistics.NumberPilots();
    BoardPilotHere(*pilot, to);
    Changed();
    return {};
}

MCPlanningActions::MCActed<void> MCPlanningActions::SendRefit(MCOptionalRef<MCLogMech> mech, bool ok)
{
    if (!Guest())
    {
        SDL_Log("Planning: a refit's order made outside a co-op guest's planning; nothing sent");
        return std::unexpected(MCAway::NotHeld);
    }

    std::optional<MCCoopOrder> order = mech.has_value() ? MechOrder(MCCoopOp::RefitMech, mech->get())
                                                        : std::optional(MCCoopOrder{.Op = MCCoopOp::RefitForce});

    if (!order.has_value())
    {
        return NotHeld("a refit", mech->get().FileName);
    }

    order->Value = static_cast<int16_t>(ok);

    if (ok)
    {
        order->OtherName = MCMechBay::RefitQuote(MCMechBay::PlanRefit(
            mech.has_value() ? std::vector{std::static_pointer_cast<MCLogMech>(mech->get().shared_from_this())}
                             : MCMechBay::ForceToRefit()));
    }

    Send(*order, mech.has_value() ? mech->get().FileName : std::string("The force"));
    // Shown at once: the host's own operation on this seat (MCCoopOrders::Apply), its answer to come.
    MCCoopOrders::Apply(*order);
    return {};
}

// A unit picked

std::optional<MCPlanningActions::MCUnitKey> MCPlanningActions::KeyOf(const MCLogPart& unit)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        return std::nullopt;
    }

    if (unit.PartType == 1)
    {
        const auto& mech = static_cast<const MCLogMech&>(unit);

        for (const auto& [list, force] :
             {std::pair{&logistics->ForceMechList->Mechs, true}, std::pair{&logistics->MechList->Mechs, false}})
        {
            if (const std::optional<int16_t> row = RowOf(*list, mech); row.has_value())
            {
                return MCUnitKey{.Mech = true,
                                 .Force = force,
                                 .Row = static_cast<size_t>(*row),
                                 .File = mech.FileName,
                                 .Callsign = CallsignAboard(*logistics, mech),
                                 .Number = mech.SeatNumber};
            }
        }

        return std::nullopt;
    }

    const auto& vehicle = static_cast<const MCLogVehicle&>(unit);

    for (const auto& [list, force] :
         {std::pair{&logistics->ForceVehicleList->Vehicles, true}, std::pair{&logistics->VehicleList->Vehicles, false}})
    {
        if (const std::optional<int16_t> row = RowOf(*list, vehicle); row.has_value())
        {
            return MCUnitKey{.Mech = false,
                             .Force = force,
                             .Row = static_cast<size_t>(*row),
                             .File = vehicle.FileName,
                             .Number = vehicle.SeatNumber};
        }
    }

    return std::nullopt;
}

std::shared_ptr<MCLogPart> MCPlanningActions::Find(const MCUnitKey& key, bool nearest)
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        return nullptr;
    }

    if (key.Mech)
    {
        const std::vector<std::shared_ptr<MCLogMech>>& force = logistics->ForceMechList->Mechs;
        const std::vector<std::shared_ptr<MCLogMech>>& spares = logistics->MechList->Mechs;
        return key.Force ? FindIn(*logistics, force, spares, key, nearest)
                         : FindIn(*logistics, spares, force, key, nearest);
    }

    const std::vector<std::shared_ptr<MCLogVehicle>>& force = logistics->ForceVehicleList->Vehicles;
    const std::vector<std::shared_ptr<MCLogVehicle>>& spares = logistics->VehicleList->Vehicles;
    return key.Force ? FindIn(*logistics, force, spares, key, nearest)
                     : FindIn(*logistics, spares, force, key, nearest);
}

void MCPlanningActions::MCOpenUnit::Follow()
{
    if (const uint64_t replaced = MCPlanningActions::Replaced(); std::exchange(_Replaced, replaced) != replaced)
    {
        if (const std::shared_ptr<MCLogPart> unit = _Key.has_value() ? Find(*_Key) : nullptr; unit != nullptr)
        {
            _Unit = unit;
        }
    }

    const std::shared_ptr<MCLogPart> unit = _Unit.lock();
    _Key = unit != nullptr ? KeyOf(*unit) : std::nullopt;
}
