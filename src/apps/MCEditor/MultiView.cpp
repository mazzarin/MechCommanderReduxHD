#include "stdafx.h"
#include "MultiView.h"
#include "DreditorDoc.h"
#include "DistributionDialog.h"
#include "MatchMapDialogs.h"
#include "MissionDescriptionDialog.h"
#include "MissionForce.h"
#include "MissionSettingsEdit.h"
#include "MultiMap.h"
#include "ObjectivesTeamDialog.h"
#include "ValueDialog.h"
#include "resource.h"
#include "EditorFiles.h"

namespace
{
    /// <summary>Port-only (Redux HD): how the preview starts the game beside the editor.</summary>
    const char* const PREVIEW_COMMAND = "\"%s\" --data \"%s\" --preview-map \"%s\"";
}

IMPLEMENT_DYNCREATE(MultiView, DreditorView)

MultiView::MultiView() = default;

bool MultiView::askValues(UINT& first, UINT& second, UINT command, UINT firstMin, UINT firstMax, UINT secondMin,
                          UINT secondMax)
{
    ValueDialog dialog(ValueDialog::commandTitle(command), true, firstMin, firstMax, secondMin, secondMax, this);
    dialog.first = first;
    dialog.second = second;

    if (dialog.DoModal() != IDOK)
    {
        return false;
    }

    first = dialog.first;
    second = dialog.second;
    return true;
}

CMenu* MultiView::popupMenu(EditorObject* object, CMenu& menu)
{
    return loadPopupMenu(object, menu, IDR_TEAM_MISSION_POPUP, IDR_TEAM_BUILDING_POPUP);
}

BEGIN_MESSAGE_MAP(MultiView, DreditorView)
ON_COMMAND(ID_MISSION_OBJECTIVES_TEAM_1, &MultiView::OnMissionObjectivesTeam1)
ON_UPDATE_COMMAND_UI(ID_MISSION_DROP_ZONES_TEAM_2, &MultiView::OnUpdateMissionDropZonesTeam2)
ON_COMMAND(ID_MISSION_OBJECTIVES_TEAM_2, &MultiView::OnMissionObjectivesTeam2)
ON_COMMAND(ID_MISSION_SETTINGS_TEAM_1, &MultiView::OnMissionSettingsTeam1)
ON_COMMAND(ID_MISSION_SETTINGS_TEAM_2, &MultiView::OnMissionSettingsTeam2)
ON_COMMAND(ID_MISSION_DROP_ZONES_TEAM_2, &MultiView::OnMissionDropZonesTeam2)
ON_COMMAND(ID_MISSION_DESCRIPTION, &MultiView::OnMissionDescription)
ON_COMMAND(ID_FILE_WRITE_DISTRIBUTION_FILE_DPK, &MultiView::OnFileWriteDistributionFileDpk)
ON_COMMAND(ID_MISSION_THIRD_SIDE, &MultiView::OnMissionThirdSide)
ON_COMMAND(ID_MISSION_TIME_LIMIT, &MultiView::OnMissionTimeLimit)
ON_COMMAND(ID_MISSION_MATCH_OPTIONS, &MultiView::OnMissionMatchOptions)
ON_COMMAND(ID_MISSION_PREVIEW, &MultiView::OnMissionPreview)
ON_UPDATE_COMMAND_UI_RANGE(ID_INDICATOR_UNITS, ID_INDICATOR_NEEDS, &MultiView::OnUpdateIndicatorStatus)
END_MESSAGE_MAP()

MultiMap& MultiView::multiMap()
{
    return static_cast<MultiMap&>(*map());
}

void MultiView::OnMissionThirdSide()
{
    ThirdSideDialog dialog(multiMap().thirdSide, this);

    if (dialog.DoModal() == IDOK && putThirdSide(multiMap(), dialog.side))
    {
        m_pDocument->SetModifiedFlag(TRUE);
    }
}

void MultiView::OnMissionTimeLimit()
{
    TimeLimitDialog dialog(multiMap().team1Settings().timeLimit, this);

    if (dialog.DoModal() == IDOK && putTimeLimit(multiMap(), dialog.seconds()))
    {
        m_pDocument->SetModifiedFlag(TRUE);
    }
}

void MultiView::OnMissionMatchOptions()
{
    MatchOptionsDialog dialog(multiMap().matchOptions, this);

    if (dialog.DoModal() == IDOK && putMatchOptions(multiMap(), dialog.options))
    {
        m_pDocument->SetModifiedFlag(TRUE);
    }
}

void MultiView::OnMissionPreview()
{
    auto* const document = static_cast<DreditorDoc*>(m_pDocument);

    if (!document->saveChecked())
    {
        return;
    }

    // The mission's name: the saved map's file name without its folder and extension.
    CString name = document->GetPathName();
    name = name.Mid(name.ReverseFind('\\') + 1);

    if (const int dot = name.ReverseFind('.'); dot != -1)
    {
        name = name.Left(dot);
    }

    const CString game = GameProgram();
    const CString folder = game.Left(game.ReverseFind('\\') + 1);
    CString command;
    command.Format(PREVIEW_COMMAND, static_cast<LPCTSTR>(game), static_cast<LPCTSTR>(EditorDataPath()),
                   static_cast<LPCTSTR>(name));
    STARTUPINFOA startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};

    if (!CreateProcessA(nullptr, command.GetBuffer(), nullptr, nullptr, FALSE, 0, nullptr, folder, &startup, &process))
    {
        command.ReleaseBuffer();
        CString message;
        message.Format(IDS_PREVIEW_NOT_STARTED, static_cast<LPCTSTR>(game));
        CString caption;
        caption.LoadString(IDS_MCEDITOR);
        MessageBox(message, caption, MB_ICONERROR);
        return;
    }

    command.ReleaseBuffer();
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

void MultiView::OnUpdateIndicatorStatus(CCmdUI* pCmdUI)
{
    const MCMapStatus status = MCMapStatusOf(multiMap().contents());

    switch (pCmdUI->m_nID)
    {
        case ID_INDICATOR_UNITS:
            showInPane(pCmdUI, status.Units.c_str());
            break;
        case ID_INDICATOR_TURRETS:
            showInPane(pCmdUI, status.Turrets.c_str());
            break;
        default:
            showInPane(pCmdUI, status.Needs.c_str());
            break;
    }
}

void MultiView::openObjectives(bool team2)
{
    delete objectivesDialog;
    objectivesDialog = new ObjectivesTeamDialog(*map(), *m_pDocument, this, team2, true);
    objectivesDialog->Create(ObjectivesTeamDialog::IDD, this);
    pickingForUnit = false;
}

void MultiView::OnMissionObjectivesTeam1()
{
    openObjectives(false);
}

void MultiView::OnUpdateMissionDropZonesTeam2(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(stateOf(ID_MISSION_DROP_ZONES_TEAM_2).isEnabled);
}

void MultiView::OnMissionObjectivesTeam2()
{
    openObjectives(true);
}

void MultiView::OnMissionSettingsTeam1()
{
    openSettings(false);
}

void MultiView::OnMissionSettingsTeam2()
{
    openSettings(true);
}

void MultiView::OnMissionDropZonesTeam2()
{
    dropZoneCommand(true);
}

void MultiView::OnMissionDescription()
{
    EditorMap& editorMap = *map();
    MissionDescriptionDialog dialog(nullptr);
    dialog.description = editorMap.description;

    if (dialog.DoModal() == IDOK)
    {
        editorMap.description = dialog.description;
        m_pDocument->SetModifiedFlag(TRUE);
    }
}

void MultiView::OnFileWriteDistributionFileDpk()
{
    writeDistributionFile(*this, *static_cast<DreditorDoc*>(m_pDocument));
}
