#include "stdafx.h"
#include "ChooseEditorDialog.h"
#include "EditorUtil.h"
#include "resource.h"

namespace
{
    /// <summary>How far past the control's edges the banner is drawn, in pixels.</summary>
    constexpr int BANNER_OVERLAP = 2;
}

ChooseEditorDialog::ChooseEditorDialog(MissionRecordSet* missions, CWnd* pParent)
    : CDialog(IDD, pParent), _missions(missions), _banner(Thumbnail::fromResource(IDB_CHOOSE_EDITOR))
{
}

BEGIN_MESSAGE_MAP(ChooseEditorDialog, CDialog)
ON_WM_DRAWITEM()
ON_BN_CLICKED(IDC_MULTIPLAYER_MISSION_EDITOR, &ChooseEditorDialog::OnMultiplayerMissionEditor)
ON_BN_CLICKED(IDC_SOLO_MISSION_EDITOR, &ChooseEditorDialog::OnSoloMissionEditor)
ON_BN_CLICKED(IDC_CAMPAIGN_EDITOR, &ChooseEditorDialog::OnCampaignEditor)
END_MESSAGE_MAP()

BOOL ChooseEditorDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CString title;
    title.LoadString(IDS_EDITOR_NAME);
    SetWindowText(title);
    fitBanner();
    return TRUE;
}

void ChooseEditorDialog::fitBanner()
{
    if (_banner.isEmpty())
    {
        return;
    }

    CWnd* logo = GetDlgItem(IDC_EDITOR_LOGO);
    CRect banner;
    logo->GetWindowRect(&banner);
    const int height = MulDiv(banner.Width(), _banner.size().cy, _banner.size().cx);
    const int up = banner.Height() - height;
    logo->SetWindowPos(nullptr, 0, 0, banner.Width(), height, SWP_NOMOVE | SWP_NOZORDER);

    for (const int id : {IDC_MULTIPLAYER_MISSION_EDITOR, IDC_SOLO_MISSION_EDITOR, IDC_CAMPAIGN_EDITOR, IDCANCEL})
    {
        CWnd* button = GetDlgItem(id);
        CRect place;
        button->GetWindowRect(&place);
        ScreenToClient(&place);
        button->SetWindowPos(nullptr, place.left, place.top - up, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    CRect window;
    GetWindowRect(&window);
    SetWindowPos(nullptr, 0, 0, window.Width(), window.Height() - up, SWP_NOMOVE | SWP_NOZORDER);
    CenterWindow();
}

void ChooseEditorDialog::OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    if (nIDCtl != IDC_EDITOR_LOGO)
    {
        CDialog::OnDrawItem(nIDCtl, lpDrawItemStruct);
        return;
    }

    // Its shape is the control's (fitBanner) but for a pixel's rounding: drawn that much past the edges.
    RECT banner = lpDrawItemStruct->rcItem;
    InflateRect(&banner, BANNER_OVERLAP, BANNER_OVERLAP);
    _banner.draw(lpDrawItemStruct->hDC, banner, 1.0f, true);
}

void ChooseEditorDialog::OnMultiplayerMissionEditor()
{
    EndDialog(EDITOR_MULTIPLAYER);
}

void ChooseEditorDialog::OnSoloMissionEditor()
{
    EndDialog(EDITOR_SOLO);
}

void ChooseEditorDialog::OnCampaignEditor()
{
    EndDialog(EDITOR_CAMPAIGN);
}
