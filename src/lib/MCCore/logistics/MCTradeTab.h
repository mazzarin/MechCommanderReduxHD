#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): TRADE in MODERN, the campaign screen's fourth
// tab, in a co-op campaign's planning alone. Beside the INVENTORY (logistics/MCLogisticsTabs, which makes this tab with the
// others and hands it its cards): the table, with who to trade with over it, and the list of what they have, or ComStar's
// counter. Both lists show the kind the INVENTORY's switch chooses. What's on the table and what may be done with it is
// logistics/MCTradeTable's, which CLASSIC's TRADE (logistics/MCTradeClassic) works on too.

#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCTradeTable.h"

#include <array>

class MCTradeTab
{
public:
    using MCPlace = MCLogisticsTabs::MCPlace;
    using MCSide = MCTradeTable::MCSide;

    /// <summary>The tab's buttons (their elements' ids: <see cref="Buttons"/>).</summary>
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

    static constexpr std::array<std::pair<const char*, MCButton>, 8> Buttons = {{{"tr-clear", MCButton::Clear},
                                                                                 {"tr-trade", MCButton::Trade},
                                                                                 {"tr-cancel", MCButton::Cancel},
                                                                                 {"tr-decline", MCButton::Decline},
                                                                                 {"tr-accept", MCButton::Accept},
                                                                                 {"tr-payback", MCButton::PayBack},
                                                                                 {"tr-borrow", MCButton::Borrow},
                                                                                 {"tr-lease", MCButton::Lease}}};
    /// <summary>The table's column and the other's, and the switch of who to trade with (their elements' ids).</summary>
    static constexpr const char* TableId = "lg-trade";
    static constexpr const char* TheirsId = "lg-theirs";
    static constexpr const char* PartnersId = "trade-with";

    /// <summary>A name to trade with, in the switch.</summary>
    struct MCName
    {
        std::string Name;

        bool operator==(const MCName&) const = default;
    };

    /// <summary>A thing on the table or in the other's list: a unit's card, else a MechWarrior's or a part's.</summary>
    struct MCRow
    {
        bool Unit = false;
        MCCampaignScreen::MCCard Card;
        MCLogisticsTabs::MCGood Good;

        bool operator==(const MCRow&) const = default;
    };

    /// <summary>One side of the table: YOU GIVE or YOU GET.</summary>
    struct MCSideShown
    {
        /// <summary>What its rows' and its points' stepper's ids start with (give0, givepoints).</summary>
        std::string Id;
        std::string Title;
        std::vector<MCRow> Things;
        /// <summary>Its points, where they're only shown (an offer's).</summary>
        std::string Points;

        bool operator==(const MCSideShown&) const = default;
    };

    /// <summary>What a row stands for, as its seat holds it now (one is set; none once it's gone).</summary>
    struct MCFound
    {
        std::shared_ptr<MCLogPart> Unit;
        std::shared_ptr<MCLogWarrior> Warrior;
        std::shared_ptr<MCLogInventoryItem> Part;
    };

    explicit MCTradeTab(MCCampaignScreen& screen);

    /// <summary>The values bound into the campaign's model (a card's and a good's types declared there before it).</summary>
    void Bind(MCRmlModel& model);

    /// <summary>
    /// The pictures the other players' lists can draw (their MechWarriors' portraits, their parts' icons), read ahead as
    /// TRADE is chosen (MCLogisticsTabs::PicturesAhead has the player's own).
    /// </summary>
    static std::vector<std::string> PicturesAhead();

    /// <summary>TRADE shown: its table opened.</summary>
    void Show();
    /// <summary>A frame TRADE shows: the table followed, a held arrow's steps; whether the lists are due again.</summary>
    bool OnFrame();
    /// <summary>
    /// Everything read again, the other's list at <paramref name="kind"/>; <paramref name="picked"/> the thing INVENTORY
    /// INFORMATION shows and whose it is.
    /// </summary>
    void Fill(MCLogisticsTabs::MCStock kind, const std::optional<std::pair<MCSide, MCCoopTraded>>& picked);
    /// <summary>Whether another has been chosen, or come first, since the lists were last filled: nothing of the last one's stays picked.</summary>
    bool Turned() const;

    /// <summary>A thing as a trade names it: by its number in its seat, a part by its kind.</summary>
    static MCCoopTraded TradedOf(const MCLogPart& unit);
    static MCCoopTraded TradedOf(const MCLogWarrior& warrior);
    static MCCoopTraded TradedOf(const MCLogInventoryItem& part);

    /// <summary>The thing in row <paramref name="index"/> of <paramref name="place"/> (Give, Get or Theirs), and as it shows.</summary>
    std::optional<MCCoopTraded> ThingAt(MCPlace place, size_t index) const;
    MCOptionalRef<const MCRow> RowAt(MCPlace place, size_t index) const;
    /// <summary>
    /// <paramref name="thing"/> as <paramref name="side"/>'s seat holds it; at ComStar's counter the 'Mech it leases.
    /// </summary>
    MCFound Found(MCSide side, const MCCoopTraded& thing) const;

    /// <summary>
    /// The one move of a thing at <paramref name="place"/>, row <paramref name="index"/> of it: onto the table (the
    /// player's own, from the INVENTORY; the other's), off it, or ComStar's 'Mech leased. False when it can't.
    /// </summary>
    [[nodiscard]] bool Send(MCPlace place, size_t index, const MCCoopTraded& thing);
    /// <summary>Whether a thing dragged from <paramref name="from"/> and let go over <paramref name="onto"/> makes that move.</summary>
    bool Takes(MCPlace from, MCPlace onto) const;

    /// <summary>The switch's name <paramref name="partner"/> chosen.</summary>
    void Choose(int partner);
    /// <summary>A stepper of the tab's at choice <paramref name="choice"/>: its points or amount a step back or on.</summary>
    void Step(const Rml::Element& control, int choice);
    void Press(MCButton button);

    /// <summary>What shows (the tests read it).</summary>
    const std::vector<MCRow>& Theirs() const { return _Theirs; }
    const MCSideShown& Side(MCSide side) const { return _Sides[static_cast<size_t>(side)]; }
    const std::vector<MCName>& Names() const { return _Names; }

private:
    /// <summary>What an amount's arrows step: a side's points, or what ComStar lends or is paid back.</summary>
    enum class MCAmount : uint8_t
    {
        Give,
        Get,
        ComStar,
    };

    /// <summary>
    /// An amount's stepper: its choices are the amount a step back, as it is, and a step on (at an end, without the one
    /// past it: its arrow is dim).
    /// </summary>
    struct MCStepper
    {
        std::string Choices;
        int At = 0;
    };

    static constexpr size_t Amounts = 3;

    MCTradeTable& Table() const { return _Screen.Open().Trade; }
    std::optional<size_t> PartnerSeat() const { return Table().Partners()[Table().Chosen()].Seat; }
    /// <summary>Which of the tab's steppers <paramref name="control"/> is, if one.</summary>
    static std::optional<MCAmount> AmountOf(const Rml::Element& control);
    int32_t After(MCAmount amount, int32_t steps) const;
    void Move(MCAmount amount, int32_t steps);
    /// <summary>The arrow the mouse holds pressed, and its amount.</summary>
    std::pair<int32_t, MCAmount> HeldArrow() const;
    /// <summary>The steppers and the switch in the document as the table stands.</summary>
    void Mark() const;
    /// <summary>A row for <paramref name="found"/>, <paramref name="count"/> of it; an empty one for a thing gone.</summary>
    static MCRow RowOf(const MCFound& found, int32_t count);
    /// <summary>Whether <paramref name="side"/>'s <paramref name="thing"/> is the one INVENTORY INFORMATION shows.</summary>
    bool IsPicked(MCSide side, const MCCoopTraded& thing) const;
    void FillSide(MCSide side);
    void FillTheirs(MCLogisticsTabs::MCStock kind);
    void FillComStar();

    MCCampaignScreen& _Screen;
    std::array<MCStepper, Amounts> _Steppers;
    MCHeldArrow _Held;
    MCAmount _HeldAmount = MCAmount::Give;
    /// <summary>Whose list was filled last (a seat; none: ComStar's), and whether the tab's own move is to be shown.</summary>
    std::optional<size_t> _ListedSeat;
    bool _Due = false;
    std::vector<MCCoopTraded> _TheirThings;
    std::optional<std::pair<MCSide, MCCoopTraded>> _Picked;

    // The model's values.
    std::vector<MCName> _Names;
    int _Chosen = 0;
    /// <summary>What the table is doing (an MCTradeTable::MCStage).</summary>
    int _Stage = 0;
    std::vector<MCSideShown> _Sides;
    std::vector<MCRow> _Theirs;
    std::string _Name;
    std::string _Count;
    std::string _TheirPoints;
    std::string _PointsLeft;
    std::string _Waiting;
    bool _CanTrade = false;
    bool _CanClear = false;
    /// <summary>The player's last word isn't answered yet: no more can be said.</summary>
    bool _Unanswered = false;
    std::string _Owed;
    std::string _Interest;
    bool _CanBorrow = false;
    bool _CanPayBack = false;
    std::string _LeaseCost;
    std::string _LeaseWord;
    /// <summary>The lease's button is the counter's main one (LEASE), and whether it acts.</summary>
    bool _Leases = false;
    bool _CanLease = false;
};
