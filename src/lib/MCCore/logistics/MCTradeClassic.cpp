#include "stdafx.h"
#include "logistics/MCTradeClassic.h"
#include "MCPort.h"
#include "gui/MCFontGlyphs.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCComStar.h"
#include "logistics/MCPlanningActions.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogisticsShared.h"
#include "sound/MCMenuSounds.h"
#include "ui/MCRmlGameFonts.h"

#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <format>
#include <tuple>
#include <utility>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Trade;
    using namespace MCClassicParts;

    using MCAmount = MCTradeTable::MCAmount;
    using MCButton = MCTradeTable::MCButton;
    using MCStage = MCTradeTable::MCStage;
    using MCWords = MCClassicLetters::MCWords;
    using MCMenuSounds::ClickSound;
    using MCMenuSounds::PickedUpSound;
    using MCMenuSounds::PilotPickedSpeech;
    using MCMenuSounds::PlacedSound;
    using MCMenuSounds::RefusedSound;
    using MCMenuSounds::TabSound;

    /// <summary>The page's picture is PURCHASING's: its right part is the black the table is on.</summary>
    constexpr std::string_view Background = MCClassicTokens::InventoryList::PurchasePicture;

    /// <summary>
    /// The metal buttons: BEGIN MISSION's (lsbdf00, held, and with nothing to do), the names' a variant's button of
    /// PURCHASING's, the sides' strips a lance's label (lsbdf02). Each is drawn at the width it needs, its word lettered.
    /// </summary>
    constexpr std::string_view ButtonArt = "art:logart/lsbdf00";
    constexpr std::string_view ButtonHeldArt = "art:logart/lsbdf01";
    constexpr std::string_view ButtonOffArt = "art:logart/lsbdf00a";
    constexpr MCPlate ButtonPlate{
        .Width = 94, .Height = ButtonHeight, .LeftEnd = 3, .RightEnd = 4, .SliceLeft = 3, .SliceWidth = 3};
    constexpr std::string_view NameArt = "art:logart/lspbim01";
    constexpr std::string_view NameHeldArt = "art:logart/lspbim04";
    constexpr MCPlate NamePlate{
        .Width = 19, .Height = NameHeight, .LeftEnd = 3, .RightEnd = 3, .SliceLeft = 3, .SliceWidth = 2};
    constexpr std::string_view StripArt = "art:logart/lsbdf02";
    constexpr MCPlate StripPlate{
        .Width = 129, .Height = StripHeight, .LeftEnd = 5, .RightEnd = 10, .SliceLeft = 76, .SliceWidth = 37};

    /// <summary>The purchase window's arrows, up then down, plain and held.</summary>
    constexpr std::array<std::string_view, 2> ArrowArt = {"art:logart/lspcb05", "art:logart/lspcb06"};
    constexpr std::array<std::string_view, 2> ArrowHeldArt = {"art:logart/lspcb07", "art:logart/lspcb09"};

    /// <summary>The words' faces, as 1998's pictures have theirs, their tops in their buttons and strips, their inks.</summary>
    constexpr MCClassicLetters::MCFace ButtonFace{.Weight = 700, .Capitals = 9.3, .Width = 0.9};
    constexpr MCClassicLetters::MCFace NameFace{.Weight = 700, .Capitals = 8.9, .Width = 0.88, .Lean = 0.15};
    constexpr MCClassicLetters::MCFace StripFace{.Weight = 600, .Capitals = 8.4, .Width = 0.85, .Lean = 0.15};
    constexpr MCClassicLetters::MCFace HeaderFace{.Weight = 600, .Capitals = 8.0, .Width = 0.85, .Lean = 0.15};
    constexpr double ButtonWordTop = 4.2;
    constexpr double NameWordTop = 4.5;
    constexpr double StripWordTop = 3.0;
    constexpr double StripWordLeft = 7.7;
    /// <summary>What a button's word keeps clear of its ends.</summary>
    constexpr int WordMargin = 4;
    constexpr std::string_view WordInk = "#161616";
    constexpr std::string_view HeldInk = "#ffffff";
    constexpr std::string_view OffInk = "#545454";
    constexpr std::string_view HeaderInk = "#545454";

    constexpr std::array<std::string_view, 2> StripWords = {"YOU GIVE", "YOU GET"};
    constexpr std::string_view ReturnWord = "RETURN";
    constexpr std::string_view EndLeaseWord = "END LEASE";
    constexpr std::string_view HeaderFormat = "{}'S INVENTORY LISTING";

    /// <summary>The labels, in the game's own small font.</summary>
    constexpr std::string_view WithLabel = "TRADE WITH";
    constexpr std::string_view PointsWord = "RP";
    constexpr std::string_view RemainingLabel = "RP REMAINING";
    constexpr std::string_view TheirPointsEnd = "'S RP";
    constexpr std::string_view WaitingStart = "WAITING FOR ";
    constexpr std::string_view OwedLabel = "YOU OWE";
    constexpr std::string_view InterestLabel = "INTEREST";
    constexpr std::string_view AmountLabel = "AMOUNT";
    constexpr std::string_view InterestFormat = "{}% per mission";
    constexpr std::string_view LeaseCostFormat = "{} RP PER MISSION";
    constexpr std::string_view LeaseEndFormat = "{} RP TO END";
    /// <summary>What a label's words keep clear of its figures.</summary>
    constexpr int LabelGap = 4;

    /// <summary>The red line's help over each list (MCList's order), and over ComStar's 'Mech.</summary>
    constexpr std::array<std::string_view, 5> ListHelp = {
        "", "Drag onto the table to give.", "Drag back to inventory to keep.", "Drag back to their inventory to leave.",
        "Drag onto the table to ask for."};
    constexpr std::string_view LeaseHelp = "Drag to inventory to lease.";

    /// <summary>The other's things, in the inventory's tabs' order.</summary>
    constexpr std::array<MCCoopThing, 4> Kinds = {MCCoopThing::Mech, MCCoopThing::MechWarrior, MCCoopThing::Part,
                                                  MCCoopThing::Vehicle};

    constexpr double MsASecond = 1000.0;

    /// <summary>1998's inclusive zone over a box.</summary>
    constexpr MCZone ZoneOf(int left, int top, int width, int height)
    {
        return {left, top, left + width - 1, top + height - 1};
    }

    /// <summary><paramref name="figures"/> ending at <paramref name="right"/>; its left.</summary>
    int TextTo(MCPainter& painter, int right, int y, const MCGuiFont& font, std::string_view figures)
    {
        const int left = right - MCRmlGameFonts::WidthShown(font, figures);
        painter.Text(left, y, font, figures);
        return left;
    }

    /// <summary>
    /// A player's name in capitals in the game's fonts' bytes with <paramref name="before"/> and <paramref name="after"/> it,
    /// the name cut to fit <paramref name="width"/>.
    /// </summary>
    std::string NameLabel(std::string_view before, const std::string& name, std::string_view after, int width)
    {
        std::string bytes = MCFontGlyphs::TextOf(Rml::StringUtilities::ToUpper(name));
        const auto label = [&] { return std::format("{}{}{}", before, bytes, after); };

        while (!bytes.empty() && MCRmlGameFonts::WidthShown(*BlueDropFont, label()) > width)
        {
            bytes.pop_back();
        }

        return label();
    }

    bool Same(const MCCoopTraded& one, const MCCoopTraded& other)
    {
        return one.Kind == other.Kind && one.Thing == other.Thing;
    }
}

const std::array<MCTradeClassic::MCButtonPlace, 8> MCTradeClassic::Buttons = {{{.Button = MCButton::Clear,
                                                                                .Stage = MCStage::Making,
                                                                                .Left = ClearLeft,
                                                                                .Top = ButtonsTop,
                                                                                .Width = ShortWidth,
                                                                                .Word = "CLEAR"},
                                                                               {.Button = MCButton::Trade,
                                                                                .Stage = MCStage::Making,
                                                                                .Left = MainLeft,
                                                                                .Top = ButtonsTop,
                                                                                .Width = MainWidth,
                                                                                .Word = "TRADE"},
                                                                               {.Button = MCButton::Cancel,
                                                                                .Stage = MCStage::Waiting,
                                                                                .Left = MainLeft,
                                                                                .Top = ButtonsTop,
                                                                                .Width = MainWidth,
                                                                                .Word = "CANCEL"},
                                                                               {.Button = MCButton::Decline,
                                                                                .Stage = MCStage::Offered,
                                                                                .Left = OtherLeft,
                                                                                .Top = ButtonsTop,
                                                                                .Width = OtherWidth,
                                                                                .Word = "DECLINE"},
                                                                               {.Button = MCButton::Accept,
                                                                                .Stage = MCStage::Offered,
                                                                                .Left = MainLeft,
                                                                                .Top = ButtonsTop,
                                                                                .Width = MainWidth,
                                                                                .Word = "ACCEPT"},
                                                                               {.Button = MCButton::PayBack,
                                                                                .Stage = MCStage::ComStar,
                                                                                .Left = OtherLeft,
                                                                                .Top = ComStarButtonsTop,
                                                                                .Width = OtherWidth,
                                                                                .Word = "PAY BACK"},
                                                                               {.Button = MCButton::Borrow,
                                                                                .Stage = MCStage::ComStar,
                                                                                .Left = MainLeft,
                                                                                .Top = ComStarButtonsTop,
                                                                                .Width = MainWidth,
                                                                                .Word = "BORROW"},
                                                                               {.Button = MCButton::Lease,
                                                                                .Stage = MCStage::ComStar,
                                                                                .Left = LeaseLeft,
                                                                                .Top = LeaseTop,
                                                                                .Width = ShortWidth,
                                                                                .Word = "LEASE"}}};

MCTradeClassic::MCTradeClassic(MCClassicHost& host) : _Host(host), _Inventory(host)
{
    // What's on the table is out of the list.
    _Inventory.SetOut(
        [&host](const MCRow& row)
        {
            const MCTradeTable& table = host.Open().Trade;
            return table.CountOn(MCSide::Give, TradedOf(row));
        });
}

void MCTradeClassic::SetUp()
{
    OnHide();
    MCClassicParts::ListsReplaced(_Replaced);
    Table().Open();
    _Inventory.SetUp(static_cast<MCTab>(_Host.Open().Kind), true, true);
    _HeaderInk.clear();
    _ReadSeat.reset();
    _Due = true;
}

void MCTradeClassic::OnHide()
{
    _Carry.reset();
    _Inventory.Unlift();
    _Pressed.reset();
    _Arrow.reset();
    _HeldArrow = {};
    _Grabbed = NoList;

    for (const int list : {InventoryList, GiveList, GetList, TheirList})
    {
        ScrollOf(list).Release(false);
    }
}

void MCTradeClassic::ShowInventory(MCTab tab)
{
    _Inventory.SetUp(tab, true, true);
}

void MCTradeClassic::ShowAsOn(MCTab tab)
{
    _Carry.reset();
    _Inventory.Unlift();
    _Inventory.ShowTab(tab, true, true);
    ReadLists();
}

void MCTradeClassic::Resume(std::optional<MCTab> tab)
{
    MCClassicParts::ListsReplaced(_Replaced);
    _Inventory.SetUp(tab.value_or(_Inventory.Tab()), tab.has_value(), true);
    _Due = true;
}

void MCTradeClassic::CatchUp()
{
    if (!MCClassicParts::ListsReplaced(_Replaced))
    {
        return;
    }

    _Carry.reset();
    _Inventory.Unlift();
    _Inventory.SetUp(_Inventory.Tab(), false, true);
    _Due = true;
}

void MCTradeClassic::Frame()
{
    CatchUp();

    // A thing in hand holds the host's seat state back until it's put down, as on the other pages.
    if (_Carry.has_value())
    {
        MCPlanningActions::Busy();
    }

    const uint64_t now = NowMs();

    if (const int32_t steps =
            _HeldArrow.Steps(_Arrow.has_value() ? _Arrow->Steps : 0, static_cast<double>(now) / MsASecond);
        steps != 0)
    {
        StepAmount(*_Arrow, steps, false);
    }

    if (_Grabbed != NoList && now >= _RepeatAt)
    {
        _RepeatAt = now + RepeatMs;

        if (MCScroll& scroll = ScrollOf(_Grabbed); scroll.HeldArrow() != 0)
        {
            scroll.Repeat(_MouseY - TopOf(_Grabbed));
        }
    }

    if (Table().Follow() || std::exchange(_Due, false))
    {
        _Due = false;
        ReadLists();
    }
}

bool MCTradeClassic::Back()
{
    if (!_Carry.has_value())
    {
        return false;
    }

    // Nothing has left its list but its row's drawing.
    _Carry.reset();
    _Inventory.Unlift();
    _Inventory.SetUp(_Inventory.Tab(), false, true);
    PlayLogSound(PlacedSound);
    return true;
}

// What it lists

MCTradeClassic::MCRow MCTradeClassic::RowOf(const MCTradeTable::MCFound& found)
{
    if (found.Unit == nullptr)
    {
        return {.Warrior = found.Warrior, .Part = found.Part};
    }

    return found.Unit->PartType == MCLogPart::MechPart
               ? MCRow{.Mech = std::static_pointer_cast<MCLogMech>(found.Unit)}
               : MCRow{.Vehicle = std::static_pointer_cast<MCLogVehicle>(found.Unit)};
}

MCCoopTraded MCTradeClassic::TradedOf(const MCRow& row)
{
    return row.Mech != nullptr      ? MCTradeTable::TradedOf(*row.Mech)
           : row.Warrior != nullptr ? MCTradeTable::TradedOf(*row.Warrior)
           : row.Part != nullptr    ? MCTradeTable::TradedOf(*row.Part)
                                    : MCTradeTable::TradedOf(*row.Vehicle);
}

void MCTradeClassic::ReadLists()
{
    if (_HeaderInk.empty())
    {
        _HeaderInk = MCPainter::LetteringInk(MCClassicTokens::Campaign::Picture, WellWords, HeaderInk);
    }

    MCTradeTable& table = Table();

    for (const MCSide side : {MCSide::Give, MCSide::Get})
    {
        std::vector<MCHeld>& things = _Sides[static_cast<size_t>(side)];
        things.clear();

        for (const MCCoopTraded& thing : table.On(side).Things)
        {
            things.push_back({.Thing = thing, .Row = RowOf(table.Found(side, thing)), .Count = thing.Count});
        }
    }

    _Theirs.clear();

    if (table.Stage() == MCStage::ComStar)
    {
        // Its counter's one 'Mech, whether it's out on lease or not.
        _Theirs.push_back({.Row = RowOf(table.Found(MCSide::Get, {}))});
    }
    else
    {
        for (const MCCoopThing kind : Kinds)
        {
            for (const MCCoopTraded& thing : table.LeftOf(MCSide::Get, kind))
            {
                _Theirs.push_back({.Thing = thing,
                                   .Row = RowOf(table.Found(MCSide::Get, thing)),
                                   .Count = table.Left(MCSide::Get, thing)});
            }
        }
    }

    // Another's list, and what's on the table with them, from the top; what's in hand was for the one before.
    if (const std::optional<size_t> seat = table.Partners()[table.Chosen()].Seat;
        std::exchange(_ReadSeat, seat) != seat)
    {
        LetGoArrow();
        _Carry.reset();
        _Inventory.Unlift();

        for (MCScroll* const scroll : {&_SideScrolls[0], &_SideScrolls[1], &_TheirScroll})
        {
            scroll->SetScrollPos(0.0f);
        }
    }
}

const std::vector<MCTradeClassic::MCHeld>& MCTradeClassic::Things(int list) const
{
    return list == TheirList ? _Theirs : _Sides[SideAt(list)];
}

// Where things are

int MCTradeClassic::WellTop() const
{
    return Table().Stage() == MCStage::ComStar ? ComStarWellTop : MCClassicTokens::Trade::WellTop;
}

int MCTradeClassic::ListHeight() const
{
    return ScreenHeight - _Host.PaneCut() - ListUp - ListTop();
}

int MCTradeClassic::TopOf(int list) const
{
    return list == InventoryList ? _Inventory.Top() : list == TheirList ? ListTop() : SlotsTop;
}

int MCTradeClassic::PaneAt(int x, int y) const
{
    if (_Inventory.InPane(x, y))
    {
        return InventoryList;
    }

    if (ZoneOf(ListLeft, ListTop(), ListWidth, ListHeight()).Holds(Local(x), y))
    {
        return TheirList;
    }

    if (Table().Stage() != MCStage::ComStar)
    {
        for (const int list : {GiveList, GetList})
        {
            if (ZoneOf(SideLefts[SideAt(list)], SlotsTop, SideWidth, SlotsHeight).Holds(Local(x), y))
            {
                return list;
            }
        }
    }

    return NoList;
}

int MCTradeClassic::SlotWidth(size_t side) const
{
    return static_cast<int>(_Sides[side].size()) > SlotsShown ? NarrowSlotWidth : SideWidth;
}

bool MCTradeClassic::OnColumn(int list, int x) const
{
    if (list == InventoryList)
    {
        return _Inventory.OnColumn(x);
    }

    return list == TheirList ? Local(x) >= ListLeft + ListContentWidth
                             : Local(x) >= SideLefts[SideAt(list)] + SlotWidth(SideAt(list));
}

MCScroll& MCTradeClassic::ScrollOf(int list)
{
    return list == InventoryList ? _Inventory.Scroll() : list == TheirList ? _TheirScroll : _SideScrolls[SideAt(list)];
}

std::optional<MCRmlScreen::MCDrawnList> MCTradeClassic::ListAt(int x, int y)
{
    const int list = PaneAt(x, y);

    if (list == NoList || !ScrollOf(list).Scrolls())
    {
        return std::nullopt;
    }

    return MCRmlScreen::MCDrawnList{.Which = list, .OnColumn = OnColumn(list, x)};
}

std::optional<MCTradeClassic::MCHeld> MCTradeClassic::ThingAt(int list, int x, int y, bool press) const
{
    if (list == InventoryList)
    {
        const std::optional<MCRow> row = _Inventory.RowAt(x, y, press);

        if (!row.has_value())
        {
            return std::nullopt;
        }

        return MCHeld{.Thing = TradedOf(*row), .Row = *row};
    }

    const bool theirs = list == TheirList;
    const bool comStar = theirs && Table().Stage() == MCStage::ComStar;
    const MCScroll& scroll = theirs ? _TheirScroll : _SideScrolls[SideAt(list)];
    const int step = theirs ? RowStep : SlotStep;
    const int down = y - TopOf(list) + scroll.Offset();
    const int across = Local(x) - (theirs ? ListLeft : SideLefts[SideAt(list)]);
    const int columns = theirs && !comStar ? Columns : 1;
    const int column = std::min(across / ColumnStep, columns - 1);
    const int width = comStar ? LeaseRowWidth : theirs ? RowWidth : SlotWidth(SideAt(list));

    if (down % step >= (theirs ? RowHeight : SlotHeight) || across - column * ColumnStep >= width)
    {
        return std::nullopt;
    }

    const auto at = static_cast<size_t>(down / step * columns + column);
    return at < Things(list).size() ? std::optional(Things(list)[at]) : std::nullopt;
}

int MCTradeClassic::NameLeft(size_t partner, size_t partners)
{
    return partner + 1 == partners ? ComStarLeft : NamesLeft + static_cast<int>(partner) * NamesStep;
}

std::optional<size_t> MCTradeClassic::NameAt(int x, int y) const
{
    const size_t partners = Table().Partners().size();

    for (size_t partner = 0; partner < partners; ++partner)
    {
        if (ZoneOf(NameLeft(partner, partners), NamesTop, NameWidth, NameHeight).Holds(x, y))
        {
            return partner;
        }
    }

    return std::nullopt;
}

std::vector<MCTradeClassic::MCNumber> MCTradeClassic::Numbers() const
{
    const MCStage stage = Table().Stage();

    if (stage == MCStage::ComStar)
    {
        return {{.Amount = MCAmount::ComStar, .Left = CounterLeft, .Top = AmountTop, .Arrows = true}};
    }

    const bool arrows = stage == MCStage::Making;
    return {{.Amount = MCAmount::Give, .Left = SideLefts[0] + PointsBox, .Top = PointsTop, .Arrows = arrows},
            {.Amount = MCAmount::Get, .Left = SideLefts[1] + PointsBox, .Top = PointsTop, .Arrows = arrows}};
}

std::optional<MCTradeClassic::MCArrow> MCTradeClassic::ArrowAt(int x, int y) const
{
    constexpr int width = MCClassicTokens::Purchase::SpinWidth;
    constexpr int height = MCClassicTokens::Purchase::SpinHeight;

    for (const MCNumber& number : Numbers())
    {
        for (const auto& [top, steps] : {std::pair{UpTop, 1}, std::pair{DownTop, -1}})
        {
            if (number.Arrows && ZoneOf(number.Left + ArrowsLeft, number.Top + top, width, height).Holds(x, y))
            {
                return MCArrow{.Amount = number.Amount, .Steps = steps};
            }
        }
    }

    return std::nullopt;
}

std::optional<MCTradeClassic::MCButton> MCTradeClassic::ButtonAt(int x, int y) const
{
    const MCStage stage = Table().Stage();
    const auto at = std::ranges::find_if(
        Buttons, [&](const MCButtonPlace& place)
        { return place.Stage == stage && ZoneOf(place.Left, place.Top, place.Width, ButtonHeight).Holds(x, y); });
    return at != Buttons.end() ? std::optional(at->Button) : std::nullopt;
}

bool MCTradeClassic::OverTable(int x, int y) const
{
    return Local(x) > MCClassicTokens::Screen::PaneLeft && Local(x) < ScreenWidth &&
           y >= MCClassicTokens::Screen::PaneTop && y < WellTop();
}

// The mouse

void MCTradeClassic::Mouse(int kind, int x, int y, int button)
{
    _MouseY = y;

    // As the 'MECH BAY's (MCMechBayClassic::Mouse): new lists first, then the press.
    if (kind == MousePress && !Holds())
    {
        CatchUp();
    }

    // (Let go of whatever else the mouse does: a thing carried by the other button takes the release.)
    if (kind == MouseRelease)
    {
        _Pressed.reset();
        LetGoArrow();
    }

    if (_Carry.has_value())
    {
        CarryMouse(kind, x, y, button);
        return;
    }

    if (_Grabbed != NoList)
    {
        if (kind == MouseMove)
        {
            ScrollOf(_Grabbed).Drag(y - TopOf(_Grabbed));
        }
        else if (kind == MouseRelease)
        {
            ScrollOf(_Grabbed).Release(OnColumn(_Grabbed, x));
            _Grabbed = NoList;
        }

        return;
    }

    const int list = PaneAt(x, y);

    if (kind == MouseWheel)
    {
        if (list != NoList)
        {
            ScrollOf(list).Wheel(button);
        }

        return;
    }

    // The lease's button is on its row.
    if (list != NoList && !ButtonAt(Local(x), y).has_value())
    {
        ListMouse(list, kind, x, y, button);
        return;
    }

    ScreenHover(x, y);

    if (kind == MousePress && button == LeftButton)
    {
        ScreenClick(x, y);
    }
}

void MCTradeClassic::ScreenHover(int x, int y)
{
    _Inventory.Blank();

    if (_Host.BarHover(x, y))
    {
        return;
    }

    if (const std::optional<size_t> tab = _Inventory.TabAt(MCClassicTokens::Purchase::TabHover, x, y); tab.has_value())
    {
        _Host.ShowHelp(MCClassicTokens::Inventory::TabHelp[*tab]);
        return;
    }

    _Host.ShowHelp(std::nullopt);
}

void MCTradeClassic::ScreenClick(int x, int y)
{
    if (_Host.BarClick(x, y))
    {
        return;
    }

    if (const std::optional<size_t> tab = _Inventory.TabAt(MCClassicTokens::Purchase::TabClick, x, y); tab.has_value())
    {
        PlayLogSound(TabSound);
        _Inventory.SetUp(static_cast<MCTab>(*tab), true, true);
        return;
    }

    if (const std::optional<size_t> partner = NameAt(Local(x), y); partner.has_value())
    {
        PlayLogSound(ClickSound);
        Table().Choose(*partner);
        _Due = true;
    }
    else if (const std::optional<MCArrow> arrow = ArrowAt(Local(x), y); arrow.has_value())
    {
        _Arrow = arrow;
        StepAmount(*arrow, arrow->Steps, true);
    }
    else if (const std::optional<MCButton> pressed = ButtonAt(Local(x), y); pressed.has_value())
    {
        Press(*pressed);
    }
}

void MCTradeClassic::StepAmount(const MCArrow& arrow, int32_t steps, bool heard)
{
    const bool moved = Table().Step(arrow.Amount, steps);

    if (heard)
    {
        PlayLogSound(moved ? ClickSound : RefusedSound);
    }
}

void MCTradeClassic::Press(MCButton button)
{
    // More units than a player may have: said, as the store says it.
    if (Table().NeedsRoom(button))
    {
        PlayLogSound(RefusedSound);
        _Host.ShowMessage(MCFontGlyphs::TextOf(Table().NoRoomText()));
        return;
    }

    if (!Table().Press(button))
    {
        PlayLogSound(RefusedSound);
        return;
    }

    _Pressed = button;
    PlayLogSound(ClickSound);
    // (The help was for what was under the mouse before.)
    _Host.ShowHelp(std::nullopt);
    _Due = true;
}

std::string_view MCTradeClassic::HelpOf(int list) const
{
    if (Table().Stage() == MCStage::Making)
    {
        return ListHelp[static_cast<size_t>(list)];
    }

    const bool leases = Table().Stage() == MCStage::ComStar && list == TheirList &&
                        MCTradeTable::Lease() == MCTradeTable::MCLease::Lease;
    return leases ? LeaseHelp : std::string_view();
}

void MCTradeClassic::ListMouse(int list, int kind, int x, int y, int button)
{
    const bool press = kind == MousePress && button == LeftButton;

    if (press && OnColumn(list, x))
    {
        if (ScrollOf(list).ContentHeight() > 0)
        {
            _Grabbed = list;
            ScrollOf(list).Press(y - TopOf(list));
            _RepeatAt = NowMs() + RepeatMs;
        }

        return;
    }

    const std::optional<MCHeld> held = ThingAt(list, x, y, press);

    if (!held.has_value())
    {
        return;
    }

    // The row pointed at: its details, its help; a press picks it up (the left button drags, the right carries).
    _Inventory.ShowDetails(held->Row);

    if (kind == MouseMove)
    {
        _Host.ShowHelpLine(HelpOf(list));
        return;
    }

    if (kind != MousePress || (button != LeftButton && button != RightButton))
    {
        return;
    }

    if (held->Row.Warrior != nullptr)
    {
        PlayPilotSpeech(held->Row.Warrior->PilotAudio, PilotPickedSpeech);
    }
    else
    {
        PlayLogSound(PickedUpSound);
    }

    const bool right = button == RightButton;
    const auto [iconX, iconY] = _Host.IconAt(MCClassicTokens::Tile::IconFromMouse);
    _Carry = MCCarry{.From = list, .Held = *held, .Right = right, .IconX = iconX, .IconY = iconY};

    // Dragged, a unit leaves the inventory's list, as on the other pages; a component stays.
    if (!right && list == InventoryList && held->Row.Part == nullptr)
    {
        _Inventory.Lift(held->Row);
    }
}

void MCTradeClassic::CarryMouse(int kind, int x, int y, int button)
{
    if (kind == MouseMove)
    {
        if (!_Carry->Right)
        {
            std::tie(_Carry->IconX, _Carry->IconY) = _Host.IconAt(MCClassicTokens::Tile::IconFromMouse);
        }

        return;
    }

    // The button that picked it up puts it down.
    if (kind != MouseRelease || button != (_Carry->Right ? RightButton : LeftButton))
    {
        return;
    }

    const MCCarry carry = *_Carry;
    _Carry.reset();
    _Inventory.Unlift();
    // (Its help was for picking it up.)
    _Host.ShowHelp(std::nullopt);
    // Let go on its own list, it's put back.
    const bool back = !carry.Right && PaneAt(x, y) == carry.From;
    PlayLogSound(back || PutDown(carry, x, y) ? PlacedSound : RefusedSound);
    _Inventory.SetUp(_Inventory.Tab(), false, true);
    _Due = true;
}

bool MCTradeClassic::PutDown(const MCCarry& carry, int x, int y)
{
    MCTradeTable& table = Table();
    const MCCoopTraded& thing = carry.Held.Thing;
    const auto put = [&](MCSide side)
    {
        const bool done = table.Put(side, thing);

        if (done)
        {
            ShowSlot(side, thing);
        }

        return done;
    };

    switch (carry.From)
    {
        case InventoryList:
            return (carry.Right || OverTable(x, y)) && put(MCSide::Give);
        case GiveList:
        case GetList:
        {
            const auto side = static_cast<MCSide>(SideAt(carry.From));
            const bool off = carry.From == GiveList ? _Inventory.OverInside(x, y) : PaneAt(x, y) == TheirList;
            const std::vector<MCCoopTraded>& on = table.On(side).Things;
            const auto at =
                std::ranges::find_if(on, [&thing](const MCCoopTraded& other) { return Same(other, thing); });
            return (carry.Right || off) && at != on.end() && table.TakeOff(side, static_cast<size_t>(at - on.begin()));
        }
        case TheirList:
        {
            if (table.Stage() != MCStage::ComStar)
            {
                return (carry.Right || OverTable(x, y)) && put(MCSide::Get);
            }

            // Leased from its row too; returned by its button alone.
            return (carry.Right || _Inventory.OverInside(x, y)) &&
                   MCTradeTable::Lease() == MCTradeTable::MCLease::Lease && table.Press(MCButton::Lease);
        }
        default:
            return false;
    }
}

void MCTradeClassic::ShowSlot(MCSide side, const MCCoopTraded& thing)
{
    ReadLists();
    const std::vector<MCHeld>& things = _Sides[static_cast<size_t>(side)];
    const auto at = std::ranges::find_if(things, [&thing](const MCHeld& held) { return Same(held.Thing, thing); });
    MCScroll& scroll = _SideScrolls[static_cast<size_t>(side)];
    const int top = static_cast<int>(at - things.begin()) * SlotStep;
    scroll.Show(std::max(static_cast<int>(things.size()), SlotsShown) * SlotStep, true);

    if (const int under = top + SlotStep - SlotsHeight; scroll.Offset() < under)
    {
        scroll.Move(static_cast<float>(under - scroll.Offset()));
    }
    else if (scroll.Offset() > top)
    {
        scroll.Move(static_cast<float>(top - scroll.Offset()));
    }
}

// Painting

void MCTradeClassic::PaintLook(MCPainter& painter) const
{
    _Inventory.PaintPicture(painter, Background, MCClassicTokens::InventoryList::PurchaseRetailPicture);
    _Inventory.PaintInfo(painter);
}

void MCTradeClassic::PaintPaneLook(MCPainter& pane)
{
    MCClassicInventory::PaintPanePicture(pane, Background);
}

void MCTradeClassic::PaintPane(MCPainter& painter)
{
    const MCTradeTable& table = Table();
    painter.Text(LabelLeft, WithTop, *BlueDropFont, WithLabel);

    for (size_t partner = 0; partner < table.Partners().size(); ++partner)
    {
        PaintPlate(painter, NameLeft(partner, table.Partners().size()), NamesTop, NameWidth,
                   partner == table.Chosen() ? NameHeldArt : NameArt, NamePlate);
    }

    PaintWell(painter);
    PaintTheirs(painter);

    if (table.Stage() == MCStage::ComStar)
    {
        PaintCounter(painter);
    }
    else
    {
        PaintTable(painter);
    }

    for (const MCNumber& number : Numbers())
    {
        PaintNumber(painter, number);
    }

    PaintButtons(painter);
}

void MCTradeClassic::PaintTable(MCPainter& painter)
{
    const MCTradeTable& table = Table();

    for (size_t side = 0; side < _Sides.size(); ++side)
    {
        PaintPlate(painter, SideLefts[side], StripTop, SideWidth, StripArt, StripPlate);
        PaintSide(painter, side);
        painter.Text(SideLefts[side] + PointsLabel, PointsTop + FiguresTop, *BlueDropFont, PointsWord);
    }

    if (table.Stage() == MCStage::Waiting)
    {
        painter.Text(LabelLeft, WaitingTop, *BlueDropFont,
                     NameLabel(WaitingStart, table.PartnerName(), {}, ScreenWidth - LabelLeft));
        return;
    }

    painter.Text(LabelLeft, RemainingTop, *BlueDropFont, RemainingLabel);
    TextTo(painter, RemainingRight, RemainingTop, *YellowDropFont, std::to_string(table.PointsLeft()));

    if (const std::optional<MCCoopHoldings> theirs = table.Holdings(MCSide::Get); theirs.has_value())
    {
        const int figures =
            TextTo(painter, RemainingRight, TheirPointsTop, *YellowDropFont, std::to_string(theirs->Points()));
        painter.Text(LabelLeft, TheirPointsTop, *BlueDropFont,
                     NameLabel({}, table.PartnerName(), TheirPointsEnd, figures - LabelGap - LabelLeft));
    }
}

void MCTradeClassic::PaintSide(MCPainter& painter, size_t side)
{
    const std::vector<MCHeld>& things = _Sides[side];
    const int slots = std::max(static_cast<int>(things.size()), SlotsShown);
    const int width = SlotWidth(side);
    MCScroll& scroll = _SideScrolls[side];
    scroll.SetPaneHeight(SlotsHeight);
    scroll.SetRowHeight(SlotStep);

    if (const int content = slots * SlotStep; content != scroll.ContentHeight())
    {
        scroll.Show(content, true);
    }

    MCPainter view = painter.Clipped(SideLefts[side], SlotsTop, SideWidth, SlotsHeight)
                         .At(SideLefts[side], SlotsTop - scroll.Offset());

    for (int slot = 0; slot < slots; ++slot)
    {
        const int top = slot * SlotStep;

        if (top + SlotStep <= scroll.Offset() || top >= scroll.Offset() + SlotsHeight)
        {
            continue;
        }

        view.Fill(0, top, width, SlotHeight, SlotEdge);
        view.Fill(1, top + 1, width - 2, SlotHeight - 2, Black);

        if (static_cast<size_t>(slot) < things.size())
        {
            const MCHeld& held = things[static_cast<size_t>(slot)];
            MCPainter row = view.Clipped(1, top + 1, width - 2, SlotHeight - 2).At(RowInSlot, top);
            MCClassicInventory::PaintRow(
                row, held.Row, width - RowInSlot - 1 - MCClassicTokens::Inventory::RowArtWidth + 1, held.Count);
        }
    }

    if (width < SideWidth)
    {
        PaintColumn(painter, SideLefts[side] + SideWidth - SliderWidth, SlotsTop, SlotsHeight - 1, scroll);
    }
}

void MCTradeClassic::PaintCounter(MCPainter& painter)
{
    const auto row = [&painter](int top, std::string_view label, const std::string& figures)
    {
        painter.Text(LabelLeft, top, *BlueDropFont, label);
        painter.Text(CounterLeft, top, *YellowDropFont, figures);
    };

    row(OwedTop, OwedLabel, std::to_string(MCComStar::Owed()));
    row(InterestTop, InterestLabel, std::format(InterestFormat, MCComStar::InterestPercent));
    painter.Text(LabelLeft, AmountTop + FiguresTop, *BlueDropFont, AmountLabel);
    TextTo(painter, LeaseCostRight, LeaseCostTop, *BlueDropFont,
           MCTradeTable::Lease() == MCTradeTable::MCLease::End ? std::format(LeaseEndFormat, MCComStar::MechPrice)
                                                               : std::format(LeaseCostFormat, MCComStar::LeaseCost));
}

void MCTradeClassic::PaintNumber(MCPainter& painter, const MCNumber& number) const
{
    MCPainter box = painter.At(number.Left, number.Top);
    box.Fill(0, 0, NumberWidth, NumberHeight, NumberEdge);
    box.Fill(1, 1, NumberWidth - 2, NumberHeight - 2, Black);
    TextTo(box, FiguresRight, FiguresTop, *MedWhiteFont, std::to_string(Table().After(number.Amount, 0)));

    if (!number.Arrows)
    {
        return;
    }

    for (const auto& [at, top, steps] : {std::tuple{size_t{0}, UpTop, 1}, std::tuple{size_t{1}, DownTop, -1}})
    {
        const bool held = _Arrow == MCArrow{.Amount = number.Amount, .Steps = steps};
        box.Picture(ArrowsLeft, top, MCClassicTokens::Purchase::SpinWidth, MCClassicTokens::Purchase::SpinHeight,
                    (held ? ArrowHeldArt : ArrowArt)[at]);
    }
}

void MCTradeClassic::PaintWell(MCPainter& painter) const
{
    constexpr int left = MCClassicTokens::Screen::PaneLeft;
    constexpr int right = ScreenWidth;
    const int top = WellTop();
    const int bottom = ScreenHeight - _Host.PaneCut();

    // The picture's rows from `row` on drawn at `y`, `rows` of them, from column `from` of the right part on, the picture
    // `shift` columns further left (as much wider: its right end stays).
    const auto part = [&painter](int from, int y, int rows, int row, int shift)
    {
        painter.Clipped(left + from, y, right - left - from, rows)
            .At(left - shift, y - row)
            .PictureInBands(ScreenWidth, ScreenHeight, MCClassicTokens::Campaign::Picture,
                            right - left - WellPictureWidth + shift, WellBands,
                            MCClassicTokens::Campaign::RetailPicture);
    };

    constexpr int header = WellListRow - WellHeaderRow;
    part(0, top, header, WellHeaderRow, 0);
    part(WellEdgeWidth, top, header, WellHeaderRow, WellWordsWidth);
    const int foot = bottom - (ScreenHeight - WellFootRow);

    for (int y = top + header, row = WellListRow; y < foot; row = WellRepeatRow)
    {
        const int rows = std::min(WellFootRow - row, foot - y);
        part(0, y, rows, row, 0);
        y += rows;
    }

    part(0, foot, bottom - foot, WellFootRow, 0);
    // (The picture has traces of the tiles READY AREA's list covers.)
    painter.Fill(ListLeft, ListTop() - ListEdge, ListWidth + ListEdge, ListHeight() + 2 * ListEdge, Black);
}

void MCTradeClassic::PaintTheirs(MCPainter& painter)
{
    const bool comStar = Table().Stage() == MCStage::ComStar;
    const int columns = comStar ? 1 : Columns;
    const int rows = (static_cast<int>(_Theirs.size()) + columns - 1) / columns;
    const int height = ListHeight();
    const int width = (comStar ? LeaseRowWidth : RowWidth) - MCClassicTokens::Inventory::RowArtWidth;
    _TheirScroll.SetPaneHeight(height);
    _TheirScroll.SetRowHeight(rows == 0 ? 0 : RowStep);

    if (const int content = std::max(rows * RowStep, height); content != _TheirScroll.ContentHeight())
    {
        _TheirScroll.Show(content, true);
    }

    const int offset = _TheirScroll.Offset();
    MCPainter view = painter.Clipped(ListLeft, ListTop(), ListContentWidth, height).At(ListLeft, ListTop() - offset);

    for (size_t at = 0; at < _Theirs.size(); ++at)
    {
        const int top = static_cast<int>(at) / columns * RowStep;

        if (top + RowHeight > offset && top < offset + height)
        {
            MCPainter row = view.At(static_cast<int>(at) % columns * ColumnStep, top);
            MCClassicInventory::PaintRow(row, _Theirs[at].Row, width, _Theirs[at].Count);
        }
    }

    PaintColumn(painter, ListLeft + ListContentWidth, ListTop(), height, _TheirScroll);
}

void MCTradeClassic::PaintButtons(MCPainter& painter) const
{
    const MCStage stage = Table().Stage();

    for (const MCButtonPlace& place : Buttons)
    {
        if (place.Stage == stage)
        {
            PaintPlate(painter, place.Left, place.Top, place.Width,
                       _Pressed == place.Button                                            ? ButtonHeldArt
                       : Table().CanPress(place.Button) || Table().NeedsRoom(place.Button) ? ButtonArt
                                                                                           : ButtonOffArt,
                       ButtonPlate);
        }
    }
}

std::vector<MCWords> MCTradeClassic::Words(double pixels, int left, int top) const
{
    const MCTradeTable& table = Table();
    const MCStage stage = table.Stage();
    std::vector<MCWords> words;
    const auto letter = [&](std::string_view text, const MCClassicLetters::MCFace& face, MCClassicLetters::MCRoom room,
                            std::string_view ink)
    {
        room.Left -= left;
        room.Top -= top;
        words.push_back(MCClassicLetters::Letter(text, face, room, ink, pixels));
    };

    const auto onPlate = [](int plateLeft, double wordTop, int width)
    {
        return MCClassicLetters::MCRoom{.Left = static_cast<double>(plateLeft + WordMargin),
                                        .Top = wordTop,
                                        .Width = static_cast<double>(width - 2 * WordMargin),
                                        .Align = MCClassicLetters::MCAlign::Middle};
    };

    for (size_t partner = 0; partner < table.Partners().size(); ++partner)
    {
        letter(Rml::StringUtilities::ToUpper(table.Partners()[partner].Name), NameFace,
               onPlate(NameLeft(partner, table.Partners().size()), NamesTop + NameWordTop, NameWidth),
               partner == table.Chosen() ? HeldInk : WordInk);
    }

    if (stage != MCStage::ComStar)
    {
        for (size_t side = 0; side < StripWords.size(); ++side)
        {
            letter(StripWords[side], StripFace,
                   {.Left = SideLefts[side] + StripWordLeft, .Top = StripTop + StripWordTop, .Width = SideWidth},
                   WordInk);
        }
    }

    letter(std::format(HeaderFormat, Rml::StringUtilities::ToUpper(table.PartnerName())), HeaderFace,
           {.Left = HeaderLeft, .Top = static_cast<double>(WellTop() + HeaderDown), .Width = HeaderWidth}, _HeaderInk);

    for (const MCButtonPlace& place : Buttons)
    {
        if (place.Stage != stage)
        {
            continue;
        }

        std::string_view word = place.Word;

        if (const MCTradeTable::MCLease lease = MCTradeTable::Lease();
            place.Button == MCButton::Lease && lease != MCTradeTable::MCLease::Lease)
        {
            word = lease == MCTradeTable::MCLease::Return ? ReturnWord : EndLeaseWord;
        }

        letter(word, ButtonFace, onPlate(place.Left, place.Top + ButtonWordTop, place.Width),
               _Pressed == place.Button                                        ? HeldInk
               : table.CanPress(place.Button) || table.NeedsRoom(place.Button) ? WordInk
                                                                               : OffInk);
    }

    return words;
}

void MCTradeClassic::PaintIcon(MCPainter& painter)
{
    if (!_Carry.has_value())
    {
        return;
    }

    constexpr int size = MCClassicTokens::Tile::IconSize;
    MCPainter icon = painter.Clipped(_Carry->IconX, _Carry->IconY, size, size).At(_Carry->IconX, _Carry->IconY);
    MCClassicInventory::PaintIcon(icon, _Carry->Held.Row);
    PaintIconEdge(icon, size, size);
}

void MCTradeClassic::PaintAll(MCPainter& painter) const
{
    PaintLook(painter);
    PaintPaneLook(painter);
    _Inventory.PaintAll(painter);
    // The page as it stands (a copy), then what else it can show: every player's things, ComStar's 'Mech, each face.
    MCTradeClassic scratch = *this;
    scratch._Carry.reset();
    scratch.ReadLists();
    scratch.PaintPane(painter);
    const auto row = [&painter](const MCRow& shown) { MCClassicInventory::PaintRow(painter, shown, 0, 1); };

    for (const MCCoopHoldings& holdings : MCTradeTable::Everyones())
    {
        std::ranges::for_each(holdings.Mechs().Mechs, [&row](const auto& mech) { row({.Mech = mech}); });
        std::ranges::for_each(holdings.MechWarriors().Warriors,
                              [&row](const auto& warrior) { row({.Warrior = warrior}); });
        std::ranges::for_each(holdings.Parts().Listed(), [&row](const auto& part) { row({.Part = part}); });
        std::ranges::for_each(holdings.Vehicles().Vehicles, [&row](const auto& vehicle) { row({.Vehicle = vehicle}); });
    }

    row({.Mech = Table().LeaseUnit()});

    for (const std::string_view art : {ButtonArt, ButtonHeldArt, ButtonOffArt})
    {
        PaintPlate(painter, 0, 0, ButtonPlate.Width, art, ButtonPlate);
    }

    for (const std::string_view art : {NameArt, NameHeldArt})
    {
        PaintPlate(painter, 0, 0, NamePlate.Width, art, NamePlate);
    }

    PaintPlate(painter, 0, 0, StripPlate.Width, StripArt, StripPlate);

    for (const auto& arts : {ArrowArt, ArrowHeldArt})
    {
        for (const std::string_view art : arts)
        {
            painter.Picture(0, 0, MCClassicTokens::Purchase::SpinWidth, MCClassicTokens::Purchase::SpinHeight, art);
        }
    }
}
