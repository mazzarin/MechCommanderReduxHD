#include "stdafx.h"
#include "DropZoneSettingsDialog.h"
#include "DialogLayout.h"

DropZoneSettingsDialog::DropZoneSettingsDialog(EditorMap& map, CWnd* pParent) : CDialog(IDD, pParent), _edit(map)
{
}

void DropZoneSettingsDialog::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_DROP_ZONE_FACING, _facingList);
    DDX_Control(pDX, IDC_DROP_ZONE_SQUARE, _squareList);
}

BOOL DropZoneSettingsDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    SetWindowText(_edit.title());
    DialogLayout::fillList(_facingList, DropZoneSettingsEdit::directions(), _edit.facing);
    DialogLayout::fillList(_squareList, DropZoneSettingsEdit::directions(), _edit.square);
    SetDlgItemText(IDC_DROP_ZONE_HELP, DropZoneSettingsEdit::help());
    return TRUE;
}

void DropZoneSettingsDialog::OnOK()
{
    _edit.facing = _facingList.GetCurSel();
    _edit.square = _squareList.GetCurSel();
    _edit.accept();
    EndDialog(IDOK);
}
