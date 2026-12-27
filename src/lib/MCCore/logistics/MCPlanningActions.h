#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): the planning screens' actions, one layer the
// remade PURCHASING and 'MECH BAY (logistics/MCLogisticsTabs) and the CLASSIC ones call, by MCStore's and MCMechBay's own
// names and arguments. Outside a co-op campaign's planning, and on its host, each is theirs, straight through: single
// player and matches unchanged, and the host's own actions done at once, its seat's state sent to the guests once the
// frame's actions are done, at most every quarter second while it keeps changing (Tend). On a co-op guest the seat is the
// host's to change: an action goes to it as an order (logistics/MCCoopOrders) and is shown here at once (the user's, 9
// Dec: "show it now"), as single player's; its answer comes with the seat's state, which replaces the seat's lists (and
// the shop's) under the screen, the orders still out done again on it (Reconcile), a refusal undone so and said
// (TakeAnswer). Orders go one after another, none waiting on the last's answer. A pick-up (Assign,
// TakeOut) is the screen's own, done here and never sent: its put-down (Board, FirePilot, ToSpares) sends the one order
// the two make, its putting back (Unassign, PutBack) none. The drop (MCDeploy) is each game's own, told to the others by
// its deploy messages: it has no orders, and OutOfDrop is done here everywhere. Read-only queries (SalePrice, KnobsOf,
// WhyNotFit...) are MCStore's and MCMechBay's own.

#include "lib/MCOptionalRef.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCStore.h"
#include "logistics/MCTradeTable.h"
#include "network/MCCoopSeatMessages.h"

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class MCLogMech;
class MCLogPart;
class MCLogVehicle;
class MCLogWarrior;
class MCPurMech;
class MCPurPilotData;
class MCPurVehicle;
struct MCLogInventoryItem;

namespace MCPlanningActions
{
    /// <summary>Why an action wasn't done here.</summary>
    enum class MCAway : uint8_t
    {
        /// <summary>A co-op guest's: the thing isn't in its seat's lists (nothing to name in an order); nothing done or sent.</summary>
        NotHeld,
        /// <summary>The store doesn't take it now (MCStore::Offer says why): nothing done or sent.</summary>
        Refused,
    };

    /// <summary>What an action did: done here, with MCStore's or MCMechBay's own result; or why not (<see cref="MCAway"/>).</summary>
    template <class T> using MCActed = std::expected<T, MCAway>;

    /// <summary>Whether this game plans a co-op campaign's mission as a guest: its actions go to the host.</summary>
    bool Guest();

    /// <summary>
    /// Whether the 'MECH BAY mends 'Mechs here (its sliders, REPAIR ALL, REFIT ALL, the force's): single player's, and a
    /// co-op campaign's ("used as in single player"); a match's force is outfitted as it was bought.
    /// </summary>
    bool Repairs();

    /// <summary>
    /// Port-only (the user's, 9 Dec): the screen this frame holds something a seat state mustn't be swapped under (a
    /// deal's window, a carried thing, a knob held): a co-op guest's own seat state waits for the first frame with none
    /// (MCCoopSession's held states, taken by <see cref="Tend"/>).
    /// </summary>
    void Busy();
    /// <summary>Whether the screen held something this frame or the last (<see cref="Busy"/>).</summary>
    bool Holding();
    /// <summary>Port-only (Redux HD): whether the player's hand is on anything: that, or a thing picked up.</summary>
    bool HandBusy();

    /// <summary>Whether a co-op guest's order is out, its answer not come (its seat still takes more).</summary>
    bool Waiting();

    /// <summary>
    /// Port-only (Redux HD): whether a co-op guest's seat holds what the host hasn't answered: an order out, a knob's
    /// place not yet sent, or a thing in hand (<see cref="Holding"/>).
    /// </summary>
    bool AheadOfHost();
    /// <summary>
    /// Port-only (Redux HD): whether the host's answer to order <paramref name="number"/> (0 for none of this seat's)
    /// leaves nothing more of this game's on its way: no later order, no knob's place unsent, nothing in hand.
    /// </summary>
    bool AnswersAll(uint16_t number);
    /// <summary>
    /// Port-only (Redux HD): whether order <paramref name="number"/> of this game's is out with a later one, or a knob's
    /// place, still to be answered after it.
    /// </summary>
    bool MoreAfter(uint16_t number);

    /// <summary>
    /// Port-only (Redux HD): while it lives, what a screen holds in hand out of its place (<see cref="PickUpSpare"/>,
    /// <see cref="Assign"/>, <see cref="TakeOut"/>) is back in it, for the co-op host's save of the campaign
    /// (MCCoopSession::Commit), which another player's order makes while it's held; then it's in hand again, as it was.
    /// </summary>
    class MCHandEmptied
    {
    public:
        MCHandEmptied();
        ~MCHandEmptied();
        MCHandEmptied(const MCHandEmptied&) = delete;
        MCHandEmptied& operator=(const MCHandEmptied&) = delete;

    private:
        bool _Emptied = false;
    };

    /// <summary>
    /// How many times what the planning's screens show has changed but by them: a co-op seat's state (or a save) read into
    /// the logistics, its lists and the shop's new ones, or a guest's order done on the host's shop (<see
    /// cref="ChangedElsewhere"/>). A screen holding a pick finds it again by what it was once this changes.
    /// </summary>
    uint64_t Replaced();
    /// <summary>The co-op host: a guest's order done, on the shop its own screens show (<see cref="Replaced"/>).</summary>
    void ChangedElsewhere();

    /// <summary>
    /// The frame's end of the planning's actions (MCGuiSystem's frame): the co-op host's own seat, changed by the frame's
    /// actions and no pick-up held, sent to the guests (MCCoopSession::OwnSeatChanged), its own lists as they are. While
    /// it keeps changing (a slider dragged changes it each frame) it is sent at most every <c>OwnSeatGap</c>: each send
    /// packs the campaign. And each game's copy of the campaign written when it's due (MCCoopSession::SaveIfDue).
    /// </summary>
    void Tend();

    /// <summary>
    /// The co-op host's own seat sent now if a change waits (<see cref="Tend"/>), as its drop readies (MCDeploy::Begin):
    /// every game holds the seat as the host leaves the planning with it. Not under the host's hand (a deal's window, a
    /// carry, a knob), unless <paramref name="underHand"/> (the planning over, or another player's order about to be saved with it):
    /// what's in hand is saved in its place.
    /// </summary>
    void SendOwnSeat(bool underHand = false);
    /// <summary>
    /// What waits to go to the other games sent now, before this player says it's ready (MCDeploy::Begin): the co-op
    /// host's own seat (<see cref="SendOwnSeat"/>), a guest's repair slider's last place.
    /// </summary>
    void SendWaiting();

    /// <summary>A co-op guest's order refused (or whose thing wasn't there): what it was, and the sentence it says.</summary>
    struct MCAnswered
    {
        MCCoopOrder Order;
        /// <summary>
        /// One sentence naming the thing ("Atlas AS7-D wasn't bought: not enough RP."); of a deal in several orders the
        /// host did part of, how many it didn't ("Medium Laser: 199 of the 200 weren't bought, not that many left.").
        /// </summary>
        std::string Sentence;
    };

    /// <summary>This game's next refused order, once, as its answer comes, oldest first; none with none refused.</summary>
    std::optional<MCAnswered> TakeAnswer();

    /// <summary>
    /// A co-op guest's own seat just replaced by a state of the host's, which answers <paramref name="answers"/>, its
    /// orders by number, oldest first (none: the host's own change): those orders no longer out (a refusal kept for
    /// <see cref="TakeAnswer"/>), and the orders still out done again on the seat (MCCoopOrders::Apply), as shown.
    /// </summary>
    /// <param name="replaced">Whether the seat was replaced (else the orders still out stand as shown, not done again).</param>
    void Reconcile(const std::vector<std::pair<uint16_t, MCCoopAnswer>>& answers, bool replaced);

    /// <summary>
    /// This game's orders out (a co-op guest's), oldest first: what the host has been asked and hasn't answered (the
    /// tests, which answer them themselves).
    /// </summary>
    std::vector<MCCoopOrder> OrdersOut();

    // ---- MCStore's (logistics/MCStore.h): a guest's, an order each ----

    MCActed<void> BuyMechs(MCPurMech& purMech, int32_t quantity, int32_t each);
    MCActed<void> HirePilot(MCPurPilotData& pilot, int32_t cost);
    MCActed<MCStore::MCPartRow> BuyParts(MCLogInventoryItem& part, int32_t quantity, int32_t each,
                                         std::shared_ptr<MCLogInventoryItem>& spare);
    MCActed<void> BuyVehicles(MCPurVehicle& purVehicle, int32_t quantity, int32_t each);
    /// <summary>A spare 'Mech's or vehicle's sale, at MCStore's offer as it is now (every sale's below too).</summary>
    MCActed<void> SellUnit(MCLogPart& sold);
    MCActed<void> FirePilot(MCLogWarrior& warrior);
    MCActed<void> SellParts(MCLogInventoryItem& sold, int32_t quantity);

    // ---- MCComStar's (logistics/MCComStar.h): the seat's account, a guest's an order each ----

    MCActed<void> Borrow(int32_t points);
    MCActed<void> PayBack(int32_t points);
    MCActed<void> Lease();
    MCActed<void> ReturnLease();

    // ---- MCMechBay's (logistics/MCMechBay.h) ----

    /// <summary>
    /// A pick-up: done here everywhere, a guest's remembered for its put-down's order (Board); in hand
    /// (<see cref="MCHandEmptied"/>) until put down.
    /// </summary>
    MCActed<void> Assign(MCLogWarrior& warrior);
    /// <summary>The pick-up put back: done here everywhere, no order.</summary>
    MCActed<void> Unassign(MCLogWarrior& warrior);
    /// <summary>A guest's: the MechWarrior picked up (<see cref="Assign"/>) aboard the 'Mech, one order (BoardPilot).</summary>
    MCActed<void> Board(MCLogWarrior& warrior, MCLogMech& mech, int32_t row);
    MCActed<std::shared_ptr<MCLogWarrior>> PilotOut(MCLogMech& mech);
    /// <summary>
    /// A pick-up off the 'Mech's payload: done here everywhere, a guest's remembered for <see cref="ToSpares"/>; in hand
    /// (<see cref="MCHandEmptied"/>) until put down.
    /// </summary>
    MCActed<std::optional<MCMechBay::MCTaken>> TakeOut(MCLogMech& mech, const MCLogInventoryItem& item,
                                                       uint8_t itemNum);
    /// <summary>A guest's: the part picked up (<see cref="TakeOut"/>) to the spares, one order (TakeOutPart).</summary>
    MCActed<MCMechBay::MCSpareRow> ToSpares(const MCMechBay::MCTaken& taken,
                                            std::shared_ptr<MCLogInventoryItem>& spare);
    /// <summary>The pick-up put back into the 'Mech: done here everywhere, no order.</summary>
    MCActed<void> PutBack(MCLogMech& mech, const MCMechBay::MCTaken& taken);
    /// <summary>Out of the drop: the drop's, done here everywhere (its deploy messages tell the others), no order.</summary>
    MCActed<void> OutOfDrop(MCLogMech& mech);
    /// <summary>
    /// Port-only (Redux HD): CLASSIC's pick-up of one copy of spare <paramref name="part"/>, which its row counts no more,
    /// in hand (<see cref="MCHandEmptied"/>) until put down (<see cref="PutDownSpare"/>). How many the row has left.
    /// </summary>
    int32_t PickUpSpare(const std::shared_ptr<MCLogInventoryItem>& part);
    /// <summary>
    /// The spare in hand (<see cref="PickUpSpare"/>) put down: back on its row with <paramref name="back"/>, else fitted
    /// (<see cref="Fit"/>). How many the row has now.
    /// </summary>
    int32_t PutDownSpare(MCLogInventoryItem& part, bool back);
    /// <summary>A part fitted (its spare's count the caller's, as MCMechBay's): a guest's order FitPart.</summary>
    MCActed<bool> Fit(MCLogMech& mech, uint8_t masterID);
    /// <summary>A copy of a spare fitted whole, off its row or left on it (MCMechBay::FitSpare): a guest's order FitPart.</summary>
    MCActed<bool> FitSpare(MCLogMech& mech, MCLogInventoryItem& part);
    /// <summary>1998's REFIT ALL (the spares alone): a guest's order RefitSpares; the parts with no spare are those left damaged.</summary>
    MCActed<std::string> Refit(MCLogMech& mech, std::vector<std::shared_ptr<MCLogInventoryItem>>& used);
    MCActed<void> StripUnrepaired(MCLogMech& mech);
    MCActed<bool> RepairAll(MCLogMech& mech);
    MCActed<std::optional<int32_t>> MoveKnob(MCLogMech& mech, const MCMechBay::MCKnobs& knobs, MCMechBay::MCKnob knob,
                                             int32_t position);
    MCActed<bool> JoinForce(MCLogMech& mech);
    MCActed<bool> JoinForce(MCLogVehicle& vehicle);
    MCActed<bool> LeaveForce(MCLogMech& mech);
    MCActed<void> LeaveForce(MCLogVehicle& vehicle);

    // ---- The remade 'MECH BAY's own, each one step (and one order) ----

    /// <summary>REPAIR FORCE (MCMechBay::RepairEach of MCMechBay::ForceToRepair()): a guest's order RepairForce.</summary>
    MCActed<bool> RepairEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs);
    /// <summary>
    /// The spare <paramref name="warrior"/> aboard <paramref name="mech"/>, one aboard to the spares first (MCMechBay's
    /// PilotOut, Assign and Board, the lists numbered): a guest's order BoardPilot.
    /// </summary>
    MCActed<void> BoardPilot(MCLogWarrior& warrior, MCLogMech& mech);
    /// <summary>
    /// <paramref name="from"/>'s MechWarrior aboard <paramref name="to"/>, as out to the spares then <see
    /// cref="BoardPilot"/>: a guest's order MovePilot, in one step.
    /// </summary>
    MCActed<void> MovePilot(MCLogMech& from, MCLogMech& to);
    /// <summary>
    /// The remade REFIT ALL (<paramref name="mechs"/> its one 'Mech) or REFIT FORCE (<paramref name="force"/>: MCMechBay's
    /// ForceToRefit) done as the player answered its question, <paramref name="ok"/> (MCMechBay::RefitAnswered): a guest's
    /// one order (RefitMech, RefitForce), which its host does the same way.
    /// </summary>
    MCActed<void> RefitAnswered(const std::vector<std::shared_ptr<MCLogMech>>& mechs, bool force, bool ok);

    using MCRefitMechs = std::vector<std::shared_ptr<MCLogMech>>;

    /// <summary>
    /// What answers the question a refit of <paramref name="mechs"/> asks (MCMechBay::RefitAsks), both looks': done as
    /// answered (<see cref="RefitAnswered"/>), <paramref name="answered"/> told. An OK whose <paramref name="plan"/> no
    /// longer stands (a co-op player bought the store's part or spent the points meanwhile) asks again instead, by
    /// <paramref name="ask"/>. The 'Mechs are held by what they are: a co-op host's lists are read again from its seat's
    /// image while the question stands (the workspace's SPEC-coop.md, "Between missions").
    /// </summary>
    std::function<void(bool ok)> RefitAnswer(const MCRefitMechs& mechs, const MCMechBay::MCRefitPlan& plan, bool force,
                                             std::function<void(const MCRefitMechs& again)> ask,
                                             std::function<void(const MCActed<void>& refitted)> answered);

    // ---- A unit picked, found again once the lists are replaced (Replaced) ----

    /// <summary>
    /// What a unit is, to find it again: its list (the force's or the spares', a 'Mech's or a vehicle's), its row there, its
    /// file and MechWarrior, and its number in a co-op seat (MCLogPart::SeatNumber; 0: none).
    /// </summary>
    struct MCUnitKey
    {
        bool Mech = true;
        bool Force = true;
        size_t Row = 0;
        std::string File;
        std::string Callsign;
        uint32_t Number = 0;

        bool operator==(const MCUnitKey&) const = default;
    };

    /// <summary><paramref name="unit"/>'s key; none when it is in none of the logistics' lists.</summary>
    std::optional<MCUnitKey> KeyOf(const MCLogPart& unit);

    /// <summary>
    /// The unit <paramref name="key"/> was, in the logistics as they are now: in a co-op seat the one of its number,
    /// wherever it is now; else the one of its file and MechWarrior nearest its row in its list, else in the other (it
    /// joined or left the force). With <paramref name="nearest"/>, else of its file alone, and one gone the nearest row of
    /// its list (none when the list is empty).
    /// </summary>
    std::shared_ptr<MCLogPart> Find(const MCUnitKey& key, bool nearest = true);

    /// <summary>
    /// A unit a planning page has open, the same one once a co-op seat's lists are replaced under it (<see
    /// cref="Replaced"/>).
    /// </summary>
    class MCOpenUnit
    {
    public:
        MCOpenUnit() = default;
        /// <summary>
        /// Its key taken as it's opened, not only as it's next shown: a seat read back before a page's first frame found
        /// none, and lost it.
        /// </summary>
        MCOpenUnit(const std::shared_ptr<MCLogPart>& unit);

        std::shared_ptr<MCLogPart> Get() const { return _Unit.lock(); }
        /// <summary>
        /// Each frame, before it's shown: found again by what it was if the lists were replaced (<see cref="Find"/>;
        /// without <paramref name="nearest"/> itself or none).
        /// </summary>
        void Follow(bool nearest = true);

    private:
        std::weak_ptr<MCLogPart> _Unit;
        std::optional<MCUnitKey> _Key;
        uint64_t _Replaced = 0;
    };

    /// <summary>
    /// What the planning pages have open, one for both menu styles (MCCampaignScreen holds it; each reads it and writes
    /// it), so F7 hands nothing over.
    /// </summary>
    struct MCOpen
    {
        /// <summary>The goods INVENTORY and PURCHASING's store list: 'Mechs, MechWarriors, components, vehicles (0 to 3).</summary>
        int Kind = 0;
        /// <summary>The unit BRIEFING's box (CLASSIC's) or foot row (MODERN's) shows.</summary>
        MCOpenUnit Unit;
        /// <summary>The unit the 'MECH BAY works on: a force's row picked, in MODERN one just out of the force too.</summary>
        MCOpenUnit Worked;
        /// <summary>Port-only (Redux HD): what co-op's TRADE has on its table.</summary>
        MCTradeTable Trade;
    };
}
