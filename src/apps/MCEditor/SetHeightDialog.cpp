#include "stdafx.h"
#include "SetHeightDialog.h"
#include "DialogTheme.h"
#include "EditorText.h"
#include "resource.h"

#include <format>

namespace
{
    /// <summary>RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW.</summary>
    inline constexpr UINT REDRAW_NOW = 0x121;
}

SetHeightDialog::SetHeightDialog(EditorMap& map, CWnd* pParent) : CDialog(IDD, pParent), edit(map)
{
}

BEGIN_MESSAGE_MAP(SetHeightDialog, CDialog)
ON_BN_CLICKED(IDC_APPLY, &SetHeightDialog::OnApply)
END_MESSAGE_MAP()

BOOL SetHeightDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    SetDlgItemText(IDC_HEIGHT, std::format("{}", edit.height()).c_str());
    return TRUE;
}

bool SetHeightDialog::takeHeight()
{
    CString typed;
    GetDlgItemText(IDC_HEIGHT, typed);
    const std::optional<CString> refusal = edit.take(typed);

    if (refusal.has_value())
    {
        showMessageBox(*refusal, resourceText(IDS_MCEDITOR), MB_OK | MB_ICONEXCLAMATION);
        GotoDlgCtrl(GetDlgItem(IDC_HEIGHT));
    }

    return !refusal.has_value();
}

bool SetHeightDialog::applyHeight()
{
    const CWaitCursor wait;
    const bool isDone = edit.apply();
    ::RedrawWindow(::GetParent(m_hWnd), nullptr, nullptr, REDRAW_NOW);
    return isDone;
}

void SetHeightDialog::OnApply()
{
    takeHeight();
    applyHeight();
}

void SetHeightDialog::OnOK()
{
    if (takeHeight() && applyHeight())
    {
        edit.keep();
        CDialog::OnOK();
    }
}

void SetHeightDialog::OnCancel()
{
    edit.takeBack();
    ::RedrawWindow(::GetParent(m_hWnd), nullptr, nullptr, REDRAW_NOW);
    CDialog::OnCancel();
}
