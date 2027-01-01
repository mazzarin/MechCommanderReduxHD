#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): what co-op's TRADE screen has on its table, one
// for both menu styles (MCPlanningActions::MCOpen keeps it, so F7 hands nothing over): who this game's player trades with,
// what each side puts on the table, an offer out or made to them, and ComStar's counter. It asks nothing of a style: each
// draws it and calls it. The trades themselves are MCCoopSession's, the loans MCPlanningActions'.

#include "lib/MCOptionalRef.h"
#include "logistics/MCCoopTrade.h"
#include "network/MCCoopSeatMessages.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class MCCoopSession;
class MCLogMech;
class MCLogPart;
class MCLogWarrior;
struct MCLogInventoryItem;

class MCTradeTable
{
public:
    /// <summary>The table's two sides, as this game's player sees them.</summary>
    enum class MCSide : uint8_t
    {
        Give,
        Get,
    };

    /// <summary>What the table is doing with the partner chosen.</summary>
    enum class MCStage : uint8_t
    {
        /// <summary>This player puts a trade together: things and points go on and come off.</summary>
        Making,
        /// <summary>Theirs is out as an offer: it shows as it was made, till it's answered or cancelled.</summary>
        Waiting,
        /// <summary>The partner's offer to them: it shows as it was made, to accept or decline.</summary>
        Offered,
        /// <summary>ComStar's counter: its loans and its lease.</summary>
        ComStar,
    };

    /// <summary>One to trade with: another player's seat, or (last) ComStar.</summary>
    struct MCPartner
    {
        /// <summary>The seat; none for ComStar.</summary>
        std::optional<size_t> Seat;
        std::string Name;

        bool operator==(const MCPartner&) const = default;
    };

    /// <summary>How the leased 'Mech's button reads and acts.</summary>
    enum class MCLease : uint8_t
    {
        /// <summary>None leased: LEASE.</summary>
        Lease,
        /// <summary>One leased and in the seat: RETURN gives it back.</summary>
        Return,
        /// <summary>One leased that the seat has no longer: END LEASE stops its cost, for the 'Mech's price.</summary>
        End,
    };

    /// <summary>The screen's buttons (each style draws the ones its <see cref="Stage"/> has).</summary>
    enum class MCButton : uint8_t
    {
        Clear,
        Trade,
        Cancel,
        Decline,
        Accept,
        PayBack,
        Borrow,
        Lease,
    };

    /// <summary>What an amount's arrows step: a side's points, or what ComStar lends or is paid back.</summary>
    enum class MCAmount : uint8_t
    {
        Give,
        Get,
        ComStar,
    };

    /// <summary>What a thing on a list stands for, as its seat holds it now (one is set; none once it's gone).</summary>
    struct MCFound
    {
        std::shared_ptr<MCLogPart> Unit;
        std::shared_ptr<MCLogWarrior> Warrior;
        std::shared_ptr<MCLogInventoryItem> Part;
    };

    static constexpr std::string_view ComStarName = "ComStar";
    /// <summary>What an arrow moves an amount of resource points by.</summary>
    static constexpr int32_t PointsStep = 1'000;
    /// <summary>What ComStar's AMOUNT stands at to begin with.</summary>
    static constexpr int32_t FirstAmount = 10'000;

    /// <summary>Whether this planning has TRADE (MCCoopSession::TradesHere).</summary>
    static bool Here();
    /// <summary>
    /// Whether the planning's screen has TRADE, having had it until now or not (<paramref name="until"/>):
    /// <see cref="Here"/>, but once this machine has left the room its screen closes as it was.
    /// </summary>
    static bool OnScreen(bool until);

    /// <summary>Who has an offer out to this game's player (the first of them); none: no one has.</summary>
    static std::optional<std::string> OfferedBy();

    /// <summary>A thing as a trade names it: by its number in its seat, a part by its kind.</summary>
    static MCCoopTraded TradedOf(const MCLogPart& unit);
    static MCCoopTraded TradedOf(const MCLogWarrior& warrior);
    static MCCoopTraded TradedOf(const MCLogInventoryItem& part);

    /// <summary>TRADE shown: with whoever has an offer out to this player, else with who was last chosen.</summary>
    void Open();
    /// <summary>
    /// Each frame TRADE shows, before anything else is asked of the table: who is here, the offers, and what's on the table
    /// as the seats stand now (a thing gone from a seat gone from the table). Whether anything it shows may have changed.
    /// </summary>
    bool Follow();

    const std::vector<MCPartner>& Partners() const { return _Partners; }
    /// <summary>The chosen one's place among <see cref="Partners"/>.</summary>
    size_t Chosen() const { return _Chosen; }
    const std::string& PartnerName() const { return _Partners[_Chosen].Name; }
    void Choose(size_t partner);

    MCStage Stage() const;
    /// <summary>What <paramref name="side"/> has on the table: the trade put together, or the offer that shows.</summary>
    const MCCoopTradeSide& On(MCSide side) const;
    /// <summary>What <paramref name="side"/>'s player holds; none at ComStar's counter.</summary>
    std::optional<MCCoopHoldings> Holdings(MCSide side) const;

    /// <summary>How many of <paramref name="thing"/> <paramref name="side"/> has on the table.</summary>
    int32_t CountOn(MCSide side, const MCCoopTraded& thing) const;
    /// <summary>How many of <paramref name="thing"/> its side has left off the table, that it may hand over.</summary>
    int32_t Left(MCSide side, const MCCoopTraded& thing) const;
    /// <summary>
    /// What every player here holds, to read its pictures ahead: as it is now, for TRADE as it opens
    /// (<paramref name="opening"/>); else as last read, no company read again for it (what one has bought since came from
    /// the store, whose pictures are read too).
    /// </summary>
    static std::vector<MCCoopHoldings> Everyones(bool opening);
    /// <summary>
    /// What <paramref name="side"/> has left off the table of <paramref name="kind"/>, in the order its lists have it.
    /// </summary>
    std::vector<MCCoopTraded> LeftOf(MCSide side, MCCoopThing kind) const;
    /// <summary>
    /// <paramref name="thing"/> as <paramref name="side"/>'s seat holds it; at ComStar's counter the 'Mech it leases.
    /// </summary>
    MCFound Found(MCSide side, const MCCoopTraded& thing);
    /// <summary>Whether one more of <paramref name="thing"/> can go on the table from <paramref name="side"/>.</summary>
    bool CanPut(MCSide side, const MCCoopTraded& thing) const;
    /// <summary>One <paramref name="thing"/> onto the table; false, nothing done, unless <see cref="CanPut"/>.</summary>
    [[nodiscard]] bool Put(MCSide side, const MCCoopTraded& thing);
    /// <summary>One of <paramref name="side"/>'s thing in row <paramref name="row"/> off the table again; false when it can't.</summary>
    [[nodiscard]] bool TakeOff(MCSide side, size_t row);

    /// <summary><paramref name="side"/>'s points on the table moved by <paramref name="steps"/> arrows; whether they moved.</summary>
    [[nodiscard]] bool StepPoints(MCSide side, int32_t steps);
    /// <summary>What they'd be then.</summary>
    int32_t PointsAfter(MCSide side, int32_t steps) const;
    /// <summary>This player's points once the trade is done.</summary>
    int32_t PointsLeft() const;

    /// <summary>Whether the trade put together can be made now (<see cref="Trade"/>), and if not why.</summary>
    MCCoopTrades::MCWhyNot WhyNot() const;
    /// <summary>Whether what's on the table can be offered (or given), and whether the offer there can be accepted.</summary>
    bool CanTrade() const;
    bool CanAccept() const;
    /// <summary>The trade made: done at once by the host when nothing is asked for, else out as an offer.</summary>
    [[nodiscard]] bool Trade();
    /// <summary>The partner's offer accepted or declined; this player's own taken back (the table keeps it).</summary>
    [[nodiscard]] bool Accept();
    [[nodiscard]] bool Decline();
    [[nodiscard]] bool Cancel();
    /// <summary>Everything off the table; whether anything was on it.</summary>
    [[nodiscard]] bool Clear();
    /// <summary>Whether this player's last word waits for the host's: nothing more can be said till then.</summary>
    static bool Unanswered();

    // ---- The amounts and the buttons ----

    /// <summary><paramref name="amount"/> <paramref name="steps"/> arrows on (0: as it is).</summary>
    int32_t After(MCAmount amount, int32_t steps) const;
    /// <summary><paramref name="amount"/> moved by <paramref name="steps"/> arrows; whether it moved.</summary>
    [[nodiscard]] bool Step(MCAmount amount, int32_t steps);

    /// <summary>Whether <paramref name="button"/> would do anything now.</summary>
    bool CanPress(MCButton button) const;
    /// <summary>
    /// Whether <paramref name="button"/> is TRADE or ACCEPT and only the units a player may have keep it from acting: the
    /// style says so (<see cref="NoRoomText"/>) as it's pressed. (The host's own limit may let an offer stand that this
    /// game's doesn't.)
    /// </summary>
    bool NeedsRoom(MCButton button) const;
    /// <summary>Then: whose units are too many, this player's (<see cref="UnitLimitText"/>) or the partner's.</summary>
    std::string NoRoomText() const;
    /// <summary>What <paramref name="button"/> does; false, nothing done, when it can't or isn't <see cref="Settled"/>.</summary>
    [[nodiscard]] bool Press(MCButton button);
    /// <summary>
    /// Whether what shows has stood a moment: an offer that comes or goes changes the buttons under the mouse (TRADE's and
    /// ACCEPT's place is one), and a press meant for the one before isn't the next one's.
    /// </summary>
    bool Settled() const;
    /// <summary>
    /// Each frame a button is held down, where it acts as it's let go of: what it was pressed for may have changed since,
    /// so a table not <see cref="Settled"/> isn't until a moment after.
    /// </summary>
    void HoldButton();

    // ---- ComStar's counter ----

    int32_t Amount() const { return _Amount; }
    [[nodiscard]] bool StepAmount(int32_t steps);
    int32_t AmountAfter(int32_t steps) const;
    /// <summary>Whether BORROW lends <see cref="Amount"/> now, and what PAY BACK pays (as much of it as is owed and there).</summary>
    bool CanBorrow() const;
    int32_t PaysBack() const;
    [[nodiscard]] bool Borrow();
    [[nodiscard]] bool PayBack();
    /// <summary>The 'Mech ComStar leases, as new, for its card.</summary>
    std::shared_ptr<MCLogMech> LeaseUnit();
    static MCLease Lease();
    /// <summary>Whether the button acts: one can be leased, or a lease runs.</summary>
    static bool CanPressLease();
    [[nodiscard]] bool PressLease();

private:
    /// <summary>What this player puts together for one partner, and its number once made.</summary>
    struct MCDraft
    {
        MCCoopTradeSide Gives;
        MCCoopTradeSide Asks;
        uint32_t Made = 0;
    };

    /// <summary>What the table was last read from.</summary>
    struct MCSeen
    {
        uint64_t Trades = 0;
        uint64_t Deploy = 0;
        uint64_t Replaced = 0;
        int32_t Points = 0;
        bool Unanswered = false;

        bool operator==(const MCSeen&) const = default;
    };

    /// <summary>
    /// What the buttons are for: who with, the stage, the offer that shows (its number; 0 without one), what LEASE's does,
    /// and how often something put on the table has gone from it (<see cref="Tidy"/>).
    /// </summary>
    struct MCTurn
    {
        std::optional<size_t> Seat;
        MCStage Stage = MCStage::Making;
        uint32_t Offer = 0;
        MCLease Lease = MCLease::Lease;
        /// <summary>The number of the 'Mech RETURN gives back.</summary>
        uint32_t GivesBack = 0;
        uint32_t Cuts = 0;

        bool operator==(const MCTurn&) const = default;
    };

    std::optional<size_t> Seat() const { return _Partners[_Chosen].Seat; }
    /// <summary>The trades put together that are done by now, off the table.</summary>
    void DropDone(const MCCoopSession& trades);
    MCTurn Turn() const;
    /// <summary>The time noted when <see cref="MCTurn"/> changed by itself, not by TRADE's opening or a partner chosen.</summary>
    void FollowTurn();
    /// <summary>The offer that shows: the partner's to this player, else this player's to them; none with neither.</summary>
    MCOptionalRef<const MCCoopTrade> Offer() const;
    /// <summary>The trade put together, as <see cref="MCCoopSession"/> takes it.</summary>
    MCCoopTrade Made() const;
    MCCoopTradeSide& Drafted(MCSide side);
    /// <summary>The partners as the room is now, the chosen one kept.</summary>
    bool ReadPartners(const MCCoopSession& session);
    /// <summary>The trade put together cut to what its two seats still hold.</summary>
    void Tidy();
    /// <summary>What an amount at <paramref name="now"/> is <paramref name="steps"/> arrows on: round steps, and its ends.</summary>
    static int32_t Stepped(int32_t now, int32_t steps, int32_t least, int32_t most);
    /// <summary>A word on the offer that shows, while it's of <paramref name="stage"/>.</summary>
    static bool Say(MCCoopTradeAct act, const MCCoopTrade& trade);

    std::vector<MCPartner> _Partners{MCPartner{.Name = std::string(ComStarName)}};
    size_t _Chosen = 0;
    /// <summary>What's put together for each seat.</summary>
    std::map<size_t, MCDraft> _Drafts;
    std::optional<MCSeen> _Seen;
    /// <summary>What the buttons were for last frame (none: just opened or chosen), and when that changed (ms).</summary>
    std::optional<MCTurn> _Turn;
    std::optional<uint64_t> _TurnedAt;
    /// <summary><see cref="MCTurn::Cuts"/>.</summary>
    uint32_t _Cuts = 0;
    int32_t _Amount = FirstAmount;
    std::shared_ptr<MCLogMech> _LeaseUnit;
};

/// <summary>
/// Port-only (Redux HD): an amount's arrow held down, both menu styles': after a moment it goes on stepping, and faster the
/// longer it's held.
/// </summary>
class MCHeldArrow
{
public:
    /// <summary>
    /// A frame with <paramref name="arrow"/> held (-1 back, 1 on, 0 none) at <paramref name="now"/> (seconds): the steps it
    /// takes in it, back or on; 0 for none. <paramref name="pressed"/>: the mouse is still down from it, over it or not.
    /// </summary>
    int32_t Steps(int32_t arrow, double now, bool pressed = false);
    /// <summary>
    /// The arrow held does no more till the mouse is let go of, that release included: the amount it steps is another's by now.
    /// </summary>
    void LetGo() { _LetGo = _Arrow != 0; }
    /// <summary>
    /// Whether the arrow held (or just let go of) has stepped by being held, or does no more: its release is no click then.
    /// </summary>
    bool Stepped() const { return _Taken > 0 || _LetGo; }

private:
    int32_t _Arrow = 0;
    bool _LetGo = false;
    double _Since = 0;
    /// <summary>How many times it has stepped since it was pressed.</summary>
    int32_t _Taken = 0;
};
