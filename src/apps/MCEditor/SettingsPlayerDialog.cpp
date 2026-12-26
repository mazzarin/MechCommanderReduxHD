#include "stdafx.h"
#include "SettingsPlayerDialog.h"
#include "DialogTheme.h"
#include "EditorText.h"
#include "PlayerBriefingDialog.h"
#include "resource.h"

namespace
{
    /// <summary>A number's box, and its label where it can be hidden with it.</summary>
    struct NumberBox
    {
        SettingNumber number;
        int box;
        int label;
    };

    constexpr NumberBox NUMBER_BOXES[] = {
        {SettingNumber::CameraDrones, IDC_CAMERA_DRONES, IDC_CAMERA_DRONES_LABEL},
        {SettingNumber::DropWeight, IDC_DROP_WEIGHT, 0},
        {SettingNumber::LargeArtillery, IDC_LARGE_ARTILLERY, 0},
        {SettingNumber::ResourcePoints, IDC_RESOURCE_POINTS, 0},
        {SettingNumber::SensorProbes, IDC_SENSOR_PROBES, 0},
        {SettingNumber::SmallArtillery, IDC_SMALL_ARTILLERY, 0},
        {SettingNumber::TimeLimit, IDC_TIME_LIMIT_MIN, IDC_TIME_LIMIT_MIN_LABEL},
    };
}

SettingsPlayerDialog::SettingsPlayerDialog(EditorMap& map, bool isTeam2, CWnd* pParent)
    : CDialog(IDD, pParent), map(map), isTeam2(isTeam2), edit(settingsEditOf(map, isTeam2))
{
}

BEGIN_MESSAGE_MAP(SettingsPlayerDialog, CDialog)
ON_BN_CLICKED(IDC_PLAYER_BRIEFING, &SettingsPlayerDialog::OnPlayerBriefing)
END_MESSAGE_MAP()

BOOL SettingsPlayerDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    for (const NumberBox& shown : NUMBER_BOXES)
    {
        CEdit& box = *static_cast<CEdit*>(GetDlgItem(shown.box));

        if (edit.has(shown.number))
        {
            box.SetLimitText(edit.digits(shown.number));
            box.SetWindowText(edit.text(shown.number));
        }
        else
        {
            box.ShowWindow(SW_HIDE);
            GetDlgItem(shown.label)->ShowWindow(SW_HIDE);
        }
    }

    CheckRadioButton(IDC_IS, IDC_CLAN, edit.isClan() ? IDC_CLAN : IDC_IS);

    if (!edit.hasTechnologyBase())
    {
        for (const int hidden : {IDC_CLAN, IDC_IS, IDC_TECHNOLOGY_BASE})
        {
            GetDlgItem(hidden)->ShowWindow(SW_HIDE);
        }

        closeLastRow();
    }

    SetWindowText(resourceText(settingsTitleOf(map, isTeam2)));
    return TRUE;
}

void SettingsPlayerDialog::closeLastRow()
{
    CRect last;
    GetDlgItem(IDC_CAMERA_DRONES)->GetWindowRect(&last);
    CRect before;
    GetDlgItem(IDC_TIME_LIMIT_MIN)->GetWindowRect(&before);
    const int row = last.top - before.top;

    for (const int button : {IDC_PLAYER_BRIEFING, IDOK, IDCANCEL})
    {
        CRect rect;
        GetDlgItem(button)->GetWindowRect(&rect);
        ScreenToClient(&rect);
        GetDlgItem(button)->SetWindowPos(nullptr, rect.left, rect.top - row, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    CRect window;
    GetWindowRect(&window);
    SetWindowPos(nullptr, 0, 0, window.Width(), window.Height() - row, SWP_NOMOVE | SWP_NOZORDER);
}

void SettingsPlayerDialog::OnOK()
{
    for (const NumberBox& shown : NUMBER_BOXES)
    {
        CString typed;
        GetDlgItemText(shown.box, typed);

        if (!edit.has(shown.number))
        {
            continue;
        }

        if (const std::optional<CString> refusal = edit.take(shown.number, typed); refusal.has_value())
        {
            showMessageBox(*refusal, resourceText(IDS_MCEDITOR), MB_OK | MB_ICONEXCLAMATION);
            GotoDlgCtrl(GetDlgItem(shown.box));
            return;
        }
    }

    edit.setClan(IsDlgButtonChecked(IDC_CLAN) == BST_CHECKED);
    putSettings(map, isTeam2, edit.settings());
    EndDialog(IDOK);
}

void SettingsPlayerDialog::OnPlayerBriefing()
{
    // EB-141 fixed: the original gives the briefing this dialog's owner, which is let go when it closes: the main window
    // could then be closed under the settings still open, and the editor crashed.
    PlayerBriefingDialog dialog(briefingOf(map, isTeam2), this);

    if (dialog.DoModal() == IDOK)
    {
        putBriefing(briefingOf(map, isTeam2), dialog.briefing());
        briefingChanged = true;
    }
}
