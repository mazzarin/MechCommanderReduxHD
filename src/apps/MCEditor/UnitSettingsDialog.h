#pragma once

#include "UnitSettingsEdit.h"

#include <memory>

class UnitOrdersDialog;

/// <summary>
/// The IDD_UNIT_SETTINGS_DIALOG dialog: a mech's or vehicle's alignment, variant, paint scheme, pilot and orders, the
/// orders' values in a <see cref="UnitOrdersDialog"/> inside it. Port-only (Redux HD): on a match map a third side, and
/// on every map when the unit comes into play and its number there. The view shows it modeless (it holds the view's tools
/// off while it is shown). The unit's orders are a list (Redux HD): it does them one after the other. What it shows, asks
/// and takes is a <see cref="UnitSettingsEdit"/>'s.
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
    /// <summary>Gives the unit its settings, or says what's wrong with them and gives that the keys.</summary>
    /// <remarks>0x00437440.</remarks>
    void OnOK() override;

    /// <summary>Puts what the controls have in the edit.</summary>
    void read();
    /// <summary>
    /// Has <paramref name="change"/> put another order in the place of the one shown, or show another, and shows it.
    /// </summary>
    template <typename Change> void changeOrder(Change change);

    // Port-only (Redux HD): the list of orders.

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

    // Port-only (Redux HD): the unit's own equipment.

    /// <summary>Says on the button whether the unit has its type's equipment.</summary>
    void showEquipment();
    /// <summary>Opens the box of its equipment.</summary>
    afx_msg void OnEquipment();
    /// <summary>
    /// Handles ON_COMMAND_RANGE(IDC_ALLIED, IDC_ENEMY): changing sides, after asking; the orders may be reset, or the change
    /// undone.
    /// </summary>
    /// <remarks>0x004379a0.</remarks>
    afx_msg void OnAlliedRange(UINT nID);

    /// <summary>
    /// Port-only (Redux HD): handles ON_COMMAND_RANGE(IDC_IN_PLAY, IDC_OUT_OF_PLAY) and IDC_ASLEEP: the time a unit comes
    /// in at is typed only when it comes in at one.
    /// </summary>
    afx_msg void OnEntryRange(UINT nID);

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
    /// <summary>
    /// The settings: the type's name (+0x190), the unit (+0x194), the orders being edited (+0x198), the map (+0x1a0) and the
    /// Alignment chosen last (+0x1a4).
    /// </summary>
    UnitSettingsEdit edit;
    /// <summary>Port-only (Redux HD): the list of orders.</summary>
    CListCtrl orderList;
    /// <summary>The orders dialog (+0x19c).</summary>
    std::unique_ptr<UnitOrdersDialog> ordersDialog;
    /// <summary>Port-only (Redux HD): the mission's document, marked changed when OK changes the unit.</summary>
    CDocument& document;
    /// <summary>Port-only (Redux HD): the entry buttons' choice, in <see cref="UnitSettingsEdit::Entry"/>'s order.</summary>
    int entryChoice = 0;

    DECLARE_MESSAGE_MAP()
};
