#include "stdafx.h"
#include "CampaignWriteDialog.h"

#include "EditorTheme.h"
#include "resource.h"

#include <uxtheme.h>

#include <utility>

namespace
{
    constexpr UINT_PTR UPDATE_TIMER = 1;
    constexpr UINT UPDATE_INTERVAL = 100;
    /// <summary>The whole of the bar.</summary>
    constexpr int WHOLE = 1000;
}

CampaignWriteDialog::CampaignWriteDialog(std::string name, std::vector<std::string> toBuild, MapPackAsked asked,
                                         std::filesystem::path to, CWnd* pParent)
    : CDialog(IDD, pParent), _write(std::move(name), std::move(toBuild), std::move(asked), std::move(to))
{
}

BEGIN_MESSAGE_MAP(CampaignWriteDialog, CDialog)
ON_WM_TIMER()
END_MESSAGE_MAP()

void CampaignWriteDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_CAMPAIGN_PART, _part);
}

BOOL CampaignWriteDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    // The system's own bar takes no colours.
    ::SetWindowTheme(_part.m_hWnd, L"", L"");
    _part.SetBarColor(EditorTheme::get().colors().accent);
    _part.SetBkColor(EditorTheme::get().colors().field);
    _part.SetRange32(0, WHOLE);
    showStep();
    SetTimer(UPDATE_TIMER, UPDATE_INTERVAL, nullptr);
    // Not to Cancel, its only button, which a key still down from the box before would press.
    _part.SetFocus();
    return FALSE;
}

void CampaignWriteDialog::showStep()
{
    CString shown;
    GetDlgItemText(IDC_CAMPAIGN_STEP, shown);

    if (const CString step = _write.stepText(); step != shown)
    {
        SetDlgItemText(IDC_CAMPAIGN_STEP, step);
    }

    _part.SetPos(static_cast<int>(_write.part() * WHOLE));
}

void CampaignWriteDialog::OnTimer([[maybe_unused]] UINT_PTR nIDEvent)
{
    _write.update();

    if (_write.isDone())
    {
        KillTimer(UPDATE_TIMER);
        EndDialog(_write.isWritten() ? IDOK : IDCANCEL);
        return;
    }

    showStep();
}

void CampaignWriteDialog::OnCancel()
{
    // It closes once the step it's on is done, which is never left half done.
    _write.cancel();
    GetDlgItem(IDCANCEL)->EnableWindow(FALSE);
}
