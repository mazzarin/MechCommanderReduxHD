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

bool SetHeightDialog::applyHeight()
{
    CString typed;
    GetDlgItemText(IDC_HEIGHT, typed);
    std::expected<bool, CString> isDone = false;

    {
        const CWaitCursor wait;
        isDone = edit.apply(typed);
        ::RedrawWindow(::GetParent(m_hWnd), nullptr, nullptr, REDRAW_NOW);
    }

    if (!isDone.has_value())
    {
        showMessageBox(isDone.error(), resourceText(IDS_MCEDITOR), MB_OK | MB_ICONEXCLAMATION);
        GotoDlgCtrl(GetDlgItem(IDC_HEIGHT));
    }

    return isDone.value_or(false);
}

void SetHeightDialog::OnApply()
{
    applyHeight();
}

void SetHeightDialog::OnOK()
{
    if (applyHeight())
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
