#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): co-op's TRADE in CLASSIC, a page of its own
// beside PURCHASING and the 'MECH BAY, made of 1998's parts: the inventory along the left (logistics/MCClassicInventory),
// one table on PURCHASING's black at the right (who to trade with, YOU GIVE and YOU GET with a slot a thing and their
// RP) and under it the other player's list, or ComStar's counter and its lease. What's on the table and what may be done
// with it is logistics/MCTradeTable's, which MODERN's TRADE (logistics/MCTradeTab) works on too. The bar and the message
// box are the campaign page's (logistics/MCCampaignClassic), which routes the mouse here.

#include "logistics/MCClassicInventory.h"
#include "logistics/MCClassicLetters.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCTradeTable.h"
#include "ui/MCRmlScreen.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCTradeClassic
{
public:
    using MCTab = MCClassicInventory::MCTab;
    using MCSide = MCTradeTable::MCSide;
    using MCButton = MCTradeTable::MCButton;

    /// <summary>The page's lists: what the mouse holds, and <see cref="ListAt"/>'s numbers.</summary>
    enum MCList : int
    {
        NoList,
        InventoryList,
        GiveList,
        GetList,
        TheirList,
    };

    explicit MCTradeClassic(MCClassicHost& host);

    /// <summary>The page shown: the inventory's tab as logistics has it, its box blank, every list from the top, the table opened.</summary>
    void SetUp();
    /// <summary>The page left: anything carried put back, the arrows and columns let go.</summary>
    void OnHide();
    /// <summary>The inventory on tab <paramref name="tab"/>, from the top.</summary>
    void ShowInventory(MCTab tab);
    /// <summary>The page on the inventory's tab <paramref name="tab"/>, the game's state left as it is: a copy's (its lists' sizes made ahead).</summary>
    void ShowAsOn(MCTab tab);
    /// <summary>A mouse event at a point of the 640x480 screen (MCCampaignClassic's kinds).</summary>
    void Mouse(int kind, int x, int y, int button);
    /// <summary>Escape: what's carried back where it was; whether anything was.</summary>
    bool Back();
    /// <summary>An amount's arrow held let go of: the mouse's release goes to a message over the page, or the amount is another's.</summary>
    void LetGoArrow() { _Arrow.reset(); }
    /// <summary>Each frame: the table followed, a held arrow's steps, a held column's repeats.</summary>
    void Frame();
    /// <summary>The seat's lists replaced under the page (MCClassicParts::ListsReplaced): what was held let go, all shown again.</summary>
    void CatchUp();
    /// <summary>The inventory's tab shown.</summary>
    MCTab ShownTab() const { return _Inventory.Tab(); }
    /// <summary>The tab whose labels INVENTORY INFORMATION has.</summary>
    std::optional<MCTab> InfoTab() const { return _Inventory.InfoTab(); }
    /// <summary>The inventory's rows, and what a side of the table or the other's list shows (a test's look).</summary>
    std::vector<MCClassicInventory::MCRow> Rows() const { return _Inventory.Rows(); }
    size_t Shown(MCList list) const { return Things(list).size(); }
    /// <summary>Whether a thing is carried.</summary>
    bool Holds() const { return _Carry.has_value(); }
    /// <summary>The page back as it was left for MODERN; the inventory on <paramref name="tab"/> when MODERN changed the kind.</summary>
    void Resume(std::optional<MCTab> tab);
    /// <summary>Whether a column of the right part's holds the mouse's press.</summary>
    bool HoldsPane() const { return OnTheRight(_Grabbed); }
    std::optional<MCRmlScreen::MCDrawnList> ListAt(int x, int y);
    MCClassicParts::MCScroll& ScrollOf(int list);
    static bool OnTheRight(int list) { return list > InventoryList; }

    void PaintLook(MCPainter& painter) const;
    /// <summary>The page's picture's right part, under the table (in 1998's places).</summary>
    static void PaintPaneLook(MCPainter& pane);
    void PaintInventory(MCPainter& painter) { _Inventory.PaintList(painter); }
    /// <summary>The table, or ComStar's counter, and the list under it, in 1998's places.</summary>
    void PaintPane(MCPainter& painter);
    void PaintIcon(MCPainter& painter);
    /// <summary>What the page can draw, painted on <paramref name="painter"/> (scratch: what the pages read ahead).</summary>
    void PaintAll(MCPainter& painter) const;
    /// <summary>
    /// The right part's lettered words (its buttons', its headers'), a 1998 pixel <paramref name="pixels"/> of the window's,
    /// from (<paramref name="left"/>, <paramref name="top"/>) of 1998's screen.
    /// </summary>
    std::vector<MCClassicLetters::MCWords> Words(double pixels, int left, int top) const;

private:
    using MCAmount = MCTradeTable::MCAmount;
    using MCRow = MCClassicInventory::MCRow;

    /// <summary>A thing on the table or in the other's list, as it was when the lists were last read.</summary>
    struct MCHeld
    {
        MCCoopTraded Thing;
        MCRow Row;
        int32_t Count = 1;
    };

    /// <summary>What's carried: from which list, by which button.</summary>
    struct MCCarry
    {
        int From = NoList;
        MCHeld Held;
        /// <summary>The right button's carry (release 12's Carrying): put down where it goes wherever it's let go.</summary>
        bool Right = false;
        int IconX = 0;
        int IconY = 0;
    };

    /// <summary>An amount's arrow the mouse holds: -1 down, 1 up.</summary>
    struct MCArrow
    {
        MCAmount Amount = MCAmount::Give;
        int32_t Steps = 0;

        bool operator==(const MCArrow&) const = default;
    };

    /// <summary>One of the metal buttons: when it's there, its place, its word.</summary>
    struct MCButtonPlace
    {
        MCButton Button;
        MCTradeTable::MCStage Stage;
        int Left = 0;
        int Top = 0;
        int Width = 0;
        std::string_view Word;
    };

    static const std::array<MCButtonPlace, 8> Buttons;

    MCTradeTable& Table() const { return _Host.Open().Trade; }
    static MCRow RowOf(const MCTradeTable::MCFound& found);
    /// <summary>The inventory's row's thing, as a trade names it.</summary>
    static MCCoopTraded TradedOf(const MCRow& row);
    /// <summary>The table's sides and the other's list read again.</summary>
    void ReadLists();
    const std::vector<MCHeld>& Things(int list) const;
    static size_t SideAt(int list) { return static_cast<size_t>(list - GiveList); }

    // ---- Where things are (the right part's points 1998's: <see cref="Local"/>) ----

    int Local(int x) const { return x - _Host.LeftExtra(); }
    /// <summary>The first row of the other's list's well, and of its list; the list's height as shown.</summary>
    int WellTop() const;
    int ListTop() const { return WellTop() + MCClassicTokens::Trade::ListDown; }
    int ListHeight() const;
    int TopOf(int list) const;
    /// <summary>The list at a point, whatever its length.</summary>
    int PaneAt(int x, int y) const;
    bool OnColumn(int list, int x) const;
    int SlotWidth(size_t side) const;
    std::optional<MCHeld> ThingAt(int list, int x, int y, bool press) const;
    static int NameLeft(size_t partner, size_t partners);
    std::optional<size_t> NameAt(int x, int y) const;
    /// <summary>The numbers' boxes shown now, and the arrow at a point of the right part.</summary>
    struct MCNumber
    {
        MCAmount Amount = MCAmount::Give;
        int Left = 0;
        int Top = 0;
        bool Arrows = false;
    };

    std::vector<MCNumber> Numbers() const;
    std::optional<MCArrow> ArrowAt(int x, int y) const;
    std::optional<MCButton> ButtonAt(int x, int y) const;
    bool OverTable(int x, int y) const;

    void ScreenHover(int x, int y);
    void ScreenClick(int x, int y);
    /// <summary>The red line's help over a thing of <paramref name="list"/>: what dragging it does now; empty when nothing.</summary>
    std::string_view HelpOf(int list) const;
    void ListMouse(int list, int kind, int x, int y, int button);
    void CarryMouse(int kind, int x, int y, int button);
    /// <summary>The carried thing put down at a point: whether that made its move.</summary>
    bool PutDown(const MCCarry& carry, int x, int y);
    void Press(MCButton button);
    /// <summary>The held arrow's amount moved, heard when <paramref name="heard"/>.</summary>
    void StepAmount(const MCArrow& arrow, int32_t steps, bool heard);
    /// <summary>A side's slots scrolled to the one <paramref name="thing"/> is in.</summary>
    void ShowSlot(MCSide side, const MCCoopTraded& thing);

    void PaintTable(MCPainter& painter);
    void PaintSide(MCPainter& painter, size_t side);
    void PaintCounter(MCPainter& painter);
    void PaintNumber(MCPainter& painter, const MCNumber& number) const;
    void PaintWell(MCPainter& painter) const;
    void PaintTheirs(MCPainter& painter);
    void PaintButtons(MCPainter& painter) const;

    MCClassicHost& _Host;
    MCClassicInventory _Inventory;
    std::array<std::vector<MCHeld>, 2> _Sides;
    std::vector<MCHeld> _Theirs;
    std::array<MCClassicParts::MCScroll, 2> _SideScrolls;
    MCClassicParts::MCScroll _TheirScroll;
    /// <summary>Whose list was read last (a seat; none: ComStar's), and whether the lists are to be read again.</summary>
    std::optional<size_t> _ReadSeat;
    bool _Due = true;
    std::optional<MCCarry> _Carry;
    /// <summary>The button pressed in while the mouse holds it, and the arrow.</summary>
    std::optional<MCButton> _Pressed;
    std::optional<MCArrow> _Arrow;
    MCHeldArrow _HeldArrow;
    /// <summary>The list whose column holds the mouse's press.</summary>
    int _Grabbed = NoList;
    uint64_t _RepeatAt = 0;
    int _MouseY = 0;
    /// <summary>The colour the campaign letters its panels' headers in, once the page has shown.</summary>
    std::string _HeaderInk;
    /// <summary>MCPlanningActions::Replaced as the lists were last shown.</summary>
    uint64_t _Replaced = 0;
};
