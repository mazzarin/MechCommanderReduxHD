#include "stdafx.h"
#include "BuildingSettingsDialog.h"
#include "DialogLayout.h"
#include "EditorText.h"
#include "MissionForceText.h"
#include "SalvageDialog.h"

#include <initializer_list>

BuildingSettingsDialog::BuildingSettingsDialog(EditorMap& map, EditorObject& building, CWnd* pParent)
    : CDialog(IDD, pParent), _edit(map, building)
{
}

BEGIN_MESSAGE_MAP(BuildingSettingsDialog, CDialog)
ON_EN_CHANGE(IDC_BUILDING_NAME, &BuildingSettingsDialog::OnNameChanged)
ON_CBN_SELCHANGE(IDC_BUILDING_GAME_NAME, &BuildingSettingsDialog::OnGameNamePicked)
ON_BN_CLICKED(IDC_BUILDING_SALVAGE_EDIT, &BuildingSettingsDialog::OnSalvage)
END_MESSAGE_MAP()

void BuildingSettingsDialog::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_BUILDING_GAME_NAME, _gameNameList);
    DDX_Control(pDX, IDC_BUILDING_ANIMATION, _animationList);
}

BOOL BuildingSettingsDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    SetWindowText(_edit.title());
    static_cast<CEdit*>(GetDlgItem(IDC_BUILDING_NAME))
        ->SetLimitText(static_cast<UINT>(BuildingSettingsEdit::LONGEST_NAME));
    DialogLayout::fillList(_gameNameList, _edit.gameNames(), _edit.gameName());
    DialogLayout::fillList(_animationList, _edit.animations(), _edit.animation);
    SetDlgItemText(IDC_BUILDING_NAME, _edit.name);
    SetDlgItemText(IDC_BUILDING_SALVAGE, salvageText(_edit.salvage));

    const auto offer = [this](std::initializer_list<int> controls, bool isOffered)
    {
        for (const int control : controls)
        {
            GetDlgItem(control)->EnableWindow(isOffered ? TRUE : FALSE);
        }
    };

    offer({IDC_BUILDING_NAME_LABEL, IDC_BUILDING_NAME}, _edit.hasName());
    offer({IDC_BUILDING_GAME_NAME_LABEL, IDC_BUILDING_GAME_NAME}, _edit.hasGameNames());
    offer({IDC_BUILDING_ANIMATION_LABEL, IDC_BUILDING_ANIMATION}, _edit.hasAnimations());
    offer({IDC_BUILDING_SALVAGE_LABEL, IDC_BUILDING_SALVAGE, IDC_BUILDING_SALVAGE_EDIT}, _edit.hasSalvage());
    return TRUE;
}

void BuildingSettingsDialog::OnNameChanged()
{
    GetDlgItemText(IDC_BUILDING_NAME, _edit.name);
    _gameNameList.SetCurSel(_edit.gameName());
}

void BuildingSettingsDialog::OnGameNamePicked()
{
    _edit.chooseGameName(_gameNameList.GetCurSel());
    SetDlgItemText(IDC_BUILDING_NAME, _edit.name);
}

void BuildingSettingsDialog::OnSalvage()
{
    if (SalvageDialog dialog(_edit.typeName(), _edit.salvage, this); dialog.DoModal() == IDOK)
    {
        _edit.salvage = dialog.salvage();
        SetDlgItemText(IDC_BUILDING_SALVAGE, salvageText(_edit.salvage));
    }
}

void BuildingSettingsDialog::OnOK()
{
    GetDlgItemText(IDC_BUILDING_NAME, _edit.name);
    _edit.animation = _animationList.GetCurSel();

    if (const CString wrong = _edit.accept(); !wrong.IsEmpty())
    {
        MessageBox(wrong, resourceText(IDS_MCEDITOR), MB_OK);
        GotoDlgCtrl(GetDlgItem(IDC_BUILDING_NAME));
        return;
    }

    EndDialog(IDOK);
}
