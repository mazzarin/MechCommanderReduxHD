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
#include "network/MCCoopSeatMessages.h"

#include <expected>
#include <memory>
#include <optional>
#include <string>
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
        /// <summary>A co-op guest's: sent to the host as an order and not done here (none now: every order is shown at once).</summary>
        Sent,
        /// <summary>A co-op guest's: refused while an order was out (none now: orders go one after another).</summary>
        Waiting,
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

    /// <summary>Whether a co-op guest's order is out, its answer not come (its seat still takes more).</summary>
    bool Waiting();

    /// <summary>
    /// Port-only (Redux HD): whether a co-op guest's seat holds what the host hasn't answered: an order out, a knob's
    /// place not yet sent, or a thing in hand (<see cref="Holding"/>). Its copy of the campaign is kept only when not.
    /// </summary>
    bool AheadOfHost();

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
    /// Port-only (Redux HD): whether the store still sells <paramref name="quantity"/> of what the co-op host agreed to buy
    /// (another player's order may have taken them while its window was open, or its row carried: the host's screens
    /// aren't held back as a guest's are); when not, a refusal naming it is answered (<see cref="TakeAnswer"/>), as a
    /// guest's is. Always outside a co-op host's planning.
    /// </summary>
    bool StillSold(const MCPurMech& purMech, int32_t quantity);
    bool StillSold(const MCPurPilotData& pilot);
    bool StillSold(const MCLogInventoryItem& part, int32_t quantity);
    bool StillSold(const MCPurVehicle& purVehicle, int32_t quantity);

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
    /// actions and no pick-up held, saved and sent to the guests (MCCoopSession::OwnSeatChanged), its own lists as they
    /// are. While it keeps changing (a slider dragged changes it each frame) it is sent at most every <c>OwnSeatGap</c>:
    /// each send saves the campaign whole and keeps it on disk.
    /// </summary>
    void Tend();

    /// <summary>
    /// The co-op host's own seat sent now if a change waits (<see cref="Tend"/>), as its drop readies (MCDeploy::Begin):
    /// every game holds the seat as the host leaves the planning with it.
    /// </summary>
    void SendOwnSeat();

    /// <summary>A co-op guest's order answered: what it was, the answer, and the sentence a refusal says.</summary>
    struct MCAnswered
    {
        MCCoopOrder Order;
        MCCoopAnswer Answer = MCCoopAnswer::None;
        /// <summary>
        /// A refused order's (or one whose thing wasn't there) one sentence naming the thing ("Atlas AS7-D wasn't bought:
        /// not enough RP."); empty when done.
        /// </summary>
        std::string Sentence;
    };

    /// <summary>This game's next refused order, once, as its answer comes, oldest first; none with none refused.</summary>
    std::optional<MCAnswered> TakeAnswer();

    /// <summary>
    /// A co-op guest's own seat just replaced by the host's state answering its order <paramref name="order"/> (0: none,
    /// the host's own change), <paramref name="answer"/>: that order no longer out (a refusal kept for
    /// <see cref="TakeAnswer"/>), and the orders still out done again on the seat (MCCoopOrders::Apply), as shown.
    /// </summary>
    /// <param name="replaced">Whether the seat was replaced (else the orders still out stand as shown, not done again).</param>
    void Reconcile(uint16_t order, MCCoopAnswer answer, bool replaced = true);

    /// <summary>The thing the oldest order out is on, as a screen names it (a unit's file, a MechWarrior's callsign, a part's name); empty with none out.</summary>
    std::string WaitingOn();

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
    /// The remade REFIT ALL's and REFIT FORCE's steps (MCMechBay::RefitEach, BuyForRefit), single player's and the host's:
    /// a guest's refit is one order (<see cref="SendRefit"/>), so these send nothing there (NotHeld, logged).
    /// </summary>
    MCActed<std::vector<std::vector<std::string>>> RefitEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs,
                                                             bool strip);
    MCActed<void> BuyForRefit(const MCMechBay::MCRefitPlan& plan);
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
    /// A guest's remade REFIT ALL on <paramref name="mech"/>, or REFIT FORCE (MCMechBay::ForceToRefit()) with none,
    /// <paramref name="ok"/> the player's answer to its question: its order (RefitMech, RefitForce), which the host does as
    /// the screen does (MCCoopOrders' DoRefit). Single player's and the host's the screen does itself, asking between its
    /// steps; there this does nothing (NotHeld, logged).
    /// </summary>
    MCActed<void> SendRefit(MCOptionalRef<MCLogMech> mech, bool ok);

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
    /// A unit a planning page has open (BRIEFING's box or foot row), the same one once a co-op seat's lists are replaced
    /// under it (<see cref="Replaced"/>).
    /// </summary>
    class MCOpenUnit
    {
    public:
        MCOpenUnit() = default;
        MCOpenUnit(const std::shared_ptr<MCLogPart>& unit) : _Unit(unit) {}

        std::shared_ptr<MCLogPart> Get() const { return _Unit.lock(); }
        /// <summary>Each frame, before it's shown: found again by what it was if the lists were replaced.</summary>
        void Follow();

    private:
        std::weak_ptr<MCLogPart> _Unit;
        std::optional<MCUnitKey> _Key;
        uint64_t _Replaced = 0;
    };
}
