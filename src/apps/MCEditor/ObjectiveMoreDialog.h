#pragma once

#include "ObjectiveEdit.h"

/// <summary>
/// Port-only (Redux HD): the IDD_OBJECTIVE_MORE_DIALOG box, behind a row's More in the Objectives box: how many an
/// objective is about, of what type or force, its time limit, its reward and the rest (ObjectiveSettings.h), in the words
/// of a mission's text. What its kind hasn't is grey (<see cref="ObjectiveMoreEdit"/>).
/// </summary>
class ObjectiveMoreDialog : public CDialog
{
public:
    enum
    {
        IDD = IDD_OBJECTIVE_MORE_DIALOG
    };

    /// <summary>
    /// The settings of <paramref name="objective"/>, which OK changes, in a match map when <paramref name="isMatch"/>.
    /// </summary>
    ObjectiveMoreDialog(Objective& objective, bool isMatch, CWnd* pParent);

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    void OnOK() override;

    /// <summary>
    /// Another type of unit, or who the area waits for: greys what doesn't go with it, those that withdrew with a type
    /// and an area clear of enemies with one unit.
    /// </summary>
    afx_msg void OnChoice();

private:
    using Setting = ObjectiveMoreEdit::Setting;

    /// <summary>Enables a control for <paramref name="setting"/>, or not.</summary>
    void offer(int control, Setting setting);
    /// <summary>The type of unit chosen, empty for any.</summary>
    CString typeChosen() const;

    ObjectiveMoreEdit _edit;
    CComboBox _typeList;
    CComboBox _forceList;
    CComboBox _whoList;

    DECLARE_MESSAGE_MAP()
};
