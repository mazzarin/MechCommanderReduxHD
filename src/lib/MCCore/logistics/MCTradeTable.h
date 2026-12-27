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
        /// <summary>One leased that the seat has no longer: END LEASE stops its cost.</summary>
        End,
    };

    static constexpr std::string_view ComStarName = "ComStar";
    /// <summary>What an arrow moves an amount of resource points by.</summary>
    static constexpr int32_t PointsStep = 1'000;
    /// <summary>What ComStar's AMOUNT stands at to begin with.</summary>
    static constexpr int32_t FirstAmount = 10'000;

    /// <summary>Whether this planning has TRADE (MCCoopSession::TradesHere).</summary>
    static bool Here();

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

    std::optional<size_t> Seat() const { return _Partners[_Chosen].Seat; }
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
    /// takes in it, back or on; 0 for none.
    /// </summary>
    int32_t Steps(int32_t arrow, double now);
    /// <summary>Whether the arrow held (or just let go of) has stepped by being held: its release is no click then.</summary>
    bool Stepped() const { return _Taken > 0; }

private:
    int32_t _Arrow = 0;
    double _Since = 0;
    /// <summary>How many times it has stepped since it was pressed.</summary>
    int32_t _Taken = 0;
};
