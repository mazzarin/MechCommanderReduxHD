#include "stdafx.h"
#include "StartingForceDialog.h"

#include "DialogLayout.h"
#include "EquipmentDialog.h"
#include "MissionForceText.h"

namespace
{
    constexpr SearchList::Column FORCE_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 5},
                                                    {.title = IDS_COLUMN_NUMBER, .share = 2},
                                                    {.title = IDS_COLUMN_EQUIPMENT, .share = 3}};
    constexpr SearchList::Column THING_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 2},
                                                    {.title = IDS_COLUMN_KIND, .share = 1}};
}

StartingForceDialog::StartingForceDialog(const MCMissionForce& force, CWnd* pParent)
    : ThingsDialog(IDD, ForceEdit(force), forceThings, FORCE_COLUMNS, THING_COLUMNS, pParent)
{
}

BEGIN_MESSAGE_MAP(StartingForceDialog, ThingsDialog)
ON_NOTIFY(NM_DBLCLK, IDC_FORCE_LIST, &StartingForceDialog::OnLineDoubleClicked)
ON_BN_CLICKED(IDC_EQUIPMENT, &StartingForceDialog::OnEquipment)
END_MESSAGE_MAP()

void StartingForceDialog::showCount()
{
    SetDlgItemText(IDC_FORCE_UNITS, forceUnitsText(_edit));
    const std::string mistake = _edit.mistake();
    SetDlgItemText(IDC_FORCE_MISTAKE, mistake.c_str());
    DialogLayout::enableButton(*this, IDOK, mistake.empty(), _lines);
}

void StartingForceDialog::showLine()
{
    ThingsDialog::showLine();
    const std::optional<size_t> line = _lines.picked();
    DialogLayout::enableButton(*this, IDC_EQUIPMENT, line.has_value() && _edit.unitOf(*line) != nullptr, _lines);
}

void StartingForceDialog::OnLineDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    OnEquipment();
    *pResult = 0;
}

void StartingForceDialog::OnEquipment()
{
    const std::optional<size_t> line = _lines.picked();
    const MCStartingUnit* unit = line.has_value() ? _edit.unitOf(*line) : nullptr;

    if (unit == nullptr)
    {
        return;
    }

    EquipmentDialog dialog(_stock, unit->Type, unit->Equipment, static_cast<size_t>(unit->Number), this);

    if (dialog.DoModal() == IDOK)
    {
        _edit.setEquipment(*line, dialog.equipment());
        showGiven();
    }
}
