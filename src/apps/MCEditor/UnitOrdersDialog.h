#pragma once

#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "OrderEdit.h"

class ParameterField;

/// <summary>
/// The IDD_UNIT_ORDERS_DIALOG dialog: the part of the Unit Settings dialog that edits one order (an <see cref="OrderEdit"/>):
/// its kind, the engage radius, tactic and move speed, a field for each of its own values, and (Redux HD) what ends it.
/// </summary>
/// <remarks>
/// 0x1d4 bytes, virtual table 0x004fb180. The original's has the values alone: the kind and its description are in the
/// dialog it is a part of.
/// </remarks>
class UnitOrdersDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_UNIT_ORDERS_DIALOG
    };

    /// <summary>
    /// The part of <paramref name="pParent"/> that shows <paramref name="order"/>, which the dialog doesn't own, and tells
    /// <paramref name="kindChosen"/> of another kind (BrainType) chosen for it.
    /// </summary>
    /// <remarks>0x00418b80.</remarks>
    UnitOrdersDialog(OrderEdit& order, CWnd* pParent, std::function<void(int32_t)> kindChosen);
    /// <summary>Destroys and deletes the fields.</summary>
    /// <remarks>0x00418ca0.</remarks>
    ~UnitOrdersDialog() override;

    /// <summary>
    /// Shows <paramref name="newOrder"/>'s values: the old fields go, a field is made for each of its own values in a
    /// row below the engage radius, and the common lists take its values; orders with no values hide them.
    /// </summary>
    /// <remarks>0x00418e70.</remarks>
    void show(OrderEdit& newOrder);
    /// <summary>Puts what the lists and the fields have in the order's edit, which takes it from there.</summary>
    /// <remarks>0x004193b0.</remarks>
    void read();
    /// <summary>
    /// Destroys and deletes the fields: before the order they are of goes, which another is then shown for.
    /// </summary>
    void deleteFields();
    /// <summary>Gives the keys to the field of the order's value <paramref name="field"/>.</summary>
    void focusField(size_t field);
    /// <summary>Gives the keys to the number typed in <paramref name="control"/>, picked to be typed over.</summary>
    void focusNumber(int control);

    /// <summary>
    /// Port-only (Redux HD): leaves the keys to the dialog this is a part of, so that Tab goes through both and their
    /// fields. The original's went round in here.
    /// </summary>
    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    /// <remarks>0x00418db0.</remarks>
    void DoDataExchange(CDataExchange* pDX) override;
    /// <summary>Shows the orders it was made with.</summary>
    /// <remarks>0x00418e40.</remarks>
    BOOL OnInitDialog() override;
    /// <summary>Enter in here is the whole dialog's OK.</summary>
    /// <remarks>0x004195e0.</remarks>
    void OnOK() override;
    /// <summary>Escape in here is the whole dialog's Cancel.</summary>
    /// <remarks>0x004195f0.</remarks>
    void OnCancel() override;

    /// <summary>Handles ON_WM_CLOSE(): nothing.</summary>
    /// <remarks>0x004195d0.</remarks>
    afx_msg void OnClose();
    /// <summary>Handles ON_CBN_SELCHANGE(IDC_ORDERS): the dialog this is a part of gives the order's place to another.</summary>
    afx_msg void OnSelchangeOrders();

    /// <summary>Makes the fields of the order's own values.</summary>
    void makeFields();
    /// <summary>Shows the order's engage radius, tactic and move speed.</summary>
    void showCommon();
    /// <summary>Shows what ends the order, and a patrol's rounds.</summary>
    void showEnd();
    /// <summary>Shows how the unit follows and chooses its enemies.</summary>
    void showEnemies();
    /// <summary>
    /// Shows <paramref name="controls"/>, or hides them, after all the others for Tab: the order's own fields are made again
    /// with each order.
    /// </summary>
    void showLast(std::span<const int> controls, bool isShown);
    /// <summary>
    /// Puts the labels <paramref name="controls"/>, each before its field, where the order's own fields have theirs: a label
    /// placed by its template can be a pixel off beside them.
    /// </summary>
    void alignLabels(std::span<const int> controls);
    /// <summary>The place of a field at <paramref name="place"/> of the row <paramref name="control"/> is in.</summary>
    CRect fieldPlace(int control, const OrderEdit::Place& place);

    /// <summary>The labels and lists of the common values (+0x5c, +0x98, +0xd4, +0x110, +0x14c, +0x188).</summary>
    CStatic tacticLabel;
    CStatic moveSpeedLabel;
    CComboBox tacticList;
    CComboBox moveSpeedList;
    CStatic engageRadiusLabel;
    CComboBox engageRadiusList;
    /// <summary>The kinds, and what the order's does.</summary>
    CComboBox kindList;
    CStatic description;
    /// <summary>The order shown (+0x1c4).</summary>
    OrderEdit* order;
    /// <summary>
    /// A field per own value of the order, null for a value that has none (+0x1c8, +0x1cc). Then (Redux HD) those of what
    /// is to be destroyed or captured for it to end.
    /// </summary>
    std::vector<std::unique_ptr<ParameterField>> fields;
    std::vector<std::unique_ptr<ParameterField>> endFields;
    std::function<void(int32_t)> kindChosen;

    DECLARE_MESSAGE_MAP()
};
