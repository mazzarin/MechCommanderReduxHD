#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the inventory PURCHASING and the 'MECH BAY share as release 12
// (0.7.3) drew it, pixel for pixel: its four tabs' header, its list of the player's spare 'Mechs, MechWarriors,
// components and vehicles (its MCLogInvScreen's InventoryPane: each row an MCInventoryBlock's, its scroll column) and
// INVENTORY INFORMATION below it, which shows the row pointed at. The page it's on routes the mouse to it and decides
// what a row carried does (logistics/MCPurchaseClassic, the 'MECH BAY's). On a stage wider than 640 (MCClassicHost's
// LeftExtra) the list and its rows are as much wider, its column and tabs moved right.

#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class MCLogMech;
class MCLogVehicle;
class MCLogWarrior;
struct MCLogInventoryItem;

class MCClassicInventory
{
public:
    /// <summary>The inventory's tabs, as MCPlanningActions::MCOpen's Kind numbers them.</summary>
    enum class MCTab : uint8_t
    {
        Mechs,
        Pilots,
        Components,
        Vehicles,
    };

    static constexpr size_t Tabs = 4;

    /// <summary>A row's thing: one of a spare 'Mech, MechWarrior, component or vehicle.</summary>
    struct MCRow
    {
        std::shared_ptr<MCLogMech> Mech;
        std::shared_ptr<MCLogWarrior> Warrior;
        std::shared_ptr<MCLogInventoryItem> Part;
        std::shared_ptr<MCLogVehicle> Vehicle;

        /// <summary>The thing's address, which names its row.</summary>
        const void* Key() const;
        /// <summary>The tab with things of its kind; none for a row with nothing in it.</summary>
        std::optional<MCTab> Kind() const;
    };

    /// <summary>A 'Mech's small diagram: each location's state, the battle rating bar.</summary>
    struct MCMechLook
    {
        std::array<std::optional<int32_t>, 8> States{};
        int Bar = 0;
    };

    /// <summary><paramref name="mech"/>'s small diagram as it stands.</summary>
    static MCMechLook LookNow(const MCLogMech& mech);

    /// <summary>The inventory on <paramref name="host"/>'s page, as wide as its stage makes it.</summary>
    explicit MCClassicInventory(const MCClassicHost& host);

    MCTab Tab() const { return _Tab; }
    /// <summary>The tab whose labels INVENTORY INFORMATION has; none while it isn't shown.</summary>
    std::optional<MCTab> InfoTab() const { return _InfoArt; }
    /// <summary>
    /// Release 12's SetUp*Inv: tab <paramref name="tab"/> shown (its header), its list from the top with
    /// <paramref name="resetScroll"/>, INVENTORY INFORMATION blank with <paramref name="blank"/>.
    /// </summary>
    void SetUp(MCTab tab, bool resetScroll, bool blank);
    /// <summary>
    /// Port-only: <see cref="SetUp"/>'s showing of tab <paramref name="tab"/> alone, the logistics' tab left as it is:
    /// a copy's (what a page would show, its lists' sizes made ahead).
    /// </summary>
    void ShowTab(MCTab tab, bool resetScroll, bool blank);
    /// <summary>INVENTORY INFORMATION blank (release 12's DrawBlankInvInfoBlock), the tab's box.</summary>
    void Blank();
    /// <summary>INVENTORY INFORMATION blank in tab <paramref name="art"/>'s box (release 12's DrawBlankInvInfoBlock(n)).</summary>
    void Blank(MCTab art);
    /// <summary>INVENTORY INFORMATION, with the labels of <paramref name="row"/>'s kind, showing its details.</summary>
    void ShowDetails(const MCRow& row);
    /// <summary>
    /// The 'MECH BAY's details of a force 'Mech (release 12's RepairMech): the 'Mechs' box, the diagram without a row's
    /// well round it.
    /// </summary>
    void ShowRepairMech(const std::shared_ptr<MCLogMech>& mech);
    /// <summary>The 'MECH BAY's details of a fitted part (release 12's RepairItem): the components' box, as a spare's.</summary>
    void ShowRepairItem(const std::shared_ptr<MCLogInventoryItem>& part);
    /// <summary>Which rows are greyed out (release 12's 'MECH BAY's: a part that can't go in, a MechWarrior with no seat).</summary>
    void SetGreyed(std::function<bool(const MCRow&)> greyed) { _Greyed = std::move(greyed); }
    /// <summary>
    /// Port-only (co-op's TRADE): how many of a row's thing are out of the list (on the table): the row counts as many
    /// fewer, and with none left it's gone.
    /// </summary>
    void SetOut(std::function<int32_t(const MCRow&)> out) { _Out = std::move(out); }
    /// <summary>A row taken out of the list while it's dragged (release 12's assigned 'Mech), and put back.</summary>
    void Lift(const MCRow& row);
    void Unlift();

    /// <summary>The rows, in the list's order (a lifted one left out).</summary>
    std::vector<MCRow> Rows() const;
    /// <summary>
    /// The row a mouse event at (<paramref name="x"/>, <paramref name="y"/>) goes to (release 12's pane's: a press
    /// to the first whose rows hold it, any other to the first whose box holds it, left of the column).
    /// </summary>
    std::optional<MCRow> RowAt(int x, int y, bool press) const;
    /// <summary>Whether a point is in the pane, and on its scroll column.</summary>
    bool InPane(int x, int y) const;
    bool OnColumn(int x) const;
    /// <summary>Whether a drop at a point is inside the pane (release 12's OverPaneInside: past its edges and column).</summary>
    bool OverInside(int x, int y) const;
    /// <summary>The pane's right edge on the stage (the first column past it).</summary>
    int PaneRight() const
    {
        return MCClassicTokens::InventoryList::Left + MCClassicTokens::InventoryList::Width + _Host.LeftExtra();
    }

    /// <summary>The list's view's width, left of its column.</summary>
    int ViewWidth() const { return MCClassicTokens::InventoryList::ContentWidth + _Host.LeftExtra(); }
    MCClassicParts::MCScroll& Scroll() { return _Scroll; }
    /// <summary>The list's top row and its rows: 1998's, or lower and as much shorter under TRADE's button.</summary>
    int Top() const { return MCClassicTokens::InventoryList::Top + _Host.RowsDown(); }
    int Height() const { return MCClassicTokens::InventoryList::Height - _Host.RowsDown(); }
    /// <summary>Whether a point is where release 12 showed the list's help.</summary>
    bool OverHover(int x, int y) const;
    /// <summary>
    /// The tab a point is on: its number in <paramref name="zones"/>, a page's (1998's places: the point is moved to
    /// where 1998 had it on a wide stage, and under TRADE's button).
    /// </summary>
    std::optional<size_t> TabAt(std::span<const MCClassicTokens::MCZone, Tabs> zones, int x, int y) const;

    /// <summary>
    /// The page's picture <paramref name="picture"/> (lspbk00, lsrbk00) on the stage: as it is, or on a wide stage its
    /// left column as wide as the host makes it, and the bar's row: its header's label at the right part's left, RP
    /// and the clock's backs at the stage's right end (the metal between them as much wider). <paramref name="retail"/>:
    /// retail's page, whose pieces the app has (MCPainter::PictureWidened).
    /// </summary>
    void PaintPicture(MCPainter& painter, std::string_view picture, MCRmlArt::MCRetailPage retail) const;
    /// <summary>
    /// Port-only: the page's picture's right part (1998's, right of x 0xd2 and below the bar's row), on its own in
    /// 1998's places (a wide stage draws it larger past 16:9).
    /// </summary>
    static void PaintPanePicture(MCPainter& pane, std::string_view picture);
    /// <summary>The tab's header and INVENTORY INFORMATION, on the page's picture.</summary>
    void PaintInfo(MCPainter& painter) const;
    /// <summary>The list: its rows on the pane's black, cut to its view, and its column.</summary>
    void PaintList(MCPainter& painter);
    /// <summary>
    /// A row as 1998 drew it, at the painter's (0, 0): its art <paramref name="extra"/> pixels wider (its slice repeated),
    /// a component's count <paramref name="count"/>.
    /// </summary>
    static void PaintRow(MCPainter& painter, const MCRow& row, int extra, int32_t count);
    /// <summary>How many a row stands for: a component's copies, else one.</summary>
    static int32_t CountOf(const MCRow& row);
    /// <summary>The icon of <paramref name="row"/> carried (release 12's OnBeginDrag): its square, at the painter's (0, 0).</summary>
    static void PaintIcon(MCPainter& painter, const MCRow& row);
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): what the inventory can draw on each of its tabs: its header,
    /// INVENTORY INFORMATION's box blank and showing each row, every row of its list (none cut by the view), painted
    /// on <paramref name="painter"/> (scratch: what the pages read ahead).
    /// </summary>
    void PaintAll(MCPainter& painter) const;

private:
    /// <summary>A vehicle's small diagram: each location's state (none: one it doesn't have).</summary>
    using MCVehicleLook = std::array<std::optional<int32_t>, 5>;

    /// <summary>What INVENTORY INFORMATION shows: nothing, or the thing pointed at, as it is when it's drawn.</summary>
    struct MCDetails
    {
        std::weak_ptr<MCLogMech> Mech;
        /// <summary>
        /// The row's well round the diagram, drawn on the screen (an inventory row's); the 'MECH BAY's force 'Mech has
        /// none, its diagram drawn in a picture of its own (release 12's DragPort).
        /// </summary>
        bool Well = true;
        std::weak_ptr<MCLogWarrior> Warrior;
        std::weak_ptr<MCLogInventoryItem> Part;
        std::weak_ptr<MCLogVehicle> Vehicle;
    };

    /// <summary>Release 12's list refreshed: the content's height, from the top with <paramref name="resetScroll"/>.</summary>
    void Refresh(bool resetScroll);
    /// <summary>The content's height for <paramref name="rows"/> rows: theirs, at least the pane's.</summary>
    int ContentHeightOf(size_t rows) const;
    static MCVehicleLook LookNow(const MCLogVehicle& vehicle);
    /// <summary>How many of a row's thing the list has left (<see cref="SetOut"/>).</summary>
    int32_t LeftOf(const MCRow& row) const { return CountOf(row) - (_Out ? _Out(row) : 0); }

    const MCClassicHost& _Host;
    MCTab _Tab = MCTab::Mechs;
    std::optional<MCTab> _InfoArt;
    std::optional<MCDetails> _Details;
    std::optional<MCRow> _Lifted;
    std::function<bool(const MCRow&)> _Greyed;
    std::function<int32_t(const MCRow&)> _Out;
    MCClassicParts::MCScroll _Scroll;
};
