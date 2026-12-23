#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): PURCHASING as release 12 (0.7.3) drew it, pixel for pixel
// (classic-purchasing-r12-elements.md): its picture, the inventory (logistics/MCClassicInventory), the store along the
// right (its MCLogInvScreen's UnitPane: each row a purchase block's, its scroll column), what's carried between them
// (release 12's MCDragIcon) and the purchase dialog (its MCPurchaseDlg). The rules are MCStore's; the bar and the
// message box are the campaign page's (logistics/MCCampaignClassic), which routes the mouse here.

#include "logistics/MCClassicInventory.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"
#include "ui/MCRmlScreen.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCPurMech;
class MCPurPilotData;
class MCPurVehicle;
struct MCLogInventoryItem;

class MCPurchaseClassic
{
public:
    using MCTab = MCClassicInventory::MCTab;

    explicit MCPurchaseClassic(MCClassicHost& host);

    /// <summary>
    /// Release 12's SetUpPurchaseScreen: the inventory's tab as logistics has it, its box blank, both lists from the
    /// top, the store on that tab, nothing carried.
    /// </summary>
    void SetUp();
    /// <summary>The page left: anything carried put back, the dialog closed unanswered.</summary>
    void OnHide();
    /// <summary>Release 12's SetUp*Inv(true, true) alone (the store as it is): a test's step.</summary>
    void ShowInventory(MCTab tab);
    /// <summary>
    /// Port-only: the page on tab <paramref name="tab"/> as a press of it shows it, its lists from the top, the game's
    /// state left as it is (each 'Mech's variant, the logistics' tab): a copy's (what the page would show, its lists'
    /// sizes made ahead).
    /// </summary>
    void ShowAsOn(MCTab tab);
    /// <summary>A mouse event at a point of the 640x480 screen (MCCampaignClassic's kinds); whether the page took it.</summary>
    void Mouse(int kind, int x, int y, int button);
    /// <summary>Return: the dialog's ACCEPT; whether it took it.</summary>
    bool Accept();
    /// <summary>Escape: the dialog's CANCEL, or what's carried back where it was; whether it did anything.</summary>
    bool Back();
    /// <summary>The held arrows' 200 ms repeats.</summary>
    void Frame();
    /// <summary>
    /// Port-only (co-op in CLASSIC): a co-op seat's lists replaced under the page (a guest's seat state or a save read,
    /// MCClassicParts::ListsReplaced): what was held let go, both lists shown again where they were scrolled. Another
    /// player's order done on the host changes the shop's stock alone: what's held stays (checked again as it's bought,
    /// MCStore::WhyNotBuy), the store's rows listed again.
    /// </summary>
    void CatchUp();
    /// <summary>Whether the purchase dialog is up (it takes every event).</summary>
    bool DialogShown() const { return _Deal.has_value(); }
    /// <summary>Port-only: whether a deal's window is open or a thing is carried.</summary>
    bool Holds() const { return _Deal.has_value() || _Carry.has_value(); }
    /// <summary>Port-only: the store's tab shown.</summary>
    MCTab StoreTab() const { return _StoreTab; }
    /// <summary>
    /// Port-only (SPEC-menus.md's INTERFACE STYLE): the page back as it was left for MODERN, its lists as they are now;
    /// on <paramref name="tab"/>, both from the top, when MODERN changed the kind.
    /// </summary>
    void Resume(std::optional<MCTab> tab);
    /// <summary>Port-only: each store 'Mech's variant shown as in <paramref name="shown"/> (MCStore::ShownVariants), and kept so.</summary>
    void ShowVariants(const std::map<std::string, int32_t>& shown);
    /// <summary>Port-only: those, as this page last showed them.</summary>
    const std::map<std::string, int32_t>& ShownVariants() const { return _ShownVariants; }
    /// <summary>Port-only: whether the store's column holds the mouse's press (the mouse kept in the store's terms).</summary>
    bool HoldsPane() const;
    /// <summary>
    /// Port-only: the list at the page's point, its number one of <see cref="_Grabbed"/>'s, while it has more than it shows
    /// (MCCampaignClassic::ListAt); its scroll; whether it's in the page's right part.
    /// </summary>
    std::optional<MCRmlScreen::MCDrawnList> ListAt(int x, int y);
    MCClassicParts::MCScroll& ScrollOf(int list);
    static bool OnTheRight(int list);

    /// <summary>The page's own picture with the inventory's header and box, on the stage.</summary>
    void PaintLook(MCPainter& painter) const;
    /// <summary>Port-only: the page's picture's right part, under the store (in 1998's places).</summary>
    static void PaintPaneLook(MCPainter& pane);
    /// <summary>
    /// PURCHASE VEHICLE's picture: a vehicle's outline on its black box. With HD art centred in the box (the pack's HD
    /// outline, its drawing centred, at MCClassicTokens::Purchase::VehicleDialogOutlineCentred); without, release 12's
    /// place and 1998's pixels.
    /// </summary>
    static void PaintVehicleDeal(MCPainter& painter, int32_t nameIndex);
    void PaintInventory(MCPainter& painter) { _Inventory.PaintList(painter); }
    /// <summary>
    /// The store's pane in 1998's places: its emblem (<paramref name="emblemShift"/> pixels right: the slide's picture of
    /// it, release 12's PaneSlide), the rows, its column (as tall as a wide stage leaves it).
    /// </summary>
    void PaintPane(MCPainter& painter, int emblemShift = 0);
    void PaintIcon(MCPainter& painter);
    void PaintDialog(MCPainter& painter) const;
    /// <summary>
    /// Port-only (SPEC-menus.md: no late read): what the page can draw: its pictures, the inventory's
    /// (MCClassicInventory::PaintAll), the store on each tab with every row (none cut by the view), each 'Mech in each
    /// variant, the purchase dialog of each kind with its spinner's arrows held, painted on <paramref name="painter"/>
    /// (scratch: what the pages read ahead).
    /// </summary>
    void PaintAll(MCPainter& painter) const;

private:
    /// <summary>A store row's thing: one of a 'Mech for sale, a MechWarrior for hire, a component, a vehicle.</summary>
    struct MCStoreRow
    {
        std::shared_ptr<MCPurMech> Mech;
        std::shared_ptr<MCPurPilotData> Pilot;
        std::shared_ptr<MCLogInventoryItem> Part;
        std::shared_ptr<MCPurVehicle> Vehicle;
    };

    /// <summary>What's carried (release 12's drag state and icon): from the inventory or the store, by which button.</summary>
    struct MCCarry
    {
        std::optional<MCClassicInventory::MCRow> Inventory;
        std::optional<MCStoreRow> Store;
        /// <summary>The right button's carry (release 12's Carrying), which a move doesn't move.</summary>
        bool Right = false;
        int IconX = 0;
        int IconY = 0;
    };

    /// <summary>Release 12's MCPurchaseDlg: a deal shown, its count, its answer.</summary>
    struct MCDeal
    {
        int32_t Type = 0;
        int32_t UnitCost = 0;
        int32_t Most = 1;
        int32_t Quantity = 1;
        std::string Title;
        std::string Subtitle;
        std::function<void(MCPainter&)> Picture;
        /// <summary>The answer: accepted (release 12's -1) and the count.</summary>
        std::function<void(bool accepted, int32_t quantity)> Answer;
        /// <summary>The spinner's arrow held: 0 none, 1 up, -1 down.</summary>
        int Held = 0;
        uint64_t RepeatAt = 0;
    };

    /// <summary>The store's tab's layout: its rows' width and whether its black hides lsrbk01 (all but the pilots').</summary>
    void ShowStore(MCTab tab, bool keepScroll);
    /// <summary>The store on tab <paramref name="tab"/> (<see cref="ShowStore"/>'s, each 'Mech's variant as it is).</summary>
    void ListStore(MCTab tab, bool keepScroll);
    std::vector<MCStoreRow> StoreRows() const;
    /// <summary>
    /// The row a mouse event goes to and its top (release 12's pane's: a press to the first whose rows hold it, any
    /// other event, left of the column, to the first whose box holds it).
    /// </summary>
    std::optional<MCStoreRow> StoreRowAt(int x, int y, bool press, int& top) const;
    int PictureIndexOf(const MCPurMech& purMech);

    void ScreenHover(int x, int y);
    void ScreenClick(int x, int y);
    void InventoryMouse(int kind, int x, int y, int button);
    void StoreMouse(int kind, int x, int y, int button);
    void CarryMouse(int kind, int x, int y, int button);
    void DialogMouse(int kind, int x, int y, int button);
    /// <summary>Whether a drop at a point is inside the store's pane (release 12's OverPaneInside).</summary>
    bool OverStore(int x, int y) const;
    /// <summary>Port-only: the store's height as shown (1998's, less what a stage wider than 16:9 cuts off).</summary>
    int StorePaneHeight() const;
    /// <summary>The list at the page's point, as <see cref="_Grabbed"/> names them (0 none).</summary>
    int PaneAt(int x, int y) const;
    void DropFromStore(const MCCarry& carry, int x, int y);
    void DropFromInventory(const MCCarry& carry, int x, int y);
    void OfferSale(const MCClassicInventory::MCRow& row);
    void Open(MCDeal deal);
    void CloseDeal(bool accepted);
    /// <summary>A purchase the store refuses, heard and said (MCStore::RefusalText); whether it did.</summary>
    bool Refused(MCStore::MCRefusal why, std::string_view thing = {}, std::string_view notDone = MCStore::NotBought);
    /// <summary>Release 12's CheckNumUnits: the warning near the limit.</summary>
    void WarnNearLimit();

    void PaintStoreRow(MCPainter& painter, const MCStoreRow& row);
    /// <summary>A 'Mech's row showing its variant as chosen, or <paramref name="variant"/>.</summary>
    void PaintMechRow(MCPainter& painter, MCPurMech& purMech, std::optional<size_t> variant = std::nullopt);
    static void PaintPilotRow(MCPainter& painter, const MCPurPilotData& pilot);
    static void PaintPartRow(MCPainter& painter, const MCLogInventoryItem& part);
    static void PaintVehicleRow(MCPainter& painter, const MCPurVehicle& purVehicle);
    /// <summary>
    /// A 'Mech's small diagram as the store drew it (wiped, the outline at (3, 0)) in its 30x30 box, its <c>unit:</c>
    /// source ended by <paramref name="ending"/> (MCRmlArt::AsReleased on a row, AsReleasedPixels in a dialog).
    /// </summary>
    static void PaintStoreDiagram(MCPainter& painter, int x, int y, int32_t nameIndex, std::string_view ending);

    MCClassicHost& _Host;
    MCClassicInventory _Inventory;
    MCTab _StoreTab = MCTab::Mechs;
    /// <summary>
    /// Port-only (co-op): the variant each store 'Mech shows, as last listed or picked (MCStore::ShownVariants): put back
    /// when the lists are read again.
    /// </summary>
    std::map<std::string, int32_t> _ShownVariants;
    /// <summary>The pilots' rows' width after a hire (release 12's RemovePilot's picture, 3 pixels narrower).</summary>
    bool _PilotsNarrowed = false;
    MCClassicParts::MCScroll _StoreScroll;
    /// <summary>
    /// The picture each store 'Mech's row first showed, by its file (MCStore::MechFile): a co-op seat's lists read again
    /// make new 'Mechs, one of which may stand where another did.
    /// </summary>
    std::map<std::string, int32_t> _PictureIndex;
    std::optional<MCCarry> _Carry;
    std::optional<MCDeal> _Deal;
    /// <summary>The list whose column holds the mouse's press: 0 none, 1 the inventory, 2 the store.</summary>
    int _Grabbed = 0;
    uint64_t _RepeatAt = 0;
    int _MouseY = 0;
    /// <summary>MCPlanningActions::Replaced as the lists were last shown.</summary>
    uint64_t _Replaced = 0;
    /// <summary>Port-only (co-op): the shop's changes by other players' orders the store's rows were listed for.</summary>
    uint64_t _ShopSeen = 0;
};
