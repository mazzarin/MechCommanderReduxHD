#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the 'MECH BAY as release 12 (0.7.3) drew it, pixel for pixel
// (classic-mechbay-r12-elements.md): its picture, the inventory (logistics/MCClassicInventory), the force along the
// right (its MCRepairScreen's UnitPane: each 'Mech row an MCMechRepairBlock's, each vehicle row an
// MCVehicleRepairBlock's, its scroll column) and what's carried between them (release 12's MCDragIcon). The rules are
// MCMechBay's; the bar, the message box and the refit question are the campaign page's (logistics/MCCampaignClassic),
// which routes the mouse here.

#include "logistics/MCClassicInventory.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCMechBay.h"
#include "ui/MCRmlScreen.h"

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class MCLogMech;
class MCLogVehicle;
struct MCLogInventoryItem;

class MCMechBayClassic
{
public:
    using MCTab = MCClassicInventory::MCTab;

    explicit MCMechBayClassic(MCClassicHost& host);

    /// <summary>
    /// Release 12's SetUpRepairScreen: the inventory on logistics' tab, its box blank, its list from the top; the force's
    /// first 'Mech picked when no unit is.
    /// </summary>
    void SetUp();
    /// <summary>Port-only: whether a thing is carried or a knob held.</summary>
    bool Holds() const { return _Carry.has_value() || _Knob.has_value(); }
    /// <summary>Port-only: the inventory's tab shown.</summary>
    MCTab ShownTab() const { return _Inventory.Tab(); }
    /// <summary>Port-only (SPEC-menus.md's INTERFACE STYLE): the page back from MODERN, as MCPurchaseClassic::Resume's.</summary>
    void Resume(std::optional<MCTab> tab);
    /// <summary>The unit picked: the one worked on, MODERN's too (MCPlanningActions::MCOpen).</summary>
    std::shared_ptr<MCLogPart> PickedUnit() const;
    /// <summary>Escape: what's carried back where it was; whether anything was.</summary>
    bool Back();
    /// <summary>The page left: anything carried put back, a knob let go.</summary>
    void OnHide();
    /// <summary>Release 12's SetUp*Inv(true, true) alone: a test's step.</summary>
    void ShowInventory(MCTab tab);
    /// <summary>The 'Mech picked (none: a vehicle or nothing): a test's look.</summary>
    std::shared_ptr<MCLogMech> PickedMech() const { return SelectedMech(); }
    /// <summary>
    /// Port-only: the page on tab <paramref name="tab"/> as a press of it shows it, its lists from the top, the
    /// logistics' tab left as it is: a copy's (what the page would show, its lists' sizes made ahead).
    /// </summary>
    void ShowAsOn(MCTab tab);
    /// <summary>A mouse event at a point of the 640x480 screen (MCCampaignClassic's kinds).</summary>
    void Mouse(int kind, int x, int y, int button);
    /// <summary>The held arrows' 200 ms repeats.</summary>
    void Frame();
    /// <summary>
    /// Port-only (co-op in CLASSIC): a co-op seat's lists replaced under the page (a guest's seat state or a save read,
    /// MCClassicParts::ListsReplaced): what was held let go, the pick found again by what it was
    /// (MCPlanningActions::Find), the inventory shown again where it was scrolled. Another player's order done on the
    /// host changes none of the page's lists: nothing is let go.
    /// </summary>
    void CatchUp();

    /// <summary>
    /// Port-only: whether a knob, the force's column or a weapon list's holds the mouse's press (the mouse kept in the
    /// force's terms).
    /// </summary>
    bool HoldsPane() const;
    /// <summary>
    /// Port-only: the list at the page's point while it has more than it shows (MCCampaignClassic::ListAt): the inventory,
    /// a 'Mech row's weapon list, the force; its scroll by its number; whether it's in the page's right part.
    /// </summary>
    std::optional<MCRmlScreen::MCDrawnList> ListAt(int x, int y);
    MCClassicParts::MCScroll& ScrollOf(int list);
    static bool OnTheRight(int list);

    /// <summary>The page's own picture with the inventory's header and box, on the stage.</summary>
    void PaintLook(MCPainter& painter) const;
    /// <summary>Port-only: the page's picture's right part, under the force (in 1998's places).</summary>
    static void PaintPaneLook(MCPainter& pane);
    void PaintInventory(MCPainter& painter) { _Inventory.PaintList(painter); }
    /// <summary>
    /// The force's pane in 1998's places: its emblem (<paramref name="emblemShift"/> pixels right: the slide's picture of
    /// it, release 12's PaneSlide), the rows, its column (as tall as a wide stage leaves it).
    /// </summary>
    void PaintPane(MCPainter& painter, int emblemShift = 0);
    void PaintIcon(MCPainter& painter);
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): what the page can draw: its pictures, the inventory's
    /// (MCClassicInventory::PaintAll), the force's pane with every row (none cut by the view), each picked and not, its
    /// buttons held and its MechWarrior carried off, each fitted part's carried icon, painted on
    /// <paramref name="painter"/> (scratch: what the pages read ahead).
    /// </summary>
    void PaintAll(MCPainter& painter) const;

private:
    /// <summary>A force row's unit: a 'Mech, or a vehicle.</summary>
    struct MCUnit
    {
        std::shared_ptr<MCLogMech> Mech;
        std::shared_ptr<MCLogVehicle> Vehicle;
    };

    /// <summary>What a 'Mech row keeps (release 12's MCMechRepairBlock's): its weapon list's place.</summary>
    struct MCRowState
    {
        MCClassicParts::MCScroll List{MCClassicTokens::UnitRow::RowListHeight};
    };

    /// <summary>What's carried (release 12's drag state and icon), and by which button.</summary>
    struct MCCarry
    {
        /// <summary>A spare from the inventory.</summary>
        std::optional<MCClassicInventory::MCRow> Inventory;
        /// <summary>A force 'Mech: whole, or its MechWarrior, or a part taken out of it.</summary>
        std::shared_ptr<MCLogMech> Mech;
        bool Pilot = false;
        std::optional<MCMechBay::MCTaken> Taken;
        /// <summary>The part's item, kept for its picture and the box while it's carried.</summary>
        std::shared_ptr<MCLogInventoryItem> Part;
        /// <summary>A force vehicle.</summary>
        std::shared_ptr<MCLogVehicle> Vehicle;
        /// <summary>The right button's carry (release 12's Carrying, RightHeld), which a move doesn't move.</summary>
        bool Right = false;
        int IconX = 0;
        int IconY = 0;
    };

    /// <summary>A repair knob held (release 12's Drag.Slider): its 'Mech, which knob, where the 'Mech arrived.</summary>
    struct MCKnobHold
    {
        std::weak_ptr<MCLogMech> Mech;
        MCMechBay::MCKnob Knob = MCMechBay::MCKnob::Armor;
        MCMechBay::MCKnobs Knobs;
        bool Right = false;
        /// <summary>The row's top when the knob was taken.</summary>
        int Top = 0;
    };

    /// <summary>The scroll column the left button holds.</summary>
    enum class MCGrab : uint8_t
    {
        None,
        Inventory,
        Units,
        List
    };

    /// <summary>
    /// What's carried put back where it came from (a spare's copy on its row, a part in its 'Mech, a MechWarrior dragged
    /// off the list back on it), the carry over.
    /// </summary>
    void ReturnCarry();
    /// <summary>Release 12's 'MECH BAY's greyed rows: a part the picked 'Mech can't take, a MechWarrior with no seat in it.</summary>
    bool Greyed(const MCClassicInventory::MCRow& row) const;
    std::shared_ptr<MCLogMech> SelectedMech() const;
    /// <summary>Release 12's SelectMech: the unit picked (none: no unit), the pilots' or components' list set up again.</summary>
    void Select(const std::shared_ptr<MCLogPart>& unit);
    /// <summary>The pilots' or components' list set up again for a new pick (their greyed rows).</summary>
    void RefreshForPick();
    MCRowState& RowOf(const std::shared_ptr<MCLogMech>& mech);

    /// <summary>The force's rows: its 'Mechs, then its vehicles (release 12's ShowForce).</summary>
    static std::vector<MCUnit> Units();
    /// <summary>
    /// The unit picked let go of once it has left the force (MODERN's 'MECH BAY sent it to the spares with this one
    /// parked: its row's place is another's now); with none picked, the force's first 'Mech.
    /// </summary>
    void KeepPickInForce();
    static bool InForce(const MCLogPart& unit);
    /// <summary>
    /// The row a mouse event goes to and its top (release 12's pane's: a press to the first whose rows hold it, any
    /// other event, left of the column, to the first whose box holds it).
    /// </summary>
    std::optional<MCUnit> UnitAt(int x, int y, bool press, int& top) const;
    /// <summary>Whether a drop at a point is inside the force's pane (release 12's OverPaneInside).</summary>
    bool OverUnits(int x, int y) const;
    /// <summary>
    /// Port-only: a stage point's x as 1998's page right of its left column has it (that part moved right on a wide
    /// stage).
    /// </summary>
    int PaneX(int x) const;
    /// <summary>Port-only: the force's pane's height as shown (1998's, less what a stage wider than 16:9 cuts off).</summary>
    int UnitsPaneHeight() const;
    /// <summary>The force's 'Mech whose row a drop at <paramref name="y"/> lands on, if it's the picked one.</summary>
    std::shared_ptr<MCLogMech> PickedMechAt(int y) const;
    /// <summary>A 'Mech row's top on the screen as the force is scrolled.</summary>
    int RowTopOf(const std::shared_ptr<MCLogMech>& mech) const;
    /// <summary>Whether one more unit would be past the force's size (release 12's check with it assigned).</summary>
    static bool ForceFullWithOneMore();

    /// <summary>A scroll column held: the mouse drags its slider, the release lets go.</summary>
    void GrabbedMouse(int kind, int x, int y);
    /// <summary>The held column's pane's top on the screen.</summary>
    int GrabbedTop() const;
    /// <summary>
    /// The list at the page's point: one of <see cref="MCGrab"/>'s as a number, a 'Mech row's weapon list with more than it
    /// shows its unit's place past <c>List</c>'s.
    /// </summary>
    int PaneAt(int x, int y);
    /// <summary>Over the scroll column of the weapon list of the 'Mech row whose top is at <paramref name="top"/>.</summary>
    static bool OnWeaponsColumn(int paneX, int y, int top);
    /// <summary>Over the lines of the weapon list of the 'Mech row whose top is at <paramref name="top"/>.</summary>
    static bool OnWeaponsList(int paneX, int y, int top);
    /// <summary>
    /// Port-only (Redux HD): the left press waiting to be a drag (<see cref="_Waiting"/>) as the mouse goes on: moved far
    /// enough, it picks up what it pressed, as a press on a picked row does; on anything but a move it's over.
    /// </summary>
    void WaitingMouse(int kind, int x, int y);
    bool InUnits(int x, int y) const;
    void ScreenHover(int x, int y);
    void ScreenClick(int x, int y);
    void InventoryMouse(int kind, int x, int y, int button);
    void MechRowMouse(int kind, int x, int y, int button, const std::shared_ptr<MCLogMech>& mech, int top);
    void VehicleRowMouse(int kind, int x, int y, int button, const std::shared_ptr<MCLogVehicle>& vehicle);
    /// <summary>
    /// A 'Mech row's hover: its help line (with <paramref name="help"/>), and on a move its weapon's or its own details in
    /// the box.
    /// </summary>
    void MechRowHover(int kind, int x, int y, const std::shared_ptr<MCLogMech>& mech, int top, bool help);
    void KnobMouse(int kind, int x, int y, int button);
    void CarryMouse(int kind, int x, int y, int button);
    void DropSpare(const MCCarry& carry, int x, int y);
    /// <summary>A spare part dropped (release 12's MCCompInventoryBlock): into the picked 'Mech, else back on its row.</summary>
    void DropPart(MCLogInventoryItem& part, bool right, int x, int y, bool overInventory);
    void DropFromRow(const MCCarry& carry, int x, int y);
    /// <summary>
    /// A spare unit into the force at its head, picked (a vehicle's put-down sounding with <paramref name="placedSound"/>);
    /// with the force full, back in the inventory, the message shown.
    /// </summary>
    bool JoinForce(const MCClassicInventory::MCRow& row, bool placedSound);
    /// <summary>The force full: the refusal, the inventory's tab set up again, the message.</summary>
    void RefuseJoin(MCTab tab);
    /// <summary>
    /// Release 12's RepairStructure (REPAIR ALL) and RepairItems (REFIT ALL); Port-only (Redux HD): parts with no spare
    /// offered from the store first, as MODERN's (MCMechBay::PlanRefit).
    /// </summary>
    void RepairAll(const std::shared_ptr<MCLogMech>& mech);
    void RefitAll(const std::shared_ptr<MCLogMech>& mech);

    void PaintMechRow(MCPainter& painter, const std::shared_ptr<MCLogMech>& mech);

    MCClassicHost& _Host;
    MCClassicInventory _Inventory;
    MCClassicParts::MCScroll _UnitScroll;
    std::map<std::weak_ptr<MCLogMech>, MCRowState, std::owner_less<>> _Rows;
    std::optional<MCCarry> _Carry;
    std::optional<MCKnobHold> _Knob;
    /// <summary>
    /// A row's REFIT ALL or REPAIR ALL shown pressed (release 12's _PressedButton, lsrupm03 and 04), until the mouse
    /// button that pressed it comes up, a message or question takes the mouse, or the page hides.
    /// </summary>
    struct MCButtonHeld
    {
        std::weak_ptr<MCLogMech> Mech;
        MCClassicParts::MCRepairButton Button = MCClassicParts::MCRepairButton::None;
        int MouseButton = 0;
    };

    std::optional<MCButtonHeld> _ButtonHeld;
    /// <summary>
    /// Port-only (Redux HD): where the left button's first press on a row picked it over what a drag would take along (the
    /// 'Mech, its MechWarrior, a part, a vehicle), until the mouse has moved with it down.
    /// </summary>
    std::optional<std::pair<int, int>> _Waiting;
    MCGrab _Grabbed = MCGrab::None;
    /// <summary>The 'Mech whose weapon list's column is held, and its row's top.</summary>
    std::weak_ptr<MCLogMech> _GrabbedList;
    int _GrabbedTop = 0;
    uint64_t _RepeatAt = 0;
    /// <summary>MCPlanningActions::Replaced as the lists were last shown.</summary>
    uint64_t _Replaced = 0;
    /// <summary>The 'Mech whose knob is held, as it was (the host's own seat is replaced while a knob is dragged).</summary>
    std::optional<MCPlanningActions::MCUnitKey> _KnobKey;
    int _MouseY = 0;
};
