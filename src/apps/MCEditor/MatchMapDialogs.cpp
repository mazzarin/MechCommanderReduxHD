#include "stdafx.h"
#include "MatchMapDialogs.h"
#include "DialogTheme.h"
#include "EditorText.h"
#include "resource.h"

#include <algorithm>

// Port-only (Redux HD): a match map's Mission > Third Side, Time Limit and Match Options (MatchMapDialogs.h).

ThirdSideDialog::ThirdSideDialog(const MCThirdSide& start, CWnd* pParent)
    : CDialog(IDD, pParent), side(start), _name(start.Name.c_str()), _fights(thirdSideFights(start))
{
}

void ThirdSideDialog::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Text(pDX, IDC_THIRD_SIDE_NAME, _name);
    DDX_Radio(pDX, IDC_THIRD_SIDE_BOTH, _fights);
}

BOOL ThirdSideDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    static_cast<CEdit*>(GetDlgItem(IDC_THIRD_SIDE_NAME))->SetLimitText(static_cast<UINT>(MCThirdSideNameMost));
    return TRUE;
}

void ThirdSideDialog::OnOK()
{
    if (!UpdateData(TRUE))
    {
        return;
    }

    side = thirdSideOf(_name, _fights);
    EndDialog(IDOK);
}

TimeLimitDialog::TimeLimitDialog(long seconds, CWnd* pParent) : CDialog(IDD, pParent), _seconds(seconds)
{
}

BOOL TimeLimitDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CEdit& minutes = *static_cast<CEdit*>(GetDlgItem(IDC_TIME_LIMIT));
    minutes.SetLimitText(TIME_LIMIT_DIGITS);
    minutes.SetWindowText(timeLimitText(_seconds));
    return TRUE;
}

void TimeLimitDialog::OnOK()
{
    CString typed;
    GetDlgItemText(IDC_TIME_LIMIT, typed);
    const std::expected<long, CString> seconds = timeLimitTyped(typed, _seconds);

    if (!seconds.has_value())
    {
        showMessageBox(seconds.error(), resourceText(IDS_MCEDITOR), refusalStyle(seconds.error()));
        GotoDlgCtrl(GetDlgItem(IDC_TIME_LIMIT));
        return;
    }

    _seconds = *seconds;
    EndDialog(IDOK);
}

MatchOptionsDialog::MatchOptionsDialog(const std::vector<MCMapOptionValue>& start, CWnd* pParent)
    : CDialog(IDD, pParent), options(start)
{
}

void MatchOptionsDialog::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);

    for (size_t row = 0; row < _boxes.size(); row++)
    {
        DDX_Control(pDX, IDC_MATCH_OPTION_FIRST + static_cast<int>(row), _boxes[row]);
    }
}

BOOL MatchOptionsDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    const std::vector<MatchOptionRow> rows = matchOptionRows(options);

    for (size_t row = 0; row < rows.size(); row++)
    {
        SetDlgItemText(IDC_MATCH_OPTION_LABEL_FIRST + static_cast<int>(row), rows[row].name);

        for (const CString& choice : rows[row].choices)
        {
            _boxes[row].AddString(choice);
        }

        _boxes[row].SetCurSel(static_cast<int>(rows[row].picked));
    }

    return TRUE;
}

void MatchOptionsDialog::OnOK()
{
    std::vector<size_t> picked;

    for (const CComboBox& box : _boxes)
    {
        // A box with nothing picked leaves its row to the host too.
        picked.push_back(static_cast<size_t>((std::max)(box.GetCurSel(), 0)));
    }

    options = matchOptionsPicked(picked);
    EndDialog(IDOK);
}
