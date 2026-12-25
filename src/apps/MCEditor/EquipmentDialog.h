#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "MissionForceEdit.h"
#include "SearchList.h"

/// <summary>
/// Port-only (Redux HD): a unit's own weapons and sensors in place of its type's: what it has, and the parts it can take,
/// with a search. It says the tons that are left as they change, and closes with OK only on what the unit can have.
/// </summary>
class EquipmentDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_EQUIPMENT_DIALOG
    };

    /// <summary>
    /// The equipment <paramref name="equipment"/> (none: as it comes) of <paramref name="units"/> units of
    /// <paramref name="type"/>, which <paramref name="stock"/> knows for as long as the box is there.
    /// </summary>
    EquipmentDialog(MissionStock& stock, const std::string& type, std::optional<std::vector<MCNamedCount>> equipment,
                    size_t units, CWnd* pParent);

    /// <summary>What the unit has, once OK closes the box; none for what its type comes with.</summary>
    std::optional<std::vector<MCNamedCount>> equipment() const { return _edit.equipment(); }
    /// <summary>Whether that's something else than it had as the box opened.</summary>
    bool isChanged() const { return _edit.equipment() != _before; }

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;

    afx_msg void OnSearchChanged();
    /// <summary>A line of either list was picked: enables what can be done with it.</summary>
    afx_msg void OnPicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnPartDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key takes one off the unit.</summary>
    afx_msg void OnUnitKey(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnAdd();
    afx_msg void OnTakeOff();
    afx_msg void OnStock();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Lists what the unit has, says what's left and what's wrong, and enables what can be done.</summary>
    void showUnit();
    void enableButtons();

    EquipmentEdit _edit;
    std::optional<std::vector<MCNamedCount>> _before;
    std::string _type;
    size_t _units;
    SearchList _has;
    SearchList _parts;
};
