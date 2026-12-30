#include "stdafx.h"
#include "SalvageDialog.h"

#include "MissionForceText.h"
#include "mission/MCMissionSource.h"

#include <utility>

namespace
{
    constexpr SearchList::Column SALVAGE_COLUMNS[] = {{.title = IDS_COLUMN_PART, .share = 3},
                                                      {.title = IDS_COLUMN_NUMBER, .share = 1}};
    constexpr SearchList::Column PART_COLUMNS[] = {{.title = IDS_COLUMN_PART}};
}

SalvageDialog::SalvageDialog(std::string type, const std::vector<MCNamedCount>& salvage, CWnd* pParent)
    : ThingsDialog(IDD, ForceEdit({.Units = {}, .Pilots = {}, .Parts = salvage}, MCMissionLimit::Salvage), partThings,
                   SALVAGE_COLUMNS, PART_COLUMNS, pParent)
    , _type(std::move(type))
{
}

BOOL SalvageDialog::OnInitDialog()
{
    SetWindowText(salvageTitle(_type));
    return ThingsDialog::OnInitDialog();
}
