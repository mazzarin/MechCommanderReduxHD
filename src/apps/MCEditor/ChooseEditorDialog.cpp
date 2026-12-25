#include "stdafx.h"
#include "ChooseEditorDialog.h"
#include "EditorTheme.h"
#include "EditorUtil.h"
#include "resource.h"

ChooseEditorDialog::ChooseEditorDialog(MissionRecordSet* missions, CWnd* pParent)
    : CDialog(IDD, pParent), _missions(missions), _logo(Thumbnail::fromResource(IDB_CHOOSE_EDITOR))
{
}

BEGIN_MESSAGE_MAP(ChooseEditorDialog, CDialog)
ON_WM_DRAWITEM()
ON_BN_CLICKED(IDC_MULTIPLAYER_MISSION_EDITOR, &ChooseEditorDialog::OnMultiplayerMissionEditor)
ON_BN_CLICKED(IDC_SOLO_MISSION_EDITOR, &ChooseEditorDialog::OnSoloMissionEditor)
END_MESSAGE_MAP()

BOOL ChooseEditorDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CString title;
    title.LoadString(IDS_EDITOR_NAME);
    SetWindowText(title);
    return TRUE;
}

void ChooseEditorDialog::OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    if (nIDCtl != IDC_EDITOR_LOGO)
    {
        CDialog::OnDrawItem(nIDCtl, lpDrawItemStruct);
        return;
    }

    const EditorTheme& theme = EditorTheme::get();
    fillRect(lpDrawItemStruct->hDC, lpDrawItemStruct->rcItem, theme.colors().bar);
    _logo.draw(lpDrawItemStruct->hDC, lpDrawItemStruct->rcItem,
               static_cast<float>(theme.scaled(USER_DEFAULT_SCREEN_DPI)) / static_cast<float>(USER_DEFAULT_SCREEN_DPI),
               true);
}

void ChooseEditorDialog::OnMultiplayerMissionEditor()
{
    EndDialog(EDITOR_MULTIPLAYER);
}

void ChooseEditorDialog::OnSoloMissionEditor()
{
    EndDialog(EDITOR_SOLO);
}
