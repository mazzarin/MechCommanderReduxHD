#pragma once

#include <vector>

class EditorMap;
class Objective;
class ParameterField;

/// <summary>
/// The IDD_OBJECTIVE_ROW_DIALOG dialog: one row of the objectives dialog (<see cref="ObjectivesTeamDialog"/>), a child
/// window with the objective's kind, description, Primary, Marker and Complete Previous boxes and a field per value.
/// It edits a copy of the objective, which <see cref="save"/> hands back.
/// </summary>
/// <remarks>
/// 0x1a8 bytes, virtual table 0x004fd480. Port-only (Redux HD): the objective's other settings are in one line under its
/// fields, and in the box More opens (<see cref="ObjectiveMoreDialog"/>). It shows three targets, as the original's: the
/// others a mission's text gives an objective stay as they are.
/// </remarks>
class ObjectiveRowDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_OBJECTIVE_ROW_DIALOG
    };

    /// <summary>
    /// A row for <paramref name="objective"/> (null for an empty row) of side 1 when <paramref name="otherSide"/>, else
    /// side 2.
    /// </summary>
    /// <param name="isMatch">
    /// It is a match map's. EB-175 fixed: the original leaves the kinds that target units out of a match map's list, their
    /// script having asked for the players' own; the port's asks for the units named.
    /// </param>
    /// <param name="first">The first row: no "None" kind and no Complete Previous.</param>
    /// <remarks>0x0042c3c0.</remarks>
    ObjectiveRowDialog(Objective* objective, bool otherSide, CWnd* pParent, bool isMatch, bool first);
    /// <summary>Deletes the fields and the copy being edited.</summary>
    /// <remarks>0x0042c5c0.</remarks>
    ~ObjectiveRowDialog() override;

    /// <summary>
    /// Takes the fields' values and the boxes into the copy, refusing a value that isn't set (the first must be) and
    /// two equal values. A row that had an objective puts a copy of the edited one on <paramref name="map"/> in its
    /// place (<paramref name="result"/> unset), or with "None" hands it back to be removed; an empty row hands back a
    /// new objective to be added.
    /// </summary>
    /// <returns>0 when refused (after a message box), 1 for an empty row left at "None", else 2.</returns>
    /// <remarks>0x0042cea0.</remarks>
    int32_t save(Objective*& result, bool& added, bool& removed, EditorMap& map);

    /// <summary>
    /// Port-only (Redux HD): leaves the keys to the dialog this is a row of, so that Tab goes through every row. The
    /// original's went round in one.
    /// </summary>
    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    /// <remarks>0x0042c6e0.</remarks>
    void DoDataExchange(CDataExchange* pDX) override;
    /// <summary>Fills the kinds' list, chooses the objective's kind and shows its fields.</summary>
    /// <remarks>0x0042cd30.</remarks>
    BOOL OnInitDialog() override;
    /// <summary>Enter in a row is the whole dialog's OK.</summary>
    /// <remarks>0x0042d360.</remarks>
    void OnOK() override;
    /// <summary>Escape in a row is the whole dialog's Cancel.</summary>
    /// <remarks>0x0042d370.</remarks>
    void OnCancel() override;

    /// <summary>
    /// Sets the boxes for the kind (a marker for one about a place, nothing for "None") and makes a field per value across
    /// the fields' area, hiding a target's field until the one before it is set.
    /// </summary>
    /// <remarks>
    /// 0x0042c980. EB-174 fixed: the original has no Complete Previous for "Destroy All Enemies", where it did nothing.
    /// </remarks>
    void showFields();
    /// <summary>Port-only (Redux HD): shows the objective's other settings (<see cref="objectiveSettingsText"/>).</summary>
    void showSettings();
    /// <summary>Deletes the fields and the copy being edited.</summary>
    void deleteObjective();

    /// <summary>Handles ON_WM_CREATE().</summary>
    /// <remarks>0x0042c7a0.</remarks>
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);

    /// <summary>
    /// Handles ON_CBN_SELCHANGE(IDC_OBJECTIVE_KIND): a new objective of the kind chosen, on the same side, named
    /// after its kind.
    /// </summary>
    /// <remarks>0x0042c7b0.</remarks>
    afx_msg void OnSelchangeObjectiveKind();

    /// <summary>Port-only (Redux HD): More: the objective's other settings, in a box of their own.</summary>
    afx_msg void OnMore();
    /// <summary>Port-only (Redux HD): Primary, which one of the other settings goes with.</summary>
    afx_msg void OnPrimary();

    /// <summary>Handles ON_WM_CLOSE(): the default handling only.</summary>
    /// <remarks>0x0042d350.</remarks>
    afx_msg void OnClose();

    /// <summary>The boxes, the fields' area and the kinds' list (+0x5c to +0x14c).</summary>
    CButton primaryBox;
    CButton completePreviousBox;
    CStatic fieldsArea;
    CComboBox kindList;
    CButton markerBox;
    /// <summary>The Marker box (+0x188).</summary>
    int marker;
    /// <summary>The description (+0x18c).</summary>
    CString description;
    /// <summary>The Complete Previous box (+0x190).</summary>
    int completePrevious;
    /// <summary>The Primary box (+0x194).</summary>
    int primary;
    /// <summary>A field per value of the copy that the row shows (+0x198).</summary>
    std::vector<ParameterField*> fields;
    /// <summary>The map's objective the row shows, or null (+0x19c).</summary>
    Objective* original;
    /// <summary>The copy being edited (+0x1a0).</summary>
    Objective* objective;
    /// <summary>Whether it is a match map's (+0x1a4: whether the unit kinds are left out).</summary>
    bool isMatch;
    /// <summary>Whether this is the first row (+0x1a5).</summary>
    bool first;
    /// <summary>Whether its objective was made here, not on the map as the box opened: its kind was picked in this row.</summary>
    bool isNew;

    DECLARE_MESSAGE_MAP()
};
