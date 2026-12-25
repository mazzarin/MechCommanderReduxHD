#pragma once

#include <vector>

#include "MissionForceEdit.h"
#include "MissionStock.h"
#include "NumberField.h"
#include "SearchList.h"

/// <summary>
/// Port-only (Redux HD): Mission > Starting Force of a solo mission: the units, pilots and parts its player starts with,
/// how many of each and a unit's equipment, and all there are to add, with a search.
/// </summary>
class StartingForceDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_STARTING_FORCE_DIALOG
    };

    StartingForceDialog(const MCMissionForce& force, CWnd* pParent);

    /// <summary>The force, once OK closes the box.</summary>
    const MCMissionForce& force() const { return _edit.force(); }

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Closes the box; with the number field left without one, shows the number it has instead.</summary>
    void OnOK() override;

    afx_msg void OnSearchChanged();
    afx_msg void OnThingPicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnThingDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLinePicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>A double-click on a unit of the force opens its equipment.</summary>
    afx_msg void OnLineDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key removes the line.</summary>
    afx_msg void OnLineKey(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnAdd();
    afx_msg void OnRemove();
    afx_msg void OnNumberChanged();
    /// <summary>The number field without a number shows the line's again as the keys leave it.</summary>
    afx_msg void OnNumberLeft();
    afx_msg void OnEquipment();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>A line's columns: its name, how many, and whether a unit has its type's equipment.</summary>
    std::vector<CString> textsOf(size_t line) const;
    /// <summary>Lists the force, and says how many units it has and what's wrong.</summary>
    void showForce();
    void showCount();
    /// <summary>Shows the picked line's number, and enables what can be done with it.</summary>
    void showLine();

    MissionStock _stock;
    std::vector<ForceThing> _things;
    ForceEdit _edit;
    SearchList _lines;
    SearchList _thingList;
    NumberField _number;
};
