#pragma once

#include "ThingsDialog.h"
#include "resource.h"

/// <summary>
/// Port-only (Redux HD): Mission > Starting Force of a solo mission: the units, pilots and parts its player starts with,
/// how many of each and a unit's equipment.
/// </summary>
class StartingForceDialog : public ThingsDialog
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

protected:
    /// <summary>A double-click on a unit of the force opens its equipment.</summary>
    afx_msg void OnLineDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnEquipment();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Says how many units the force has and what's wrong.</summary>
    void showCount() override;
    void showLine() override;
};
