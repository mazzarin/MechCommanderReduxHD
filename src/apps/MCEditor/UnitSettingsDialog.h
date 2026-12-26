#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "mission/MCMissionForce.h"

class EditorMap;
class MoverObject;
class UnitBrain;
class UnitOrdersDialog;

/// <summary>
/// The IDD_UNIT_SETTINGS_DIALOG dialog: a mech's or vehicle's alignment, variant, paint scheme, pilot and orders, the
/// orders' values in a <see cref="UnitOrdersDialog"/> inside it. Port-only (Redux HD): on a match map a third side, and
/// on every map when the unit comes into play and its number there. The view shows it modeless (it holds the view's tools
/// off while it is shown). The unit's orders are a list (Redux HD): it does them one after the other.
/// </summary>
/// <remarks>0x1a8 bytes, virtual table 0x004fe3e0.</remarks>
class UnitSettingsDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_UNIT_SETTINGS_DIALOG
    };

    /// <summary>
    /// The settings of <paramref name="mover"/> on <paramref name="map"/>, for the view <paramref name="pParent"/>
    /// showing <paramref name="document"/>.
    /// </summary>
    /// <remarks>0x004371b0. Port-only (Redux HD): the document, marked changed by OK (EB-136).</remarks>
    UnitSettingsDialog(EditorMap& map, MoverObject& mover, CDocument& document, CWnd* pParent);
    /// <summary>Deletes the orders dialog and the orders being edited.</summary>
    /// <remarks>0x004372d0.</remarks>
    ~UnitSettingsDialog() override;

protected:
    /// <remarks>0x004373a0.</remarks>
    void DoDataExchange(CDataExchange* pDX) override;
    /// <summary>
    /// Titles the dialog with the unit's type, fills the lists (a vehicle has its crew only and no variants) and
    /// shows the first of its orders.
    /// </summary>
    /// <remarks>0x004375d0.</remarks>
    BOOL OnInitDialog() override;
    /// <summary>
    /// Saves the orders' values (stopping on an unset one, or orders that target the unit itself), then gives the unit
    /// the new orders, pilot, paint scheme, side and (a mech) variant; the port's (Redux HD) when it comes into play,
    /// first stopping on a time that isn't one. With a new side, what refers to the unit goes.
    /// </summary>
    /// <remarks>0x00437440.</remarks>
    void OnOK() override;

    /// <summary>Gives the order shown's place to a new one of kind <paramref name="kind"/>, which ends when it did.</summary>
    /// <remarks>0x004377e0, which handles the list of kinds, here in the orders dialog.</remarks>
    void changeKind(int32_t kind);

    // Port-only (Redux HD): the list of orders.

    /// <summary>Shows order <paramref name="index"/>, what was typed for the one shown before taken.</summary>
    void showOrder(size_t index);
    /// <summary>Lists the orders, the one shown picked, and enables what can be done with it.</summary>
    void listOrders();
    /// <summary>Handles ON_NOTIFY(LVN_ITEMCHANGED, IDC_ORDER_LIST): shows the order picked.</summary>
    afx_msg void OnOrderPicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>Handles ON_NOTIFY(NM_CLICK, IDC_ORDER_LIST): a click under the orders leaves the one shown picked.</summary>
    afx_msg void OnOrderListClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>Handles ON_NOTIFY(LVN_KEYDOWN, IDC_ORDER_LIST): the Delete key removes the order.</summary>
    afx_msg void OnOrderListKey(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>Adds an order after the one shown.</summary>
    afx_msg void OnAddOrder();
    afx_msg void OnRemoveOrder();
    afx_msg void OnOrderUp();
    afx_msg void OnOrderDown();
    /// <summary>Swaps the order shown with the one <paramref name="places"/> after it.</summary>
    void moveOrder(int32_t places);
    /// <summary>
    /// Whether the orders can be done: every value is set, none waits for the unit itself, and none that never ends has
    /// one after it. Says of the first that can't, and shows it.
    /// </summary>
    bool checkOrders();
    // Port-only (Redux HD): the unit's own equipment.

    /// <summary>The type of the unit with the variant checked: "Mad Cat A".</summary>
    std::string typeName() const;
    /// <summary>
    /// The units its equipment goes to: all that were selected as the box opened when they're of its type, else this one.
    /// </summary>
    std::vector<MoverObject*> unitsToEquip() const;
    /// <summary>Says on the button whether the unit has its type's equipment.</summary>
    void showEquipment();
    /// <summary>Opens the box of its equipment.</summary>
    afx_msg void OnEquipment();
    /// <summary>Whether the unit can have its own equipment with the variant checked; says what's wrong when it can't.</summary>
    bool checkEquipment();
    /// <summary>Gives the units the equipment the box set, and this one its variant, one step to undo.</summary>
    void giveEquipment();
    /// <summary>
    /// The unit's new side <paramref name="side"/>; with orders whose targets depend on it (guard, destroy, kill, escort)
    /// asks first whether to reset them all.
    /// </summary>
    /// <returns>1 when nothing was asked, -1 when the orders are to be reset, 0 when the change was refused.</returns>
    /// <remarks>0x00419670. Original behaviour: the side is taken even when the change is refused.</remarks>
    int32_t changeSide(int32_t side);

    /// <summary>
    /// Port-only (Redux HD): asks about each objective that refers to the unit, and each unit whose orders target it,
    /// which a change of its side takes away as OK is pressed.
    /// </summary>
    /// <returns>false after a No.</returns>
    bool askToLose();

    /// <summary>
    /// Handles ON_COMMAND_RANGE(IDC_ALLIED, IDC_ENEMY): changing sides, after asking (<see cref="askToLose"/>); the orders
    /// may be reset, or the change undone.
    /// </summary>
    /// <remarks>0x004379a0.</remarks>
    afx_msg void OnAlliedRange(UINT nID);

    /// <summary>
    /// Port-only (Redux HD): handles ON_COMMAND_RANGE(IDC_IN_PLAY, IDC_OUT_OF_PLAY) and IDC_ASLEEP: the time a unit comes
    /// in at is typed only when it comes in at one.
    /// </summary>
    afx_msg void OnEntryRange(UINT nID);

    /// <summary>The side of the Alignment button checked (Redux HD: a match map's third side's too).</summary>
    int32_t checkedSide();
    /// <summary>Port-only (Redux HD): enables the time a unit comes in at for "Comes in at".</summary>
    void showEntryTime();
    /// <summary>Port-only (Redux HD): shows the unit's number in play on the side checked ("Unit 0x2a4").</summary>
    void showUnitNumber();

    /// <summary>
    /// The Parameters group and the lists (+0x5c, +0xd4, +0x14c); the order's description and the kinds (+0x98, +0x110)
    /// are the orders dialog's.
    /// </summary>
    CStatic parametersGroup;
    CComboBox pilotList;
    CComboBox paintSchemeList;
    /// <summary>The Alignment buttons' choice: 0 Allied (Team 1), 1 Enemy (Team 2), 2 (Redux HD) the third side (+0x188).</summary>
    int alignment = 0;
    /// <summary>The Variant buttons' choice (+0x18c); 2 until a mech's is read.</summary>
    int variant = 2;
    /// <summary>The unit's type name, the title (+0x190).</summary>
    CString title;
    /// <summary>The unit (+0x194).</summary>
    MoverObject& mover;
    /// <summary>The orders being edited (+0x198), given to the unit by OK; Redux HD: in the order it does them.</summary>
    std::vector<std::unique_ptr<UnitBrain>> orders;
    /// <summary>Port-only (Redux HD): the list of them, and which the orders dialog shows.</summary>
    CListCtrl orderList;
    size_t shownOrder = 0;
    /// <summary>The orders dialog (+0x19c).</summary>
    std::unique_ptr<UnitOrdersDialog> ordersDialog;
    /// <summary>The map (+0x1a0).</summary>
    EditorMap& map;
    /// <summary>Port-only (Redux HD): the mission's document, marked changed when OK changes the unit.</summary>
    CDocument& document;
    /// <summary>The Alignment button checked last (+0x1a4).</summary>
    UINT checkedAlignment = 0;
    /// <summary>
    /// Port-only (Redux HD): the entry buttons' choice: 0 in play from the start, 1 comes in at a time, 2 out of play,
    /// 3 asleep until an event wakes it.
    /// </summary>
    int entryChoice = 0;
    /// <summary>Port-only (Redux HD): its own equipment, none for its variant's.</summary>
    std::optional<std::vector<MCNamedCount>> equipment;
    /// <summary>
    /// Port-only (Redux HD): the units selected as the box opened (a pick on the map left for another tool lets go of
    /// them), and those the equipment's box said it's for, once it set another.
    /// </summary>
    std::vector<MoverObject*> selected;
    std::vector<MoverObject*> equipped;

    DECLARE_MESSAGE_MAP()
};
