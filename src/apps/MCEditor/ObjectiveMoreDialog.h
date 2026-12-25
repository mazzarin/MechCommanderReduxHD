#pragma once

#include <cstdint>

class AreaParameter;
class Objective;

/// <summary>
/// Port-only (Redux HD): the IDD_OBJECTIVE_MORE_DIALOG box, behind a row's More in the Objectives box: how many an
/// objective is about, of what type or force, its time limit, its reward and the rest (ObjectiveSettings.h), in the words
/// of a mission's text. What its kind hasn't is grey.
/// </summary>
class ObjectiveMoreDialog : public CDialog
{
public:
    enum
    {
        IDD = IDD_OBJECTIVE_MORE_DIALOG
    };

    /// <summary>
    /// The settings of <paramref name="objective"/>, which OK changes, in a match map when <paramref name="isMatch"/>: it
    /// has no allies, no types of unit (its players choose theirs) and no rewards.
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
    /// <summary>The objective's area, null for one that has none.</summary>
    AreaParameter* areaOf();
    /// <summary>The number in the box <paramref name="control"/>, 0 when it's empty and at most <paramref name="most"/>.</summary>
    int32_t numberIn(int control, int32_t most);
    /// <summary>Shows <paramref name="number"/> in the box <paramref name="control"/>, nothing for 0.</summary>
    void showNumber(int control, int32_t number);
    /// <summary>The type of unit chosen, empty for any.</summary>
    CString typeChosen() const;

    Objective& _objective;
    bool _isMatch;
    CComboBox _typeList;
    CComboBox _forceList;
    CComboBox _whoList;

    DECLARE_MESSAGE_MAP()
};
