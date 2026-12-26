#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "ObjectiveEdit.h"

class ParameterField;

/// <summary>
/// The IDD_OBJECTIVE_ROW_DIALOG dialog: one row of the objectives dialog (<see cref="ObjectivesTeamDialog"/>), a child
/// window with the objective's kind, description, Primary, Marker and Complete Previous boxes and a field per value.
/// What it edits is an <see cref="ObjectiveRowEdit"/>, which the other systems' box shares.
/// </summary>
/// <remarks>
/// 0x1a8 bytes, virtual table 0x004fd480. Port-only (Redux HD): the objective's other settings are in one line under its
/// fields, and in the box More opens (<see cref="ObjectiveMoreDialog"/>).
/// </remarks>
class ObjectiveRowDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_OBJECTIVE_ROW_DIALOG
    };

    /// <summary>The window of <paramref name="row"/>, which outlives it.</summary>
    /// <param name="isMatch">
    /// It is a match map's. EB-175 fixed: the original leaves the kinds that target units out of a match map's list, their
    /// script having asked for the players' own; the port's asks for the units named.
    /// </param>
    /// <remarks>0x0042c3c0.</remarks>
    ObjectiveRowDialog(ObjectiveRowEdit& row, CWnd* pParent, bool isMatch);
    /// <remarks>0x0042c5c0.</remarks>
    ~ObjectiveRowDialog() override;

    /// <summary>Takes the fields' values and the boxes into the row (<see cref="ObjectiveRowEdit::take"/>).</summary>
    /// <returns>false when refused (after a message box).</returns>
    bool take(EditorMap& map);
    /// <summary>
    /// Port-only (Redux HD): how high the row is to be for its targets, a line each, in pixels; the dialog it's in gives it
    /// that.
    /// </summary>
    int32_t neededHeight() const;
    /// <summary>Port-only (Redux HD): <paramref name="changed"/> is told when that may have changed.</summary>
    void tellHeight(std::function<void()> changed) { _heightChanged = std::move(changed); }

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
    /// Sets the boxes for the kind (a marker for one about a place, nothing for "None") and makes a field per value, hiding a
    /// target's field until the one before it is set.
    /// </summary>
    /// <remarks>0x0042c980.</remarks>
    void showFields();
    /// <summary>
    /// Port-only (Redux HD): gives each field that shows (<see cref="ObjectiveRowEdit::shownFields"/>) a line of its own,
    /// over the whole width of their area, with the other settings under the last. The original has the three beside each
    /// other.
    /// </summary>
    void placeFields();
    /// <summary>Port-only (Redux HD): how many lines they take, no less than one.</summary>
    size_t fieldLines() const;
    /// <summary>What the row's boxes have, for <see cref="DoDataExchange"/>.</summary>
    void readRow();
    /// <summary>Port-only (Redux HD): shows the objective's other settings (<see cref="objectiveSettingsText"/>).</summary>
    void showSettings();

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
    std::vector<std::unique_ptr<ParameterField>> fields;
    /// <summary>
    /// The row: the map's objective it shows (+0x19c), the copy being edited (+0x1a0) and whether it is the first (+0x1a5).
    /// </summary>
    ObjectiveRowEdit& row;
    /// <summary>Whether it is a match map's (+0x1a4: whether the unit kinds are left out).</summary>
    bool isMatch;
    std::function<void()> _heightChanged;

    DECLARE_MESSAGE_MAP()
};
