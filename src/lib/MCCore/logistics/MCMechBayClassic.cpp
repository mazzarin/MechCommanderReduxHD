#include "stdafx.h"
#include "logistics/MCMechBayClassic.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCLogisticsTabs.h"
#include "MCPort.h"
#include "gui/MCFontGlyphs.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "network/MCMultiPlayer.h"
#include "ui/MCRmlArt.h"

#include <algorithm>
#include <array>
#include <format>
#include <tuple>
#include <utility>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;
    using namespace MCClassicTokens::MechBay;

    using MCTab = MCClassicInventory::MCTab;
    using MCClassicParts::Done;
    using MCClassicParts::LeftButton;
    using MCClassicParts::MCZone;
    using MCClassicParts::MouseMove;
    using MCClassicParts::MousePress;
    using MCClassicParts::MouseRelease;
    using MCClassicParts::MouseWheel;
    using MCClassicParts::NowMs;
    using MCClassicParts::PlayPilotSpeech;
    using MCClassicParts::RightButton;
    using MCClassicTokens::Scroll::RepeatMs;
    using MCMenuSounds::PickedUpSound;
    using MCMenuSounds::PilotPickedSpeech;
    using MCMenuSounds::PilotSpeech;
    using MCMenuSounds::PlacedSound;
    using MCMenuSounds::RefusedSound;
    using MCMenuSounds::TabSound;

    /// <summary>
    /// The page's picture (lsrbk00), drawn as it is (on a wide stage its left column in bands, its right part on its own:
    /// MCClassicInventory::PaintPicture).
    /// </summary>
    constexpr std::string_view Background = MCClassicTokens::InventoryList::MechBayPicture;

    constexpr std::string_view UnitsBackground = "art:logart/lsrbk01";
    constexpr MCClassicParts::MCListPlace UnitsPlace{.Left = UnitsLeft,
                                                     .Top = UnitsTop,
                                                     .ContentWidth = UnitsContentWidth,
                                                     .RowWidth = UnitRowWidth,
                                                     .RowHeight = UnitRowHeight};

    /// <summary>The page's help ids by zone (the zones are the page's tokens).</summary>
    constexpr uint32_t PointsHelp = 0x1f;
    constexpr std::array<uint32_t, MCClassicInventory::Tabs> TabHelp = {0x29, 0x2a, 0x2b, 0x2c};
    static_assert(MCClassicTokens::MechBay::TabHover.size() == MCClassicInventory::Tabs);
    static_assert(MCClassicTokens::MechBay::TabClick.size() == MCClassicInventory::Tabs);
    /// <summary>The inventory's help by tab, on its rows and its pane alike.</summary>
    constexpr std::array<uint32_t, MCClassicInventory::Tabs> InventoryHelp = {0x31, 0x33, 0x32, 0x47};
    constexpr uint32_t UnitsColumnHelp = 0x2f;
    constexpr uint32_t UnitsHelp = 0x43;

    /// <summary>A 'Mech row's help by zone: the pilot's, then the rest in order.</summary>
    constexpr uint32_t NoPilotHelp = 0x35;
    constexpr uint32_t PilotHelp = 0x36;
    constexpr std::array<uint32_t, 10> RowHelpIds = {0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40};
    constexpr std::array<std::pair<MCZone, uint32_t>, 10> RowHelp = []
    {
        std::array<std::pair<MCZone, uint32_t>, 10> help{};

        for (size_t at = 0; at < help.size(); ++at)
        {
            help[at] = {MCClassicTokens::MechBay::RowHelpZones[at], RowHelpIds[at]};
        }

        return help;
    }();
    constexpr uint32_t VehicleHelp = 0x34;

    constexpr std::array<MCMechBay::MCKnob, 3> Knobs = {MCMechBay::MCKnob::Armor, MCMechBay::MCKnob::Internal,
                                                        MCMechBay::MCKnob::Engine};
    constexpr int ButtonsLeft = MCMechBay::KnobLeft;

    constexpr std::string_view PartPicture = "art:logart/lscicc{:02}";
    constexpr int MechLocations = 8;
    constexpr int VehicleLocations = 5;

    /// <summary>The messages: a part too heavy, the force full, REPAIR ALL short of points.</summary>
    constexpr uint32_t TooHeavyMessage = 99;
    constexpr uint32_t ForceFullMessage = 0x285;
    constexpr uint32_t ShortOfPointsMessage = 0x57;
    constexpr int StringBuffer = 0xfe;

    /// <summary>Port-only: how far the mouse moves with the button down before it drags: more than a click's hand shakes it.</summary>
    constexpr int DragFrom = 3;

    std::string GameString(uint32_t id)
    {
        return LoadGameString(id, StringBuffer);
    }

    bool Within(int value, std::pair<int, int> span)
    {
        return value >= span.first && value <= span.second;
    }

    MCOptionalRef<const MCLogMech> Picked(const std::shared_ptr<MCLogMech>& mech)
    {
        return mech != nullptr ? MCOptionalRef<const MCLogMech>(std::cref(*mech)) : std::nullopt;
    }
}

MCMechBayClassic::MCMechBayClassic(MCClassicHost& host) : _Host(host), _Inventory(host), _UnitScroll(UnitsHeight)
{
    _Inventory.SetGreyed([this](const MCClassicInventory::MCRow& row) { return Greyed(row); });
}

bool MCMechBayClassic::Greyed(const MCClassicInventory::MCRow& row) const
{
    // Release 12's 'MECH BAY greyed a part the picked 'Mech can't take, and a MechWarrior with no seat in it.
    const std::shared_ptr<MCLogMech> picked = SelectedMech();

    if (row.Part != nullptr)
    {
        const uint8_t masterID = row.Part->MasterID;
        return MCMechBay::WhyNotFit(masterID, MCMechBay::FittedTons(masterID), Picked(picked)) !=
               MCMechBay::MCFit::None;
    }

    return row.Warrior != nullptr && (picked == nullptr || picked->PilotIndex >= 0);
}

std::shared_ptr<MCLogMech> MCMechBayClassic::SelectedMech() const
{
    const std::shared_ptr<MCLogPart> picked = PickedUnit();
    return picked != nullptr && picked->PartType == MCClassicParts::MechPartType
               ? std::static_pointer_cast<MCLogMech>(picked)
               : nullptr;
}

void MCMechBayClassic::Select(const std::shared_ptr<MCLogPart>& unit)
{
    _Host.Open().Worked = unit;
    RefreshForPick();
}

void MCMechBayClassic::RefreshForPick()
{
    if (_Inventory.Tab() == MCTab::Pilots || _Inventory.Tab() == MCTab::Components)
    {
        _Inventory.SetUp(_Inventory.Tab(), false, true);
    }
}

MCMechBayClassic::MCRowState& MCMechBayClassic::RowOf(const std::shared_ptr<MCLogMech>& mech)
{
    return _Rows[mech];
}

void MCMechBayClassic::SetUp()
{
    _Waiting.reset();
    _Carry.reset();
    _Knob.reset();
    _ButtonHeld.reset();
    _Grabbed = MCGrab::None;
    _Inventory.SetUp(static_cast<MCTab>(_Host.Open().Kind), true, true);
    std::erase_if(_Rows, [](const auto& row) { return row.first.expired(); });

    KeepPickInForce();
}

bool MCMechBayClassic::InForce(const MCLogPart& unit)
{
    return std::ranges::any_of(Units(), [&unit](const MCUnit& held)
                               { return held.Mech.get() == &unit || held.Vehicle.get() == &unit; });
}

void MCMechBayClassic::KeepPickInForce()
{
    if (const std::shared_ptr<MCLogPart> picked = PickedUnit(); picked != nullptr && InForce(*picked))
    {
        return;
    }

    // None picked: the force's first 'Mech (none when the force has none).
    const std::vector<MCUnit> units = Units();
    Select(!units.empty() ? units.front().Mech : std::shared_ptr<MCLogMech>());
}

void MCMechBayClassic::OnHide()
{
    _Waiting.reset();
    // A column held is let go: its arrow drawn up again, its slider no longer following when the page comes back.
    _Knob.reset();
    _ButtonHeld.reset();
    _Grabbed = MCGrab::None;
    _Inventory.Scroll().Release(false);
    _UnitScroll.Release(false);

    for (auto& [mech, row] : _Rows)
    {
        row.List.Release(false);
    }

    ReturnCarry();
}

void MCMechBayClassic::ReturnCarry()
{
    if (!_Carry.has_value())
    {
        return;
    }

    // What was carried goes back where it came from.
    const MCCarry carry = std::move(*_Carry);
    _Carry.reset();
    _Inventory.Unlift();

    if (carry.Taken.has_value() && carry.Mech != nullptr)
    {
        MCPlanningActions::PutBack(*carry.Mech, *carry.Taken);
    }
    else if (carry.Inventory.has_value() && carry.Inventory->Part != nullptr)
    {
        MCPlanningActions::PutDownSpare(*carry.Inventory->Part, true);
        GlobalLog()->ReIndexInventory();
    }
    else if (carry.Inventory.has_value() && carry.Inventory->Warrior != nullptr && !carry.Right)
    {
        MCPlanningActions::Unassign(*carry.Inventory->Warrior);
    }
}

bool MCMechBayClassic::Back()
{
    if (!_Carry.has_value())
    {
        return false;
    }

    // The list whole again, where it was scrolled to, its box blank, as a drop back on it leaves it.
    ReturnCarry();
    _Inventory.SetUp(_Inventory.Tab(), false, true);
    PlayLogSound(PlacedSound);
    return true;
}

void MCMechBayClassic::Resume(std::optional<MCTab> tab)
{
    _Inventory.SetUp(tab.value_or(_Inventory.Tab()), tab.has_value(), true);
    std::erase_if(_Rows, [](const auto& row) { return row.first.expired(); });
    KeepPickInForce();
}

std::shared_ptr<MCLogPart> MCMechBayClassic::PickedUnit() const
{
    return _Host.Open().Worked.Get();
}

void MCMechBayClassic::ShowInventory(MCTab tab)
{
    _Inventory.SetUp(tab, true, true);
}

void MCMechBayClassic::ShowAsOn(MCTab tab)
{
    _Carry.reset();
    _Knob.reset();
    _ButtonHeld.reset();
    _Inventory.ShowTab(tab, true, true);
}

std::vector<MCMechBayClassic::MCUnit> MCMechBayClassic::Units()
{
    std::vector<MCUnit> units;
    const std::shared_ptr<MCLogistics> log = GlobalLog();

    if (log == nullptr)
    {
        return units;
    }

    for (const std::shared_ptr<MCLogMech>& mech : log->ForceMechList->Mechs)
    {
        units.push_back(MCUnit{.Mech = mech});
    }

    for (const std::shared_ptr<MCLogVehicle>& vehicle : log->ForceVehicleList->Vehicles)
    {
        units.push_back(MCUnit{.Vehicle = vehicle});
    }

    return units;
}

std::optional<MCMechBayClassic::MCUnit> MCMechBayClassic::UnitAt(int x, int y, bool press, int& top) const
{
    const std::vector<MCUnit> units = Units();
    const std::optional<size_t> at =
        MCClassicParts::ListRowAt(UnitsPlace, _UnitScroll, units.size(), PaneX(x), y, press, top);
    return at.has_value() ? std::optional<MCUnit>(units[*at]) : std::nullopt;
}

bool MCMechBayClassic::OverUnits(int x, int y) const
{
    const int paneX = PaneX(x);
    return UnitsLeft < paneX && paneX < UnitsLeft + UnitsContentWidth && UnitsTop < y &&
           y < UnitsTop + UnitsPaneHeight();
}

int MCMechBayClassic::PaneX(int x) const
{
    return x - _Host.LeftExtra();
}

int MCMechBayClassic::UnitsPaneHeight() const
{
    return UnitsHeight - _Host.PaneCut();
}

bool MCMechBayClassic::HoldsPane() const
{
    return _Knob.has_value() || _Grabbed == MCGrab::Units || _Grabbed == MCGrab::List;
}

std::shared_ptr<MCLogMech> MCMechBayClassic::PickedMechAt(int y) const
{
    // Release 12's drops counted the row from the pane's top: it had to be a 'Mech's, and the picked one.
    const std::vector<MCUnit> units = Units();
    const int index = (y - UnitsTop + _UnitScroll.Offset()) / UnitRowHeight;

    if (index < 0 || static_cast<size_t>(index) >= units.size())
    {
        return nullptr;
    }

    const std::shared_ptr<MCLogMech>& mech = units[static_cast<size_t>(index)].Mech;
    return mech != nullptr && mech == SelectedMech() ? mech : nullptr;
}

bool MCMechBayClassic::ForceFullWithOneMore()
{
    return Units().size() + 1 > static_cast<size_t>(MCMechBay::ForceUnits);
}

// The mouse

void MCMechBayClassic::Mouse(int kind, int x, int y, int button)
{
    _MouseY = y;

    // Port fix (Redux HD): a co-op guest's lists replaced since the last frame: caught up with before the press, not in
    // the frame after it, which let go of what it had just taken hold of.
    if (kind == MousePress && !Holds())
    {
        CatchUp();
    }

    // A row's button is drawn up again as the mouse button that pressed it comes up (1998's HandleDrop, DrawButtons).
    if (kind == MouseRelease && _ButtonHeld.has_value() && button == _ButtonHeld->MouseButton)
    {
        _ButtonHeld.reset();
    }

    if (_Waiting.has_value())
    {
        WaitingMouse(kind, x, y);
    }

    // What holds the mouse first: a carry, a knob, a scroll column held.
    if (_Carry.has_value())
    {
        CarryMouse(kind, x, y, button);
        return;
    }

    if (_Knob.has_value())
    {
        KnobMouse(kind, x, y, button);
        return;
    }

    if (_Grabbed != MCGrab::None)
    {
        GrabbedMouse(kind, x, y);
        return;
    }

    const int paneX = PaneX(x);
    const bool inUnits = InUnits(x, y);

    if (kind == MouseWheel)
    {
        if (const int list = PaneAt(x, y); list != static_cast<int>(MCGrab::None))
        {
            ScrollOf(list).Wheel(button);
        }

        return;
    }

    if (_Inventory.InPane(x, y))
    {
        InventoryMouse(kind, x, y, button);
        return;
    }

    const bool leftPress = kind == MousePress && button == LeftButton;

    // Release 12's list (MCScrollPane) passed the mouse only to the row under it, its slider column to none: over
    // the list, the help stays but for a row's own.
    if (inUnits && paneX >= UnitsLeft + UnitsContentWidth)
    {
        if (leftPress && _UnitScroll.ContentHeight() > 0)
        {
            _Grabbed = MCGrab::Units;
            _UnitScroll.Press(y - UnitsTop);
            _RepeatAt = NowMs() + RepeatMs;
        }

        return;
    }

    if (int top = 0; inUnits)
    {
        if (const std::optional<MCUnit> unit = UnitAt(x, y, leftPress, top); unit.has_value())
        {
            if (unit->Mech != nullptr)
            {
                MechRowMouse(kind, x, y, button, unit->Mech, top);
            }
            else
            {
                VehicleRowMouse(kind, x, y, button, unit->Vehicle);
            }
        }

        return;
    }

    ScreenHover(x, y);

    if (leftPress)
    {
        ScreenClick(x, y);
    }
}

void MCMechBayClassic::WaitingMouse(int kind, int x, int y)
{
    const auto [pressedX, pressedY] = *_Waiting;

    if (kind == MouseMove && std::max(std::abs(x - pressedX), std::abs(y - pressedY)) < DragFrom)
    {
        return;
    }

    _Waiting.reset();

    if (kind != MouseMove)
    {
        return;
    }

    // Pressed again where it was, while that is still the row it picked (a co-op seat's rows can change under it).
    int top = 0;
    const std::optional<MCUnit> unit = UnitAt(pressedX, pressedY, true, top);
    const std::shared_ptr<MCLogPart> picked = PickedUnit();

    if (unit.has_value() && picked != nullptr && (unit->Mech == picked || unit->Vehicle == picked))
    {
        Mouse(MousePress, pressedX, pressedY, LeftButton);
    }
}

void MCMechBayClassic::GrabbedMouse(int kind, int x, int y)
{
    const std::shared_ptr<MCLogMech> listed = _GrabbedList.lock();

    if (_Grabbed == MCGrab::List && listed == nullptr)
    {
        _Grabbed = MCGrab::None;
        return;
    }

    MCClassicParts::MCScroll& scroll = _Grabbed == MCGrab::Inventory ? _Inventory.Scroll()
                                       : _Grabbed == MCGrab::Units   ? _UnitScroll
                                                                     : RowOf(listed).List;
    const int top = GrabbedTop();
    const int right = _Grabbed == MCGrab::Inventory ? _Inventory.PaneRight()
                      : _Grabbed == MCGrab::Units   ? UnitsLeft + UnitsWidth + _Host.LeftExtra()
                                                    : ListRight + _Host.LeftExtra();

    if (kind == MouseMove)
    {
        scroll.Drag(y - top);
    }
    else if (kind == MouseRelease)
    {
        // Release 12's column took a release from a pixel left of it.
        scroll.Release(x >= right - MCClassicTokens::Scroll::SliderWidth - 1);
        _Grabbed = MCGrab::None;
    }
}

int MCMechBayClassic::GrabbedTop() const
{
    return _Grabbed == MCGrab::Inventory ? MCClassicTokens::InventoryList::Top
           : _Grabbed == MCGrab::Units   ? UnitsTop
                                         : _GrabbedTop + MCClassicTokens::UnitRow::RowListTop;
}

int MCMechBayClassic::PaneAt(int x, int y)
{
    if (_Inventory.InPane(x, y))
    {
        return static_cast<int>(MCGrab::Inventory);
    }

    if (!InUnits(x, y))
    {
        return static_cast<int>(MCGrab::None);
    }

    // Over a 'Mech row's weapon list its list turns (release 12's MCMechRepairBlock::MouseWheel), else the force's.
    const std::vector<MCUnit> units = Units();
    const int paneX = PaneX(x);
    int top = 0;
    const std::optional<size_t> at =
        MCClassicParts::ListRowAt(UnitsPlace, _UnitScroll, units.size(), paneX, y, false, top);
    const int listTop = top + MCClassicTokens::UnitRow::RowListTop;

    if (at.has_value() && units[*at].Mech != nullptr && paneX >= ListLeft && paneX < ListRight && y >= listTop &&
        y < listTop + MCClassicTokens::UnitRow::RowListHeight && RowOf(units[*at].Mech).List.Scrolls())
    {
        return static_cast<int>(MCGrab::List) + static_cast<int>(*at);
    }

    return static_cast<int>(MCGrab::Units);
}

bool MCMechBayClassic::InUnits(int x, int y) const
{
    const int paneX = PaneX(x);
    return paneX >= UnitsLeft && paneX < UnitsLeft + UnitsWidth && y >= UnitsTop && y < UnitsTop + UnitsPaneHeight();
}

bool MCMechBayClassic::OnWeaponsColumn(int paneX, int y, int top)
{
    const int listTop = top + MCClassicTokens::UnitRow::RowListTop;
    return paneX >= ListRight - MCClassicTokens::Scroll::SliderWidth && paneX <= ListRight && y >= listTop &&
           y <= listTop + MCClassicTokens::UnitRow::RowListHeight;
}

bool MCMechBayClassic::OnWeaponsList(int paneX, int y, int top)
{
    const int listTop = top + MCClassicTokens::UnitRow::RowListTop;
    return paneX > ListLeft && paneX < ListContentRight && y > listTop &&
           y < listTop + MCClassicTokens::UnitRow::RowListHeight;
}

std::optional<MCRmlScreen::MCDrawnList> MCMechBayClassic::ListAt(int x, int y)
{
    const int list = PaneAt(x, y);
    const int paneX = PaneX(x);
    const std::vector<MCUnit> units = Units();
    int top = 0;

    // A weapon list's column takes a press a pixel further than the wheel turns its list: the list's there too.
    if (const std::optional<size_t> at =
            list == static_cast<int>(MCGrab::Units)
                ? MCClassicParts::ListRowAt(UnitsPlace, _UnitScroll, units.size(), paneX, y, false, top)
                : std::nullopt;
        at.has_value() && units[*at].Mech != nullptr && OnWeaponsColumn(paneX, y, top) &&
        RowOf(units[*at].Mech).List.Scrolls())
    {
        return MCRmlScreen::MCDrawnList{.Which = static_cast<int>(MCGrab::List) + static_cast<int>(*at),
                                        .OnColumn = true};
    }

    if (list == static_cast<int>(MCGrab::None) || !ScrollOf(list).Scrolls())
    {
        return std::nullopt;
    }

    const bool onColumn = list == static_cast<int>(MCGrab::Inventory) ? _Inventory.OnColumn(x)
                          : list == static_cast<int>(MCGrab::Units)
                              ? paneX >= UnitsLeft + UnitsContentWidth
                              : paneX >= ListRight - MCClassicTokens::Scroll::SliderWidth;
    return MCRmlScreen::MCDrawnList{.Which = list, .OnColumn = onColumn};
}

MCClassicParts::MCScroll& MCMechBayClassic::ScrollOf(int list)
{
    if (list == static_cast<int>(MCGrab::Inventory))
    {
        return _Inventory.Scroll();
    }

    // A weapon list's 'Mech can have left the force since (a sale, another player's): the force's then.
    const std::vector<MCUnit> units = Units();
    const int row = list - static_cast<int>(MCGrab::List);
    return row >= 0 && row < static_cast<int>(units.size()) && units[static_cast<size_t>(row)].Mech != nullptr
               ? RowOf(units[static_cast<size_t>(row)].Mech).List
               : _UnitScroll;
}

bool MCMechBayClassic::OnTheRight(int list)
{
    return list != static_cast<int>(MCGrab::Inventory);
}

void MCMechBayClassic::ScreenHover(int x, int y)
{
    // Release 12's screen: INVENTORY INFORMATION blank, the bar's lights off, then the help of what's pointed at.
    _Inventory.Blank();

    // The bar's zones reach one pixel further than the shared bar's (PURCHASING's). On a wide stage the left column's
    // zones are wider, the rest 1998's moved right (RP's in the bar's row to the stage's right end).
    const int extra = _Host.LeftExtra();
    const int paneX = PaneX(x);
    const int pointsX = y < MCClassicTokens::Screen::PaneTop ? x - _Host.Extra() : paneX;

    if (_Host.BarHover(BarReach.Widened(extra).Holds(x, y) ? std::min(x, BarRight - 1 + extra) : x, y))
    {
        return;
    }

    if (PointsReach.Holds(pointsX, y))
    {
        _Host.ShowHelp(PointsHelp);
        return;
    }

    for (size_t tab = 0; tab < TabHover.size(); ++tab)
    {
        if (TabHover[tab].Holds(paneX, y))
        {
            _Host.ShowHelp(TabHelp[tab]);
            return;
        }
    }

    if (MCClassicTokens::InventoryList::Hover.Widened(extra).Holds(x, y))
    {
        _Host.ShowHelp(InventoryHelp[static_cast<size_t>(_Inventory.Tab())]);
    }
    else if (UnitsColumnHover.Holds(paneX, y))
    {
        _Host.ShowHelp(UnitsColumnHelp);
    }
    else if (UnitsHover.Holds(paneX, y))
    {
        _Host.ShowHelp(UnitsHelp);
    }
    else
    {
        _Host.ShowHelp(std::nullopt);
    }
}

void MCMechBayClassic::ScreenClick(int x, int y)
{
    if (!BriefingGap.Widened(_Host.LeftExtra()).Holds(x, y) && _Host.BarClick(x, y))
    {
        return;
    }

    for (size_t tab = 0; tab < TabClick.size(); ++tab)
    {
        if (TabClick[tab].Holds(PaneX(x), y))
        {
            PlayLogSound(TabSound);
            _Inventory.SetUp(static_cast<MCTab>(tab), true, true);
        }
    }
}

void MCMechBayClassic::InventoryMouse(int kind, int x, int y, int button)
{
    if (kind == MousePress && button == LeftButton && _Inventory.OnColumn(x))
    {
        if (_Inventory.Scroll().ContentHeight() > 0)
        {
            _Grabbed = MCGrab::Inventory;
            _Inventory.Scroll().Press(y - MCClassicTokens::InventoryList::Top);
            _RepeatAt = NowMs() + RepeatMs;
        }

        return;
    }

    const std::optional<MCClassicInventory::MCRow> row =
        _Inventory.RowAt(x, y, kind == MousePress && button == LeftButton);

    // Release 12's list (MCScrollPane) passed the mouse only to the row under it: elsewhere the help stays.
    if (!row.has_value())
    {
        return;
    }

    // The row pointed at: its details, its help; a press picks it up (the left button drags, the right carries).
    _Inventory.ShowDetails(*row);

    if (kind == MouseMove)
    {
        _Host.ShowHelp(InventoryHelp[static_cast<size_t>(_Inventory.Tab())]);
        return;
    }

    if (kind != MousePress || (button != LeftButton && button != RightButton) || Greyed(*row))
    {
        return;
    }

    const bool right = button == RightButton;
    const auto [iconX, iconY] = _Host.IconAt(IconFromMouse);
    _Carry = MCCarry{.Inventory = row, .Right = right, .IconX = iconX, .IconY = iconY};

    if (row->Part != nullptr)
    {
        // A copy comes off the row: dragged, a row of none goes; carried, it shows none till the drop.
        PlayLogSound(PickedUpSound);

        if (MCPlanningActions::PickUpSpare(row->Part) == 0 && !right)
        {
            GlobalLog()->ReIndexInventory();
            _Inventory.SetUp(MCTab::Components, false, false);
        }

        return;
    }

    if (row->Warrior != nullptr)
    {
        PlayPilotSpeech(row->Warrior->PilotAudio, PilotPickedSpeech);

        // Dragged, the MechWarrior is assigned (release 12's): it leaves the list.
        if (!right)
        {
            if (!Done(MCPlanningActions::Assign(*row->Warrior)))
            {
                return;
            }

            _Inventory.SetUp(MCTab::Pilots, false, false);
        }

        return;
    }

    // Dragged, a unit leaves the list (release 12 took it into the force while it was dragged).
    PlayLogSound(PickedUpSound);

    if (!right)
    {
        _Inventory.Lift(*row);
    }
}

void MCMechBayClassic::MechRowHover(int kind, int x, int y, const std::shared_ptr<MCLogMech>& mech, int top, bool help)
{
    // The row's own point: 1998's, the pane moved right on a wide stage.
    const int paneX = PaneX(x);
    const int localX = paneX - UnitsLeft;
    const int localY = y - top;

    if (help)
    {
        std::optional<uint32_t> line;

        if (PilotHover.Holds(localX, localY))
        {
            line = mech->PilotIndex < 0 ? NoPilotHelp : PilotHelp;
        }
        else
        {
            for (const auto& [zone, id] : RowHelp)
            {
                if (zone.Holds(localX, localY))
                {
                    line = id;
                    break;
                }
            }
        }

        _Host.ShowHelp(line);
    }

    if (kind != MouseMove)
    {
        return;
    }

    const int listTop = top + MCClassicTokens::UnitRow::RowListTop;

    if (paneX > ListLeft)
    {
        // Over the weapon list: the copy's details.
        if (paneX < ListContentRight && y > listTop && y < listTop + MCClassicTokens::UnitRow::RowListHeight)
        {
            const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(*mech);
            const int line = (y - listTop + RowOf(mech).List.Offset()) /
                             (GreenFont->Height() + MCClassicTokens::UnitRow::ListLineGap);

            if (const std::optional<MCClassicParts::MCListedCopy> copy = MCClassicParts::CopyAtLine(*mech, lists, line);
                copy.has_value())
            {
                mech->Inventory->LoadDescription(0, *copy->Item);
                _Inventory.ShowRepairItem(copy->Item);
            }
        }

        return;
    }

    if (paneX < ListLeft)
    {
        // Over the 'Mech: its details.
        _Inventory.ShowRepairMech(mech);
    }
}

void MCMechBayClassic::MechRowMouse(int kind, int x, int y, int button, const std::shared_ptr<MCLogMech>& mech, int top)
{
    MechRowHover(kind, x, y, mech, top, true);

    if (kind != MousePress || (button != LeftButton && button != RightButton))
    {
        return;
    }

    const bool right = button == RightButton;
    const bool first = SelectedMech() != mech;

    if (first)
    {
        Select(mech);

        // Release 12's first press only picked the row, and the right button's does. Port-only (Redux HD; the user's,
        // 23 Dec): the left's then acts as on the row picked, below.
        if (right)
        {
            return;
        }
    }

    // The row's own point (1998's, the pane moved right on a wide stage); the icons keep the stage's.
    const int paneX = PaneX(x);
    const int localX = paneX - UnitsLeft;
    const int localY = y - top;
    const int listTop = top + MCClassicTokens::UnitRow::RowListTop;

    if (OnWeaponsColumn(paneX, y, top))
    {
        // The weapon list's column.
        MCRowState& row = RowOf(mech);

        if (!right && row.List.ContentHeight() > 0)
        {
            _Grabbed = MCGrab::List;
            _GrabbedList = mech;
            _GrabbedTop = top;
            row.List.Press(y - listTop);
            _RepeatAt = NowMs() + RepeatMs;
        }

        return;
    }

    // What a drag takes along waits for one: a click alone picks the row.
    const bool onList = OnWeaponsList(paneX, y, top);

    if (first && (onList || localX < WholeMechRight))
    {
        _Waiting = {x, y};
        return;
    }

    if (onList)
    {
        // A copy off the weapon list: taken out of the 'Mech, the inventory on its components.
        const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(*mech);
        const int line =
            (y - listTop + RowOf(mech).List.Offset()) / (GreenFont->Height() + MCClassicTokens::UnitRow::ListLineGap);
        const std::optional<MCClassicParts::MCListedCopy> copy = MCClassicParts::CopyAtLine(*mech, lists, line);

        if (!copy.has_value())
        {
            PlayLogSound(RefusedSound);
            return;
        }

        PlayLogSound(PickedUpSound);
        mech->Inventory->LoadDescription(0, *copy->Item);
        _Inventory.ShowRepairItem(copy->Item);
        const MCPlanningActions::MCActed<std::optional<MCMechBay::MCTaken>> takenOut =
            MCPlanningActions::TakeOut(*mech, *copy->Item, copy->ItemNum);

        if (!Done(takenOut) || !takenOut->has_value())
        {
            return;
        }

        const std::optional<MCMechBay::MCTaken>& taken = *takenOut;

        const auto [iconX, iconY] = _Host.IconAt(RowPickupFromMouse);
        _Carry =
            MCCarry{.Mech = mech, .Taken = taken, .Part = copy->Item, .Right = right, .IconX = iconX, .IconY = iconY};
        _Inventory.SetUp(MCTab::Components, false, false);
        return;
    }

    if (localX > 0 && localX < PilotPressRight && localY > PilotPressTop && localY < PilotPressBottom &&
        mech->PilotIndex >= 0)
    {
        // The MechWarrior off the 'Mech: their panel left blank under the icon.
        if (const std::shared_ptr<MCLogWarrior> pilot = MCClassicParts::PilotOf(*mech); pilot != nullptr)
        {
            PlayPilotSpeech(pilot->PilotAudio, PilotPickedSpeech);
        }

        const auto [iconX, iconY] = _Host.IconAt(IconFromMouse);
        _Carry = MCCarry{.Mech = mech, .Pilot = true, .Right = right, .IconX = iconX, .IconY = iconY};
        return;
    }

    if (localX < WholeMechRight)
    {
        PlayLogSound(PickedUpSound);
        const auto [iconX, iconY] = _Host.IconAt(RowPickupFromMouse);
        _Carry = MCCarry{.Mech = mech, .Right = right, .IconX = iconX, .IconY = iconY};
        return;
    }

    // A match's force is outfitted as it was bought; a co-op campaign's is repaired as single player's.
    if (!MCPlanningActions::Repairs())
    {
        return;
    }

    for (size_t knob = 0; knob < Knobs.size(); ++knob)
    {
        const int at = MCMechBay::KnobAt(*mech, Knobs[knob]);

        if (localX >= at - KnobReachLeft && localX <= at + KnobReachRight && Within(localY, KnobRows[knob]))
        {
            PlayLogSound(PickedUpSound);
            _Knob = MCKnobHold{
                .Mech = mech, .Knob = Knobs[knob], .Knobs = MCMechBay::KnobsOf(*mech), .Right = right, .Top = top};
            return;
        }
    }

    if (localX < ButtonsLeft || localX > ButtonsRight)
    {
        return;
    }

    if (Within(localY, RepairRows) && MCMechBay::StructureDamaged(*mech))
    {
        _ButtonHeld =
            MCButtonHeld{.Mech = mech, .Button = MCClassicParts::MCRepairButton::Repair, .MouseButton = button};
        RepairAll(mech);
    }
    else if (Within(localY, RefitRows) && MCMechBay::ItemsDamaged(*mech))
    {
        _ButtonHeld =
            MCButtonHeld{.Mech = mech, .Button = MCClassicParts::MCRepairButton::Refit, .MouseButton = button};
        RefitAll(mech);
    }
}

void MCMechBayClassic::VehicleRowMouse(int kind, int x, int y, int button, const std::shared_ptr<MCLogVehicle>& vehicle)
{
    if (kind == MouseMove)
    {
        _Host.ShowHelp(VehicleHelp);
        return;
    }

    if (kind != MousePress || (button != LeftButton && button != RightButton))
    {
        return;
    }

    if (PickedUnit() != vehicle)
    {
        Select(vehicle);

        // The left button's then waits for a drag, as a 'Mech's.
        if (button == LeftButton)
        {
            _Waiting = {x, y};
        }

        return;
    }

    // Release 12's OnRow: the block's box, its right and bottom edges in.
    int top = 0;

    if (!UnitAt(x, y, false, top).has_value())
    {
        PlayLogSound(RefusedSound);
        return;
    }

    PlayLogSound(PickedUpSound);
    const auto [iconX, iconY] = _Host.IconAt(IconFromMouse);
    _Carry = MCCarry{.Vehicle = vehicle, .Right = button == RightButton, .IconX = iconX, .IconY = iconY};
}

void MCMechBayClassic::KnobMouse(int kind, int x, int y, int button)
{
    const std::shared_ptr<MCLogMech> mech = _Knob->Mech.lock();

    if (mech == nullptr)
    {
        _Knob.reset();
        return;
    }

    if (kind == MouseRelease && button == (_Knob->Right ? RightButton : LeftButton))
    {
        _Knob.reset();
        return;
    }

    if (kind != MouseMove)
    {
        return;
    }

    // Release 12's row took every move while the knob was held: its help and box first, then the knob's repair.
    MechRowHover(kind, x, y, mech, _Knob->Top, true);
    static_cast<void>(MCPlanningActions::MoveKnob(*mech, _Knob->Knobs, _Knob->Knob, PaneX(x) - UnitsLeft));
}

void MCMechBayClassic::RepairAll(const std::shared_ptr<MCLogMech>& mech)
{
    PlayLogSound(PickedUpSound);

    if (const MCPlanningActions::MCActed<bool> shortOfPoints = MCPlanningActions::RepairAll(*mech);
        Done(shortOfPoints) && *shortOfPoints)
    {
        // The message takes the button's release.
        _ButtonHeld.reset();
        _Host.ShowMessage(GameString(ShortOfPointsMessage));
        PlayLogSound(RefusedSound);
    }
}

void MCMechBayClassic::RefitAll(const std::shared_ptr<MCLogMech>& mech)
{
    PlayLogSound(PickedUpSound);
    const MCPlanningActions::MCRefitMechs mechs{mech};

    // Port-only (Redux HD; the user's, 23 Dec): what the spares don't mend and the store can is offered at its price, as
    // MODERN's REFIT ALL offers it, in release 12's box: nothing changes before its OK. With nothing of it in the store, or
    // the points short, release 12's own question, below.
    if (const MCMechBay::MCRefitPlan plan = MCMechBay::PlanRefit(mechs);
        plan.Cost > 0 && MCMechBay::RefitAsks(plan) == MCMechBay::MCRefitAsk::Buy)
    {
        // The box takes the button's release. (It and the page live and go together, as the question below.)
        _ButtonHeld.reset();
        _Host.Ask(
            MCFontGlyphs::TextOf(MCLogisticsTabs::RefitQuestion(plan, false)),
            [answer = MCPlanningActions::RefitAnswer(
                 mechs, plan, false, [this](const MCPlanningActions::MCRefitMechs& again) { RefitAll(again.front()); },
                 [this](const MCPlanningActions::MCActed<void>& refitted)
                 {
                     if (Done(refitted))
                     {
                         _Inventory.SetUp(MCTab::Components, false, true);
                     }
                 })] { answer(true); });
        return;
    }

    std::vector<std::shared_ptr<MCLogInventoryItem>> used;
    MCPlanningActions::MCActed<std::string> refit = MCPlanningActions::Refit(*mech, used);

    if (!Done(refit))
    {
        return;
    }

    std::string missing = std::move(*refit);

    if (missing.empty())
    {
        _Inventory.SetUp(MCTab::Components, false, true);
        return;
    }

    // The parts with no spare: the question whether they come off (which takes the button's release).
    _ButtonHeld.reset();
    PlayLogSound(RefusedSound);
    // The page and its host's question live and go together (MCCampaignClassic holds both).
    _Host.ShowRefit(std::move(missing),
                    [this, weak = std::weak_ptr<MCLogMech>(mech)]
                    {
                        if (const std::shared_ptr<MCLogMech> stripped = weak.lock(); stripped != nullptr)
                        {
                            // Release 12's StripUnrepaired, then its SetUpCompInv(false, true). Its picture for the
                            // box stays as it was (release 12's DragPort wasn't made again).
                            if (Done(MCPlanningActions::StripUnrepaired(*stripped)))
                            {
                                _Inventory.SetUp(MCTab::Components, false, true);
                            }
                        }
                    });
}

// What's carried

void MCMechBayClassic::CarryMouse(int kind, int x, int y, int button)
{
    MCCarry& carry = *_Carry;

    if (kind == MouseMove)
    {
        // A left drag's icon follows the mouse; a force row carrying shows its help and box as the mouse moves over it.
        if (!carry.Right)
        {
            std::tie(carry.IconX, carry.IconY) = _Host.IconAt(IconFromMouse);
        }

        if (carry.Vehicle != nullptr)
        {
            _Host.ShowHelp(VehicleHelp);
        }
        else if (carry.Mech != nullptr)
        {
            MechRowHover(kind, x, y, carry.Mech, RowTopOf(carry.Mech), carry.Right);
        }

        return;
    }

    // The button that picked it up puts it down.
    if (kind != MouseRelease || button != (carry.Right ? RightButton : LeftButton))
    {
        return;
    }

    const MCCarry dropped = std::move(carry);
    _Carry.reset();
    _Inventory.Unlift();

    if (dropped.Inventory.has_value())
    {
        DropSpare(dropped, x, y);
    }
    else
    {
        DropFromRow(dropped, x, y);
    }
}

int MCMechBayClassic::RowTopOf(const std::shared_ptr<MCLogMech>& mech) const
{
    const std::vector<MCUnit> units = Units();
    const auto found = std::ranges::find(units, mech, &MCUnit::Mech);
    const auto row = static_cast<int>(found - units.begin());
    return UnitsTop + row * UnitRowHeight - _UnitScroll.Offset();
}

void MCMechBayClassic::DropFromRow(const MCCarry& carry, int x, int y)
{
    // Release 12's HandleDrop: a carry's put-down lands on the inventory wherever it is.
    const bool onInventory = carry.Right || _Inventory.OverInside(x, y);

    if (carry.Vehicle != nullptr)
    {
        PlayLogSound(PlacedSound);

        if (onInventory && Done(MCPlanningActions::LeaveForce(*carry.Vehicle)))
        {
            if (PickedUnit() == carry.Vehicle)
            {
                _Host.Open().Worked = {};
            }

            _Inventory.SetUp(MCTab::Vehicles, true, true);
        }

        return;
    }

    const std::shared_ptr<MCLogMech>& mech = carry.Mech;

    if (carry.Taken.has_value())
    {
        // A copy off the weapon list: to the spares (a damaged one thrown away), else back into its 'Mech.
        _Inventory.Blank();
        PlayLogSound(PlacedSound);

        if (onInventory)
        {
            std::shared_ptr<MCLogInventoryItem> spare;

            if (!Done(MCPlanningActions::OutOfDrop(*mech)))
            {
                MCPlanningActions::PutBack(*mech, *carry.Taken);
                return;
            }

            if (const MCPlanningActions::MCActed<MCMechBay::MCSpareRow> row =
                    MCPlanningActions::ToSpares(*carry.Taken, spare);
                Done(row) && *row == MCMechBay::MCSpareRow::Listed)
            {
                _Inventory.SetUp(MCTab::Components, false, true);
            }

            return;
        }

        MCPlanningActions::PutBack(*mech, *carry.Taken);
        _Inventory.SetUp(MCTab::Components, false, true);
        return;
    }

    if (carry.Pilot)
    {
        // The MechWarrior onto the inventory leaves the 'Mech; anywhere else they stay.
        if (onInventory)
        {
            const MCPlanningActions::MCActed<std::shared_ptr<MCLogWarrior>> out = MCPlanningActions::PilotOut(*mech);

            if (!Done(out))
            {
                return;
            }

            if (const std::shared_ptr<MCLogWarrior>& pilot = *out; pilot != nullptr)
            {
                _Inventory.SetUp(MCTab::Pilots, true, true);
                PlayPilotSpeech(pilot->PilotAudio, PilotSpeech);
                return;
            }
        }

        PlayLogSound(RefusedSound);
        return;
    }

    // The whole 'Mech onto the inventory leaves the force (nothing picked then).
    if (!onInventory)
    {
        PlayLogSound(RefusedSound);
        return;
    }

    Select(std::shared_ptr<MCLogMech>());
    PlayLogSound(PlacedSound);

    if (const MCPlanningActions::MCActed<bool> left = MCPlanningActions::LeaveForce(*mech); Done(left) && *left)
    {
        _Inventory.SetUp(MCTab::Pilots, true, true);
    }

    _Inventory.SetUp(MCTab::Mechs, true, true);
}

void MCMechBayClassic::DropSpare(const MCCarry& carry, int x, int y)
{
    const MCClassicInventory::MCRow& row = *carry.Inventory;
    const bool overInventory = _Inventory.OverInside(x, y);
    const std::shared_ptr<MCLogMech> picked = SelectedMech();

    if (row.Part != nullptr)
    {
        DropPart(*row.Part, carry.Right, x, y, overInventory);
        return;
    }

    if (row.Warrior != nullptr)
    {
        MCLogWarrior& warrior = *row.Warrior;
        std::shared_ptr<MCLogMech> target = picked;

        if (!carry.Right)
        {
            _Inventory.Blank(MCTab::Pilots);
            target = OverUnits(x, y) ? PickedMechAt(y) : nullptr;
        }
        else
        {
            if (!Done(MCPlanningActions::Assign(warrior)))
            {
                return;
            }

            _Inventory.SetUp(MCTab::Pilots, false, true);
        }

        if (target != nullptr)
        {
            // Aboard the picked 'Mech.
            if (!Done(MCPlanningActions::Board(warrior, *target, target->SlotIndex)))
            {
                MCPlanningActions::Unassign(warrior);
                _Inventory.SetUp(MCTab::Pilots, false, true);
                return;
            }

            _Inventory.SetUp(MCTab::Pilots, false, true);
            PlayPilotSpeech(warrior.PilotAudio, PilotSpeech);
            return;
        }

        MCPlanningActions::Unassign(warrior);
        _Inventory.SetUp(MCTab::Pilots, false, true);
        PlayLogSound(overInventory ? PlacedSound : RefusedSound);
        return;
    }

    // A spare unit: into the force at its head, picked.
    const MCTab tab = row.Mech != nullptr ? MCTab::Mechs : MCTab::Vehicles;

    if (carry.Right)
    {
        if (row.Mech != nullptr)
        {
            PlayLogSound(PlacedSound);
        }

        _Inventory.SetUp(tab, false, true);
        JoinForce(row, row.Vehicle != nullptr);
        return;
    }

    // Release 12's vehicle drag met a full force wherever it was dropped.
    if (row.Vehicle != nullptr && ForceFullWithOneMore())
    {
        RefuseJoin(tab);
        return;
    }

    _Inventory.Blank(tab);

    if (OverUnits(x, y))
    {
        if (JoinForce(row, true) && row.Mech != nullptr)
        {
            PlayLogSound(PlacedSound);
        }

        return;
    }

    PlayLogSound(overInventory ? PlacedSound : RefusedSound);
    _Inventory.SetUp(tab, false, true);
}

void MCMechBayClassic::DropPart(MCLogInventoryItem& part, bool right, int x, int y, bool overInventory)
{
    // A copy that didn't go in: the sound, then back on its row. (Release 12 lost a carried one: OB-079, not kept.)
    const auto giveBack = [this, &part](uint32_t sound)
    {
        PlayLogSound(sound);

        if (MCPlanningActions::PutDownSpare(part, true) <= 1)
        {
            GlobalLog()->ReIndexInventory();
            _Inventory.SetUp(MCTab::Components, false, true);
        }
    };

    std::shared_ptr<MCLogMech> target = SelectedMech();

    if (!right)
    {
        _Inventory.Blank(MCTab::Components);

        if (!OverUnits(x, y))
        {
            giveBack(overInventory ? PlacedSound : RefusedSound);
            return;
        }

        target = PickedMechAt(y);
    }
    else
    {
        GlobalLog()->ReIndexInventory();
        _Inventory.SetUp(MCTab::Components, false, true);
    }

    if (target == nullptr)
    {
        giveBack(RefusedSound);
        return;
    }

    const MCPlanningActions::MCActed<bool> fitted = MCPlanningActions::Fit(*target, part.MasterID);

    // Not sent (a co-op guest's): the part back on its row, refused.
    if (!fitted.has_value())
    {
        giveBack(RefusedSound);
        return;
    }

    if (!*fitted)
    {
        _Host.ShowMessage(GameString(TooHeavyMessage));
        giveBack(RefusedSound);
        return;
    }

    MCPlanningActions::PutDownSpare(part, false);
    PlayLogSound(PlacedSound);
    Select(target);
}

bool MCMechBayClassic::JoinForce(const MCClassicInventory::MCRow& row, bool placedSound)
{
    const MCTab tab = row.Mech != nullptr ? MCTab::Mechs : MCTab::Vehicles;
    const MCPlanningActions::MCActed<bool> joined =
        row.Mech != nullptr ? MCPlanningActions::JoinForce(*row.Mech) : MCPlanningActions::JoinForce(*row.Vehicle);

    if (!Done(joined))
    {
        return false;
    }

    if (!*joined)
    {
        RefuseJoin(tab);
        return false;
    }

    if (row.Vehicle != nullptr)
    {
        if (placedSound)
        {
            PlayLogSound(PlacedSound);
        }

        _Inventory.SetUp(tab, false, true);
        Select(row.Vehicle);
        return true;
    }

    // Release 12's SetUpMechInv(false, true): the list made again (its rows' diagrams worked out afresh), the box blank.
    _Inventory.SetUp(tab, false, true);
    Select(row.Mech);
    return true;
}

void MCMechBayClassic::RefuseJoin(MCTab tab)
{
    PlayLogSound(RefusedSound);
    _Inventory.SetUp(tab, false, true);
    _Host.ShowMessage(GameString(ForceFullMessage));
}

void MCMechBayClassic::CatchUp()
{
    if (!MCClassicParts::ListsReplaced(_Replaced))
    {
        _Host.Open().Worked.Follow();
        const std::shared_ptr<MCLogMech> knobbed = _Knob.has_value() ? _Knob->Mech.lock() : nullptr;
        _KnobKey = knobbed != nullptr ? MCPlanningActions::KeyOf(*knobbed) : std::nullopt;
        return;
    }

    // Port-only (Redux HD; the release 16 review): what was carried goes back as the page lets it go (OnHide's), never
    // lost: a spare picked up has left its row's count until it's put down.
    ReturnCarry();
    // A press waiting for its drag goes: its row's list is back at its top, another weapon under it, or its row another's.
    _Waiting.reset();
    // A row's weapons may be another 'Mech's now.
    _Host.LetGoLists(static_cast<int>(MCGrab::List));

    // A knob held stays held on its 'Mech found again (the host's seat is sent, and replaced, as it's dragged).
    if (const std::shared_ptr<MCLogPart> knobbed =
            _Knob.has_value() && _KnobKey.has_value() ? MCPlanningActions::Find(*_KnobKey, false) : nullptr;
        knobbed != nullptr && knobbed->PartType == MCClassicParts::MechPartType)
    {
        _Knob->Mech = std::static_pointer_cast<MCLogMech>(knobbed);
    }
    else
    {
        _Knob.reset();
    }

    _ButtonHeld.reset();
    _Grabbed = MCGrab::None;
    _GrabbedList.reset();
    _Inventory.Unlift();
    _Rows.clear();
    _Host.Open().Worked.Follow();
    _Inventory.SetUp(_Inventory.Tab(), false, true);
}

void MCMechBayClassic::Frame()
{
    CatchUp();

    // Port-only (co-op): a carried thing or a knob held holds the host's seat state back until it's let go.
    if (_Carry.has_value() || _Knob.has_value())
    {
        MCPlanningActions::Busy();
    }

    const uint64_t now = NowMs();

    if (_Grabbed == MCGrab::None || now < _RepeatAt)
    {
        return;
    }

    _RepeatAt = now + RepeatMs;
    const std::shared_ptr<MCLogMech> listed = _GrabbedList.lock();

    if (_Grabbed == MCGrab::List && listed == nullptr)
    {
        return;
    }

    MCClassicParts::MCScroll& scroll = _Grabbed == MCGrab::Inventory ? _Inventory.Scroll()
                                       : _Grabbed == MCGrab::Units   ? _UnitScroll
                                                                     : RowOf(listed).List;

    if (scroll.HeldArrow() != 0)
    {
        scroll.Repeat(_MouseY - GrabbedTop());
    }
}

// Painting

void MCMechBayClassic::PaintLook(MCPainter& painter) const
{
    _Inventory.PaintPicture(painter, Background, MCClassicTokens::InventoryList::MechBayRetailPicture);
    _Inventory.PaintInfo(painter);
}

void MCMechBayClassic::PaintPaneLook(MCPainter& pane)
{
    MCClassicInventory::PaintPanePicture(pane, Background);
}

void MCMechBayClassic::PaintMechRow(MCPainter& painter, const std::shared_ptr<MCLogMech>& mech)
{
    // The weapon list's height follows the 'Mech's parts, where it was scrolled to (release 12's SetInventory).
    MCRowState& row = RowOf(mech);
    const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(*mech);

    if (const int height = MCClassicParts::WeaponListHeight(lists, MCClassicTokens::UnitRow::RowListHeight);
        height != row.List.ContentHeight())
    {
        row.List.Show(height, true);
    }

    const MCClassicParts::MCRepairLook look{
        .Selected = SelectedMech() == mech,
        .Pressed = _ButtonHeld.has_value() && _ButtonHeld->Mech.lock() == mech ? _ButtonHeld->Button
                                                                               : MCClassicParts::MCRepairButton::None,
        .PilotLifted = _Carry.has_value() && _Carry->Pilot && _Carry->Mech == mech,
    };

    MCClassicParts::PaintRepairRow(painter, *mech, look, row.List, lists);
}

void MCMechBayClassic::PaintPane(MCPainter& painter, int emblemShift)
{
    // As tall as a wide stage leaves it: fewer rows shown, scrolled further.
    const int height = UnitsPaneHeight();
    _UnitScroll.SetPaneHeight(height);
    const std::vector<MCUnit> units = Units();
    _UnitScroll.SetRowHeight(units.empty() ? 0 : UnitRowHeight);

    if (const int content = std::max(static_cast<int>(units.size()) * UnitRowHeight, height);
        content != _UnitScroll.ContentHeight())
    {
        _UnitScroll.Show(content, true);
    }

    // The emblem under the rows, then the rows in the content's view, then the column.
    MCPainter pane = painter.Clipped(UnitsLeft, UnitsTop, UnitsWidth, height);
    pane.Picture(UnitsLeft + emblemShift, UnitsTop, UnitsBackgroundWidth, UnitsBackgroundHeight, UnitsBackground);
    MCPainter view =
        pane.Clipped(UnitsLeft, UnitsTop, UnitsContentWidth, height).At(UnitsLeft, UnitsTop - _UnitScroll.Offset());

    for (size_t at = 0; at < units.size(); ++at)
    {
        const int top = static_cast<int>(at) * UnitRowHeight;

        if (top + UnitRowHeight <= _UnitScroll.Offset() || top >= _UnitScroll.Offset() + height)
        {
            continue;
        }

        MCPainter row = view.At(0, top);

        if (units[at].Mech != nullptr)
        {
            PaintMechRow(row, units[at].Mech);
        }
        else
        {
            MCClassicParts::PaintVehicleRow(row, *units[at].Vehicle, false, PickedUnit() == units[at].Vehicle);
        }
    }

    MCClassicParts::PaintColumn(painter, UnitsLeft + UnitsContentWidth, UnitsTop, height, _UnitScroll);
}

void MCMechBayClassic::PaintAll(MCPainter& painter) const
{
    PaintLook(painter);
    PaintPaneLook(painter);
    _Inventory.PaintAll(painter);
    // A copy, for its rows' scrolls.
    MCMechBayClassic scratch = *this;
    scratch._Carry.reset();
    scratch._ButtonHeld.reset();
    scratch.PaintPane(painter);
    using MCClassicParts::MCRepairButton;
    using MCClassicParts::MCRepairLook;
    const std::array<MCRepairLook, 5> looks = {{
        {},
        {.Selected = true},
        {.Selected = true, .Pressed = MCRepairButton::Refit},
        {.Selected = true, .Pressed = MCRepairButton::Repair},
        {.Selected = true, .PilotLifted = true},
    }};

    for (const MCUnit& unit : Units())
    {
        if (unit.Vehicle != nullptr)
        {
            MCClassicParts::PaintVehicleRow(painter, *unit.Vehicle, false, false);
            MCClassicParts::PaintVehicleRow(painter, *unit.Vehicle, false, true);
            continue;
        }

        const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(*unit.Mech);

        for (const MCRepairLook& look : looks)
        {
            MCClassicParts::PaintRepairRow(painter, *unit.Mech, look, scratch.RowOf(unit.Mech).List, lists);
        }

        for (const std::shared_ptr<MCLogInventoryItem>& item : unit.Mech->Inventory->Items)
        {
            painter.Picture(PartPictureAt, PartPictureAt, PartPictureSize, PartPictureSize,
                            std::vformat(PartPicture, std::make_format_args(item->RangeIndex)));
        }
    }
}

void MCMechBayClassic::PaintIcon(MCPainter& painter)
{
    if (!_Carry.has_value())
    {
        return;
    }

    const MCCarry& carry = *_Carry;
    const int size = carry.Vehicle != nullptr ? VehicleIconSize : MCClassicTokens::Tile::IconSize;
    MCPainter icon = painter.Clipped(carry.IconX, carry.IconY, size, size).At(carry.IconX, carry.IconY);

    if (carry.Inventory.has_value())
    {
        _Inventory.PaintIcon(icon, *carry.Inventory);
        MCClassicParts::PaintIconEdge(icon, size, size);
        return;
    }

    if (carry.Vehicle != nullptr)
    {
        std::vector<std::optional<int32_t>> states;

        for (int32_t location = 0; location < VehicleLocations; ++location)
        {
            states.push_back(MCLogistics::VehicleBodyLocState(*carry.Vehicle, location));
        }

        icon.Fill(0, 0, size, size, Black);
        icon.Picture(VehicleOutlineLeft, 0, OutlineWidth, OutlineHeight,
                     MCRmlArt::UnitSource(false, carry.Vehicle->NameIndex, states) +
                         std::string(MCRmlArt::AsReleasedPixels));
        MCClassicParts::PaintIconEdge(icon, size, size);
        return;
    }

    if (carry.Taken.has_value())
    {
        // The part's picture, darkened when that copy was damaged.
        icon.Fill(0, 0, size, size, Wiped);
        icon.Picture(PartPictureAt, PartPictureAt, PartPictureSize, PartPictureSize,
                     std::vformat(PartPicture, std::make_format_args(carry.Part->RangeIndex)));
        MCClassicParts::PaintIconEdge(icon, size, size);

        if (carry.Taken->Hits != 0)
        {
            icon.Shade(0, 0, size, size);
        }

        return;
    }

    if (carry.Pilot)
    {
        // The row drawn so the MechWarrior's panel's corner is the icon's.
        MCPainter drawn = icon.At(-PilotIconFromRowX, -PilotIconFromRowY);
        MCRowState& row = RowOf(carry.Mech);
        const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(*carry.Mech);
        MCClassicParts::PaintRepairRow(drawn, *carry.Mech, MCClassicParts::MCRepairLook{.Selected = true}, row.List,
                                       lists);
        MCClassicParts::PaintIconEdge(icon, size, size);
        return;
    }

    icon.Fill(0, 0, size, size, Black);
    icon.Picture(MechOutlineLeft, MechOutlineTop, OutlineWidth, OutlineHeight,
                 MCRmlArt::UnitSource(true, carry.Mech->NameIndex, MCClassicInventory::LookNow(*carry.Mech).States) +
                     std::string(MCRmlArt::AsReleasedPixels));
    MCClassicParts::PaintIconEdge(icon, size, size);
}
