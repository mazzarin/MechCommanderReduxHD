#include "stdafx.h"
#include "PlayerBriefingDialog.h"
#include "resource.h"

namespace
{
    /// <summary>The icon the dialog loads.</summary>
    inline constexpr UINT DIALOG_ICON = 0x80;
}

PlayerBriefingDialog::PlayerBriefingDialog(const MissionText& text, CWnd* pParent)
    : CDialog(IDD, pParent), texts(briefingTextsOf(text)), icon(AfxGetApp()->LoadIcon(DIALOG_ICON))
{
}

BEGIN_MESSAGE_MAP(PlayerBriefingDialog, CDialog)
END_MESSAGE_MAP()

void PlayerBriefingDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Text(pDX, IDC_DESCRIPTION, texts.description);
    DDX_Text(pDX, IDC_MISSION_TITLE, texts.missionTitle);
    DDV_MaxChars(pDX, texts.missionTitle, MAX_BRIEFING_TITLE);
    DDX_Text(pDX, IDC_OBJECTIVES, texts.objectives);
    DDX_Text(pDX, IDC_TACTICAL_NOTICES, texts.tacticalNotices);
    DDX_Text(pDX, IDC_TACTICAL_WARNINGS, texts.tacticalWarnings);
}

BOOL PlayerBriefingDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    ModifyStyleEx(WS_EX_APPWINDOW, 0, 0);
    UpdateData(FALSE);
    return TRUE;
}

void PlayerBriefingDialog::OnOK()
{
    UpdateData(TRUE);
    CDialog::OnOK();
}
