#include "stdafx.h"
#include "ObjectiveMoreDialog.h"
#include "resource.h"

namespace
{
    /// <summary>The caption of the dialogs' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = IDS_MCEDITOR;
    /// <summary>The type list's first line, and what it is there.</summary>
    const char* const ANY_TYPE = "Any";
    inline constexpr int ANY_TYPE_LINE = 0;

    /// <summary>
    /// Fills <paramref name="list"/> with <paramref name="words"/>, a line each by its value, and picks
    /// <paramref name="value"/>'s.
    /// </summary>
    void fillWords(CComboBox& list, const std::vector<ObjectiveMoreEdit::Word>& words, int32_t value)
    {
        for (const ObjectiveMoreEdit::Word& word : words)
        {
            const int line = list.AddString(word.name);
            list.SetItemData(line, static_cast<DWORD_PTR>(word.value));

            if (word.value == value)
            {
                list.SetCurSel(line);
            }
        }
    }

    /// <summary>The value of <paramref name="list"/>'s picked line; <paramref name="other"/> when none is.</summary>
    int32_t valueOf(const CComboBox& list, int32_t other)
    {
        const int line = list.GetCurSel();
        return line != CB_ERR ? static_cast<int32_t>(list.GetItemData(line)) : other;
    }
}

ObjectiveMoreDialog::ObjectiveMoreDialog(Objective& objective, bool isMatch, CWnd* pParent)
    : CDialog(IDD, pParent), _edit(objective, isMatch)
{
}

BEGIN_MESSAGE_MAP(ObjectiveMoreDialog, CDialog)
ON_CBN_SELCHANGE(IDC_OBJECTIVE_UNIT_TYPE, &ObjectiveMoreDialog::OnChoice)
ON_CBN_SELCHANGE(IDC_OBJECTIVE_WHO, &ObjectiveMoreDialog::OnChoice)
END_MESSAGE_MAP()

void ObjectiveMoreDialog::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_OBJECTIVE_UNIT_TYPE, _typeList);
    DDX_Control(pDX, IDC_OBJECTIVE_FORCE, _forceList);
    DDX_Control(pDX, IDC_OBJECTIVE_WHO, _whoList);
}

BOOL ObjectiveMoreDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    SetWindowText(_edit.title());
    _typeList.AddString(ANY_TYPE);
    _typeList.SetCurSel(ANY_TYPE_LINE);

    for (const CString& name : _edit.unitTypes())
    {
        const int line = _typeList.AddString(name);

        if (name == _edit.unitType)
        {
            _typeList.SetCurSel(line);
        }
    }

    fillWords(_forceList, _edit.forces(), _edit.force);
    fillWords(_whoList, _edit.movers(), _edit.who);

    const auto show = [this](int control, const CString& text, Setting setting)
    {
        SetDlgItemText(control, text);
        static_cast<CEdit*>(GetDlgItem(control))->SetLimitText(static_cast<UINT>(ObjectiveMoreEdit::longest(setting)));
    };

    show(IDC_OBJECTIVE_NUMBER, _edit.number, Setting::Number);
    show(IDC_OBJECTIVE_RADIUS, _edit.radius, Setting::Radius);
    show(IDC_OBJECTIVE_REWARD, _edit.reward, Setting::Reward);
    show(IDC_OBJECTIVE_TIME, _edit.timeLimit, Setting::TimeLimit);
    CheckDlgButton(IDC_OBJECTIVE_WITHDRAWN, _edit.withdrawnCount ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_OBJECTIVE_CLEAR, _edit.clearOfEnemies ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_OBJECTIVE_ENDS, _edit.endsWithPrimaries ? BST_CHECKED : BST_UNCHECKED);
    offer(IDC_OBJECTIVE_NUMBER_LABEL, Setting::Number);
    offer(IDC_OBJECTIVE_NUMBER, Setting::Number);
    offer(IDC_OBJECTIVE_UNIT_TYPE_LABEL, Setting::UnitType);
    offer(IDC_OBJECTIVE_UNIT_TYPE, Setting::UnitType);
    offer(IDC_OBJECTIVE_FORCE_LABEL, Setting::Force);
    offer(IDC_OBJECTIVE_FORCE, Setting::Force);
    offer(IDC_OBJECTIVE_WHO_LABEL, Setting::Who);
    offer(IDC_OBJECTIVE_WHO, Setting::Who);
    offer(IDC_OBJECTIVE_RADIUS_LABEL, Setting::Radius);
    offer(IDC_OBJECTIVE_RADIUS, Setting::Radius);
    offer(IDC_OBJECTIVE_REWARD_LABEL, Setting::Reward);
    offer(IDC_OBJECTIVE_REWARD, Setting::Reward);
    offer(IDC_OBJECTIVE_ENDS, Setting::EndsWithPrimaries);
    OnChoice();
    return TRUE;
}

void ObjectiveMoreDialog::offer(int control, Setting setting)
{
    GetDlgItem(control)->EnableWindow(_edit.offers(setting) ? TRUE : FALSE);
}

void ObjectiveMoreDialog::OnChoice()
{
    _edit.unitType = typeChosen();
    _edit.who = valueOf(_whoList, _edit.who);
    offer(IDC_OBJECTIVE_WITHDRAWN, Setting::Withdrawn);
    offer(IDC_OBJECTIVE_CLEAR, Setting::Clear);
}

void ObjectiveMoreDialog::OnOK()
{
    const auto isChecked = [this](int control) { return IsDlgButtonChecked(control) != BST_UNCHECKED; };
    GetDlgItemText(IDC_OBJECTIVE_NUMBER, _edit.number);
    GetDlgItemText(IDC_OBJECTIVE_RADIUS, _edit.radius);
    GetDlgItemText(IDC_OBJECTIVE_TIME, _edit.timeLimit);
    GetDlgItemText(IDC_OBJECTIVE_REWARD, _edit.reward);
    _edit.unitType = typeChosen();
    _edit.force = valueOf(_forceList, _edit.force);
    _edit.who = valueOf(_whoList, _edit.who);
    _edit.withdrawnCount = isChecked(IDC_OBJECTIVE_WITHDRAWN);
    _edit.clearOfEnemies = isChecked(IDC_OBJECTIVE_CLEAR);
    _edit.endsWithPrimaries = isChecked(IDC_OBJECTIVE_ENDS);

    if (!_edit.save())
    {
        CString message;
        message.LoadString(IDS_OBJECTIVE_TIME);
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        MessageBox(message, caption, MB_OK);
        GotoDlgCtrl(GetDlgItem(IDC_OBJECTIVE_TIME));
        return;
    }

    EndDialog(IDOK);
}

CString ObjectiveMoreDialog::typeChosen() const
{
    CString type;

    if (const int line = _typeList.GetCurSel(); line > ANY_TYPE_LINE)
    {
        _typeList.GetLBText(line, type);
    }

    return type;
}
