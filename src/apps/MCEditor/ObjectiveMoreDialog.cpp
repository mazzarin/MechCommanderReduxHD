#include "stdafx.h"
#include "ObjectiveMoreDialog.h"
#include "Objective.h"
#include "ObjectiveSettings.h"
#include "Parameter.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace
{
    /// <summary>The caption of the dialogs' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = IDS_MCEDITOR;
    /// <summary>The type list's first line, and what it is there.</summary>
    const char* const ANY_TYPE = "Any";
    inline constexpr int ANY_TYPE_LINE = 0;
    /// <summary>The number's, the radius's, the time's ("99:59") and the reward's lengths.</summary>
    inline constexpr UINT NUMBER_DIGITS = 3;
    inline constexpr UINT RADIUS_DIGITS = 4;
    inline constexpr UINT TIME_LETTERS = 5;
    inline constexpr UINT REWARD_DIGITS = 7;

    /// <summary>
    /// Fills <paramref name="list"/> with <paramref name="words"/>, a line each by its value, and picks
    /// <paramref name="value"/>'s. A match map's list leaves out the allies, which are the word
    /// <paramref name="allies"/>.
    /// </summary>
    template <size_t Count>
    void fillWords(CComboBox& list, const std::array<std::string_view, Count>& words, int32_t value, int32_t allies,
                   bool isMatch)
    {
        for (int32_t word = 0; word < static_cast<int32_t>(Count); word++)
        {
            if (isMatch && word == allies)
            {
                continue;
            }

            const int line = list.AddString(boxWord(words[static_cast<size_t>(word)]).c_str());
            list.SetItemData(line, static_cast<DWORD_PTR>(word));

            if (word == value)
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
    : CDialog(IDD, pParent), _objective(objective), _isMatch(isMatch)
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
    const auto kind = static_cast<MCObjectiveKind>(_objective.type);
    const AreaParameter* const area = areaOf();
    SetWindowText(objectiveKindName(_objective.type));
    _typeList.AddString(ANY_TYPE);

    for (const std::string& name : unitTypeNames())
    {
        _typeList.AddString(name.c_str());
    }

    // The list's own search is of whole lines, whatever their capitals.
    const int type = _objective.unitType.IsEmpty() ? CB_ERR : _typeList.FindStringExact(-1, _objective.unitType);
    _typeList.SetCurSel(type != CB_ERR ? type : ANY_TYPE_LINE);
    fillWords(_forceList, MCMissionWords::Forces, _objective.force, MCObjectiveForce::Allies, _isMatch);
    fillWords(_whoList, MCMissionWords::Movers, area != nullptr ? area->who : MCObjectiveMover::OneUnit,
              MCObjectiveMover::AllAllies, _isMatch);
    showNumber(IDC_OBJECTIVE_RADIUS, area != nullptr ? area->radius : 0);
    showNumber(IDC_OBJECTIVE_NUMBER, objectiveNumber(_objective));
    showNumber(IDC_OBJECTIVE_REWARD, _objective.reward);
    SetDlgItemText(IDC_OBJECTIVE_TIME, objectiveTimeText(_objective.timeLimit).c_str());
    static_cast<CEdit*>(GetDlgItem(IDC_OBJECTIVE_NUMBER))->SetLimitText(NUMBER_DIGITS);
    static_cast<CEdit*>(GetDlgItem(IDC_OBJECTIVE_RADIUS))->SetLimitText(RADIUS_DIGITS);
    static_cast<CEdit*>(GetDlgItem(IDC_OBJECTIVE_REWARD))->SetLimitText(REWARD_DIGITS);
    static_cast<CEdit*>(GetDlgItem(IDC_OBJECTIVE_TIME))->SetLimitText(TIME_LETTERS);
    CheckDlgButton(IDC_OBJECTIVE_WITHDRAWN, _objective.withdrawnCount ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_OBJECTIVE_CLEAR, area != nullptr && area->clearOfEnemies ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_OBJECTIVE_ENDS, _objective.endsWithPrimaries ? BST_CHECKED : BST_UNCHECKED);

    const auto offer = [this](int label, int control, bool isOffered)
    {
        GetDlgItem(label)->EnableWindow(isOffered ? TRUE : FALSE);
        GetDlgItem(control)->EnableWindow(isOffered ? TRUE : FALSE);
    };

    offer(IDC_OBJECTIVE_NUMBER_LABEL, IDC_OBJECTIVE_NUMBER, MCObjectiveHasNumber(kind));
    offer(IDC_OBJECTIVE_UNIT_TYPE_LABEL, IDC_OBJECTIVE_UNIT_TYPE, MCObjectiveHasType(kind) && !_isMatch);
    offer(IDC_OBJECTIVE_FORCE_LABEL, IDC_OBJECTIVE_FORCE, kind == MCObjectiveKind::GuardForce);
    offer(IDC_OBJECTIVE_WHO_LABEL, IDC_OBJECTIVE_WHO, area != nullptr);
    offer(IDC_OBJECTIVE_RADIUS_LABEL, IDC_OBJECTIVE_RADIUS, area != nullptr);
    offer(IDC_OBJECTIVE_REWARD_LABEL, IDC_OBJECTIVE_REWARD, !_isMatch);
    GetDlgItem(IDC_OBJECTIVE_ENDS)->EnableWindow(_objective.primary ? FALSE : TRUE);
    OnChoice();
    return TRUE;
}

void ObjectiveMoreDialog::OnChoice()
{
    const auto kind = static_cast<MCObjectiveKind>(_objective.type);
    const bool mayCount = MCObjectiveMayCountWithdrawn(kind) && typeChosen().IsEmpty();
    const bool mayClear =
        areaOf() != nullptr && valueOf(_whoList, MCObjectiveMover::OneUnit) != MCObjectiveMover::OneUnit;
    GetDlgItem(IDC_OBJECTIVE_WITHDRAWN)->EnableWindow(mayCount ? TRUE : FALSE);
    GetDlgItem(IDC_OBJECTIVE_CLEAR)->EnableWindow(mayClear ? TRUE : FALSE);
}

void ObjectiveMoreDialog::OnOK()
{
    CString typed;
    GetDlgItemText(IDC_OBJECTIVE_TIME, typed);
    const std::optional<int32_t> time = objectiveTimeOf(std::string(typed));

    if (!time.has_value())
    {
        CString message;
        message.LoadString(IDS_OBJECTIVE_TIME);
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        MessageBox(message, caption, MB_OK);
        GetDlgItem(IDC_OBJECTIVE_TIME)->SetFocus();
        return;
    }

    // A grey one's is kept as it was: a setting of the kind's own, or one there is none of.
    const auto isOffered = [this](int control) { return GetDlgItem(control)->IsWindowEnabled() != FALSE; };
    const auto isChecked = [this](int control) { return IsDlgButtonChecked(control) != BST_UNCHECKED; };
    _objective.timeLimit = *time;

    if (isOffered(IDC_OBJECTIVE_NUMBER))
    {
        _objective.count = numberIn(IDC_OBJECTIVE_NUMBER, MCMissionLimit::ForceUnits);
    }

    if (isOffered(IDC_OBJECTIVE_UNIT_TYPE))
    {
        _objective.unitType = typeChosen();
    }

    if (isOffered(IDC_OBJECTIVE_REWARD))
    {
        _objective.reward = numberIn(IDC_OBJECTIVE_REWARD, MCMissionLimit::ResourcePoints);
    }

    _objective.force = valueOf(_forceList, _objective.force);
    _objective.withdrawnCount = isOffered(IDC_OBJECTIVE_WITHDRAWN) && isChecked(IDC_OBJECTIVE_WITHDRAWN);
    _objective.endsWithPrimaries = isOffered(IDC_OBJECTIVE_ENDS) && isChecked(IDC_OBJECTIVE_ENDS);

    if (AreaParameter* const area = areaOf(); area != nullptr)
    {
        area->who = valueOf(_whoList, area->who);
        area->clearOfEnemies = isOffered(IDC_OBJECTIVE_CLEAR) && isChecked(IDC_OBJECTIVE_CLEAR);

        if (const int32_t radius = numberIn(IDC_OBJECTIVE_RADIUS, MCMissionLimit::AreaRadius); radius > 0)
        {
            area->radius = radius;
        }
    }

    EndDialog(IDOK);
}

AreaParameter* ObjectiveMoreDialog::areaOf()
{
    return _objective.type == OBJECTIVE_MOVE_TO_AREA ? static_cast<AreaParameter*>(_objective.parameters[0]) : nullptr;
}

int32_t ObjectiveMoreDialog::numberIn(int control, int32_t most)
{
    return (std::min)(static_cast<int32_t>(GetDlgItemInt(control, nullptr, FALSE)), most);
}

void ObjectiveMoreDialog::showNumber(int control, int32_t number)
{
    SetDlgItemText(control, number > 0 ? std::to_string(number).c_str() : "");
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
