#pragma once

#include <functional>
#include <memory>
#include <vector>

class EditorMap;
class Parameter;
class ParameterField;
class UnitBrain;

/// <summary>
/// The IDD_UNIT_ORDERS_DIALOG dialog: the part of the Unit Settings dialog that edits one order: its kind, the engage
/// radius, tactic and move speed, a field for each of its own values, and (Redux HD) what ends it.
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
    /// The order <paramref name="brain"/> (which the dialog doesn't own) of a unit of <paramref name="side"/>, in
    /// <paramref name="pParent"/>, which <paramref name="kindChosen"/> tells of another kind (BrainType) chosen for it.
    /// </summary>
    /// <remarks>0x00418b80.</remarks>
    UnitOrdersDialog(UnitBrain* brain, int32_t side, CWnd* pParent, std::function<void(int32_t)> kindChosen);
    /// <summary>Destroys and deletes the fields.</summary>
    /// <remarks>0x00418ca0.</remarks>
    ~UnitOrdersDialog() override;

    /// <summary>
    /// Shows <paramref name="newBrain"/>'s values: the old fields go, a field is made for each of its own values in a
    /// row below the engage radius, and the common lists take its values; orders with no values hide them.
    /// </summary>
    /// <remarks>0x00418e70.</remarks>
    void setBrain(UnitBrain* newBrain);
    /// <summary>
    /// Takes the lists' and the fields' values into the order. An engage radius or a tactic with no line chosen keeps the
    /// order's (the original writes the list's -1).
    /// </summary>
    /// <remarks>0x004193b0, which then names the values left unset, as <see cref="check"/>.</remarks>
    void take(EditorMap& map);
    /// <summary>Whether every value of the order is set: names the first that isn't in a message box.</summary>
    bool check();
    /// <summary>The name of the orders of kind <paramref name="type"/> (BrainType), as the list has it.</summary>
    CString kindName(int32_t type);

    /// <summary>The unit's side (+0x1d0), whose targets the fields made from now on pick.</summary>
    int32_t side;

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

    /// <summary>Destroys and deletes the fields.</summary>
    void deleteFields();
    /// <summary>Makes the fields of the order's own values.</summary>
    void makeFields();
    /// <summary>Makes the field of <paramref name="value"/>; null for a kind that has none.</summary>
    std::unique_ptr<ParameterField> fieldOf(Parameter& value) const;
    /// <summary>Shows the order's engage radius, tactic and move speed.</summary>
    void showCommon();
    /// <summary>Shows what ends the order, and a patrol's rounds.</summary>
    void showEnd();
    /// <summary>The number typed in <paramref name="control"/>, <paramref name="most"/> at most; 0 for none.</summary>
    int32_t numberIn(int control, int32_t most);
    /// <summary>Shows <paramref name="number"/> in <paramref name="control"/>, nothing for 0.</summary>
    void showNumber(int control, int32_t number);
    /// <summary>The place of the field in column <paramref name="column"/> of the row <paramref name="control"/> is in.</summary>
    CRect fieldPlace(int control, int32_t column);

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
    UnitBrain* brain;
    /// <summary>
    /// A field per value of the order; the common three (and any value missing) have none (+0x1c8, +0x1cc). Then
    /// (Redux HD) those of what is to be destroyed or captured for it to end.
    /// </summary>
    std::vector<std::unique_ptr<ParameterField>> fields;
    std::vector<std::unique_ptr<ParameterField>> endFields;
    std::function<void(int32_t)> kindChosen;

    DECLARE_MESSAGE_MAP()
};
