#include "stdafx.h"
#include "SingleView.h"
#include "DreditorDoc.h"
#include "EditorMap.h"
#include "MainFrame.h"
#include "ObjectivesTeamDialog.h"
#include "DistributionDialog.h"
#include "EditorText.h"
#include "MissionForce.h"
#include "MissionForceAction.h"
#include "MissionRecordSet.h"
#include "SettingsPlayerDialog.h"
#include "ShopDialog.h"
#include "StartingForceDialog.h"
#include "UndoList.h"
#include "ValueDialog.h"
#include "resource.h"
#include "EditorFiles.h"

IMPLEMENT_DYNCREATE(SingleView, DreditorView)

SingleView::SingleView() = default;

bool SingleView::askValue(UINT& value, UINT command, UINT low, UINT high)
{
    ValueDialog dialog(ValueDialog::commandTitle(command), false, low, high, ValueDialog::NO_RANGE,
                       ValueDialog::NO_RANGE, this);
    dialog.first = value;

    if (dialog.DoModal() != IDOK)
    {
        return false;
    }

    value = dialog.first;
    return true;
}

CMenu* SingleView::popupMenu(EditorObject* object, CMenu& menu)
{
    return loadPopupMenu(object, menu, IDR_MISSION_POPUP, IDR_BUILDING_POPUP);
}

BEGIN_MESSAGE_MAP(SingleView, DreditorView)
ON_COMMAND(ID_MISSION_OBJECTIVES_TEAM_1, &SingleView::OnMissionObjectivesTeam1)
ON_COMMAND(ID_MISSION_SETTINGS_TEAM_1, &SingleView::OnMissionSettingsTeam1)
ON_COMMAND(ID_MISSION_STARTING_FORCE, &SingleView::OnMissionStartingForce)
ON_COMMAND(ID_MISSION_SHOP, &SingleView::OnMissionShop)
ON_COMMAND(ID_FILE_WRITE_DISTRIBUTION_FILE_DPK, &SingleView::OnFileWriteDistributionFileDpk)
END_MESSAGE_MAP()

void SingleView::OnMissionObjectivesTeam1()
{
    delete objectivesDialog;
    objectivesDialog = new ObjectivesTeamDialog(*map(), *m_pDocument, this, false, false);

    // The dialog is titled as the menu command, without its '&'.
    CString title = MainFrame::commandText(ID_MISSION_OBJECTIVES_TEAM_1);
    title.Remove('&');
    objectivesDialog->Create(ObjectivesTeamDialog::IDD, this);
    objectivesDialog->SetWindowText(title);
    pickingForUnit = false;
}

void SingleView::OnMissionSettingsTeam1()
{
    auto& singleMap = static_cast<SingleMap&>(*map());
    MissionSettings settings = singleMap.settings();
    SettingsPlayerDialog dialog(singleMap.missionText, settings, false, IDS_SETTINGS, this, true);

    const bool accepted = dialog.DoModal() == IDOK;

    if (accepted)
    {
        singleMap.setSettings(settings);
    }

    // EB-155 fixed: the original marks the mission changed whatever is pressed.
    if (accepted || dialog.isBriefingChanged())
    {
        m_pDocument->SetModifiedFlag(TRUE);
    }
}

void SingleView::changeStart(const MCMissionForce& force, const MCMissionShop& shop, UINT name)
{
    auto& singleMap = static_cast<SingleMap&>(*map());

    if (force == singleMap.force && shop == singleMap.shop)
    {
        return;
    }

    auto action = std::make_unique<SoloStartAction>(static_cast<LPCTSTR>(resourceText(name)), singleMap);
    singleMap.force = force;
    singleMap.shop = shop;
    undoList->push(action.release());
}

void SingleView::OnMissionStartingForce()
{
    const auto& singleMap = static_cast<const SingleMap&>(*map());

    if (StartingForceDialog dialog(singleMap.force, this); dialog.DoModal() == IDOK)
    {
        changeStart(dialog.force(), singleMap.shop, IDS_STARTING_FORCE);
    }
}

void SingleView::OnMissionShop()
{
    const auto& singleMap = static_cast<const SingleMap&>(*map());

    if (ShopDialog dialog(singleMap.shop, singleMap.baseShop(), this); dialog.DoModal() == IDOK)
    {
        changeStart(singleMap.force, dialog.shop(), IDS_SHOP);
    }
}

void SingleView::OnFileWriteDistributionFileDpk()
{
    writeDistributionFile(*this, *static_cast<DreditorDoc*>(m_pDocument));
}
