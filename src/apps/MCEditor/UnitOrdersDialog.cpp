#include "stdafx.h"
#include "UnitOrdersDialog.h"
#include "DialogLayout.h"
#include "MapPickTool.h"
#include "Parameter.h"
#include "ParameterFields.h"
#include "UnitBrain.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace
{
    /// <summary>The values every order has come first in its table; the fields are for the rest.</summary>
    inline constexpr int32_t FIRST_OWN_VALUE = 3;
    /// <summary>The fields' window style.</summary>
    inline constexpr DWORD FIELD_STYLE = WS_CHILD | WS_VISIBLE;
    /// <summary>The caption of the dialogs' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = 2;
    /// <summary>The orders' descriptions start with the attack's.</summary>
    inline constexpr UINT FIRST_ORDER_DESCRIPTION = IDS_ORDERS_THE_UNIT_TO;
    /// <summary>The ids of the fields of what ends an order, after those of its own values.</summary>
    inline constexpr UINT FIRST_END_FIELD = 32;
    /// <summary>
    /// The game's tactics (MCMissionWords::Tactics) the list offers for no other's order: it has no code for a circle's,
    /// a match refuses a called strike's, and elementals to deploy are few units'.
    /// </summary>
    inline constexpr int32_t TACTICS_NOT_OFFERED[] = {14, 17, 19};
    /// <summary>The controls of what ends an order, in their order, and a patrol's of its rounds.</summary>
    inline constexpr int END_CONTROLS[] = {IDC_END_AFTER_LABEL, IDC_END_AFTER, IDC_END_WHEN_HIT,
                                           IDC_END_ENEMY_LABEL, IDC_END_ENEMY, IDC_END_HEALTH_LABEL,
                                           IDC_END_HEALTH};
    inline constexpr int ROUNDS_CONTROLS[] = {IDC_ROUNDS_LABEL, IDC_ROUNDS};
    /// <summary>The most characters of a number of what ends an order.</summary>
    inline constexpr UINT END_NUMBER_CHARS = 5;

    /// <summary>A tactic's name as the list has it: its word in a mission's text, with a capital.</summary>
    CString tacticName(size_t tactic)
    {
        std::string name(MCMissionWords::Tactics[tactic]);
        name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
        return CString(name.c_str());
    }
}

UnitOrdersDialog::UnitOrdersDialog(UnitBrain* brain, int32_t side, CWnd* pParent,
                                   std::function<void(int32_t)> kindChosen)
    : CDialog(IDD, pParent), side(side), brain(brain), kindChosen(std::move(kindChosen))
{
}

UnitOrdersDialog::~UnitOrdersDialog()
{
    deleteFields();
}

void UnitOrdersDialog::deleteFields()
{
    for (auto* made : {&fields, &endFields})
    {
        for (const std::unique_ptr<ParameterField>& field : *made)
        {
            if (field != nullptr)
            {
                field->DestroyWindow();
            }
        }

        made->clear();
    }
}

BEGIN_MESSAGE_MAP(UnitOrdersDialog, CDialog)
ON_WM_CLOSE()
ON_CBN_SELCHANGE(IDC_ORDERS, &UnitOrdersDialog::OnSelchangeOrders)
END_MESSAGE_MAP()

void UnitOrdersDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_TACTIC_LABEL, tacticLabel);
    DDX_Control(pDX, IDC_MOVE_SPEED_LABEL, moveSpeedLabel);
    DDX_Control(pDX, IDC_TACTIC, tacticList);
    DDX_Control(pDX, IDC_MOVE_SPEED, moveSpeedList);
    DDX_Control(pDX, IDC_ENGAGE_RADIUS_LABEL, engageRadiusLabel);
    DDX_Control(pDX, IDC_ENGAGE_RADIUS, engageRadiusList);
    DDX_Control(pDX, IDC_ORDERS, kindList);
    DDX_Control(pDX, IDC_UNIT_DESCRIPTION, description);
}

BOOL UnitOrdersDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    for (const int control : {IDC_ROUNDS, IDC_END_AFTER, IDC_END_ENEMY, IDC_END_HEALTH})
    {
        SendDlgItemMessage(control, EM_LIMITTEXT, END_NUMBER_CHARS, 0);
    }

    setBrain(brain);
    return TRUE;
}

BOOL UnitOrdersDialog::PreTranslateMessage(MSG* pMsg)
{
    return CWnd::PreTranslateMessage(pMsg);
}

void UnitOrdersDialog::OnOK()
{
    // EB-156 fixed: the original does nothing, so Enter was dead once a box in here had the keys. The box this is a part of
    // takes it. Posted: it deletes this one.
    GetParent()->PostMessage(WM_COMMAND, IDOK);
}

void UnitOrdersDialog::OnCancel()
{
    // EB-156 fixed: the original does nothing, so Esc was dead once a box in here had the keys. The box this is a part of
    // takes it. Posted: it deletes this one.
    GetParent()->PostMessage(WM_COMMAND, IDCANCEL);
}

void UnitOrdersDialog::OnClose()
{
}

void UnitOrdersDialog::OnSelchangeOrders()
{
    if (const int kind = kindList.GetCurSel(); kind != CB_ERR && kind != brain->type)
    {
        kindChosen(kind);
    }
}

CString UnitOrdersDialog::kindName(int32_t type)
{
    CString name;
    kindList.GetLBText(type, name);
    return name;
}

void UnitOrdersDialog::setBrain(UnitBrain* newBrain)
{
    SetRedraw(FALSE);
    deleteFields();
    brain = newBrain;
    kindList.SetCurSel(brain->type);
    CString text;
    text.LoadString(FIRST_ORDER_DESCRIPTION + brain->type);
    description.SetWindowText(text);
    showCommon();
    makeFields();
    showEnd();
    SetRedraw(TRUE);
    RedrawWindow(nullptr, nullptr, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);

    // Its ground is the dialog's it is a part of.
    CRect place;
    GetWindowRect(&place);
    GetParent()->ScreenToClient(&place);
    GetParent()->InvalidateRect(place);
}

void UnitOrdersDialog::showCommon()
{
    const int shown = brain->parameterCount() > 0 ? SW_SHOW : SW_HIDE;

    for (CWnd* control : std::initializer_list<CWnd*>{&engageRadiusLabel, &engageRadiusList, &tacticLabel, &tacticList,
                                                      &moveSpeedLabel, &moveSpeedList})
    {
        control->ShowWindow(shown);
    }

    // One a mission's text gives that the list hasn't is a line of its own.
    constexpr const auto& RADII = MCMissionLimit::EngageRadii;
    const auto radii = static_cast<int>(RADII.size());

    while (engageRadiusList.GetCount() > radii)
    {
        engageRadiusList.DeleteString(static_cast<UINT>(radii));
    }

    const auto radius = std::ranges::find(RADII, static_cast<int32_t>(brain->engageRadius.value));
    int line = radius != RADII.end() ? static_cast<int>(radius - RADII.begin()) : CB_ERR;

    if (line == CB_ERR && brain->engageRadius.value > 0)
    {
        CString other;
        other.Format("%ld m", static_cast<long>(brain->engageRadius.value));
        line = engageRadiusList.AddString(other);
    }

    engageRadiusList.SetCurSel(line);
    tacticList.ResetContent();

    for (size_t tactic = 0; tactic < MCMissionWords::Tactics.size(); tactic++)
    {
        const auto number = static_cast<int32_t>(tactic);
        const bool isOrders = brain->tactic.value == number;

        if (!isOrders && std::ranges::find(TACTICS_NOT_OFFERED, number) != std::end(TACTICS_NOT_OFFERED))
        {
            continue;
        }

        const int added = tacticList.AddString(tacticName(tactic));
        tacticList.SetItemData(added, static_cast<DWORD_PTR>(number));

        if (isOrders)
        {
            tacticList.SetCurSel(added);
        }
    }

    moveSpeedList.SetCurSel(brain->run.value ? 1 : 0);
}

CRect UnitOrdersDialog::fieldPlace(int control, int32_t column)
{
    // The columns are the lists' above.
    CRect first;
    kindList.GetWindowRect(&first);
    CRect second;
    engageRadiusList.GetWindowRect(&second);
    CRect row;
    GetDlgItem(control)->GetWindowRect(&row);
    ScreenToClient(&first);
    ScreenToClient(&second);
    ScreenToClient(&row);
    const int left = first.left + column * (second.left - first.left);
    return {left, row.top, left + first.Width(), row.bottom};
}

std::unique_ptr<ParameterField> UnitOrdersDialog::fieldOf(Parameter& value) const
{
    switch (value.type)
    {
        case PARAMETER_STRUCTURE:
        case PARAMETER_UNIT:
        {
            return std::make_unique<TargetField>(static_cast<TargetParameter&>(value),
                                                 ordersTargetFilter(brain->type, side));
        }

        case PARAMETER_AREA:
        {
            return std::make_unique<AreaField>(static_cast<AreaParameter&>(value));
        }

        case PARAMETER_NUMBER:
        {
            return std::make_unique<NumberField>(static_cast<NumberParameter&>(value), false);
        }

        case PARAMETER_PATH:
        {
            return std::make_unique<PathField>(static_cast<PathParameter&>(value));
        }

        case PARAMETER_BOOL:
        {
            return std::make_unique<BoolField>(static_cast<BoolParameter&>(value));
        }

        case PARAMETER_DIRECTION:
        {
            return std::make_unique<DirectionField>(static_cast<DirectionParameter&>(value));
        }

        default:
        {
            // EB-094: the original makes a field of whatever its array holds for the other kinds.
            return nullptr;
        }
    }
}

void UnitOrdersDialog::makeFields()
{
    fields.resize(static_cast<size_t>(brain->parameterCount()));

    for (int32_t i = FIRST_OWN_VALUE; i < brain->parameterCount(); i++)
    {
        Parameter* value = brain->parameter(i);

        if (value == nullptr)
        {
            continue;
        }

        std::unique_ptr<ParameterField>& field = fields[static_cast<size_t>(i)];
        field = fieldOf(*value);

        if (field != nullptr)
        {
            field->createField(FIELD_STYLE, fieldPlace(IDC_ROUNDS, i - FIRST_OWN_VALUE), this, static_cast<UINT>(i));
        }
    }
}

int32_t UnitOrdersDialog::numberIn(int control, int32_t most)
{
    return (std::min)(static_cast<int32_t>(GetDlgItemInt(control, nullptr, FALSE)), most);
}

void UnitOrdersDialog::showNumber(int control, int32_t number)
{
    CString text;

    if (number > 0)
    {
        text.Format("%d", number);
    }

    SetDlgItemText(control, text);
}

void UnitOrdersDialog::showEnd()
{
    // To leave the map, or to begin again, is the last a unit does.
    const bool canEnd = brain->type != BRAIN_WITHDRAW && brain->type != BRAIN_START_OVER;
    const bool isPatrol = brain->type == BRAIN_CIRCLE || brain->type == BRAIN_PATROL;

    for (const int control : ROUNDS_CONTROLS)
    {
        GetDlgItem(control)->ShowWindow(isPatrol ? SW_SHOW : SW_HIDE);
    }

    for (const int control : END_CONTROLS)
    {
        // After the order's own fields for Tab too.
        CWnd* shown = GetDlgItem(control);
        shown->SetWindowPos(&CWnd::wndBottom, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        shown->ShowWindow(canEnd ? SW_SHOW : SW_HIDE);
    }

    OrderEnd& until = brain->until;
    showNumber(IDC_ROUNDS, brain->rounds);
    showNumber(IDC_END_AFTER, until.seconds);
    CheckDlgButton(IDC_END_WHEN_HIT, until.hit ? BST_CHECKED : BST_UNCHECKED);
    showNumber(IDC_END_ENEMY, until.enemyWithin);
    showNumber(IDC_END_HEALTH, until.damagedTo);

    if (!canEnd)
    {
        return;
    }

    until.destroyed.name.LoadString(IDS_END_WHEN_DESTROYED);
    until.captured.name.LoadString(IDS_END_WHEN_CAPTURED);
    endFields.push_back(std::make_unique<TargetField>(until.destroyed, PICK_DESTROYABLE | PICK_WALLS, true));
    endFields.push_back(std::make_unique<TargetField>(until.captured, PICK_CAPTURABLE));
    // The next row, as far below as this one is below the order's own.
    const int apart = fieldPlace(IDC_END_AFTER, 0).top - fieldPlace(IDC_ROUNDS, 0).top;

    for (size_t i = 0; i < endFields.size(); i++)
    {
        CRect place = fieldPlace(IDC_END_AFTER, static_cast<int32_t>(i));
        place.OffsetRect(0, apart);
        endFields[i]->createField(FIELD_STYLE, place, this, FIRST_END_FIELD + static_cast<UINT>(i));
    }
}

void UnitOrdersDialog::take(EditorMap& map)
{
    if (brain->parameterCount() > 0)
    {
        const int radius = engageRadiusList.GetCurSel();

        if (radius >= 0 && radius < static_cast<int>(MCMissionLimit::EngageRadii.size()))
        {
            brain->engageRadius.value = MCMissionLimit::EngageRadii[static_cast<size_t>(radius)];
        }

        if (const int tactic = tacticList.GetCurSel(); tactic != CB_ERR)
        {
            brain->tactic.value = static_cast<int32_t>(tacticList.GetItemData(tactic));
        }

        brain->run.value = moveSpeedList.GetCurSel() != 0;
    }

    for (const auto* made : {&fields, &endFields})
    {
        for (const std::unique_ptr<ParameterField>& field : *made)
        {
            if (field != nullptr)
            {
                field->save(map);
            }
        }
    }

    if (brain->type == BRAIN_CIRCLE || brain->type == BRAIN_PATROL)
    {
        brain->rounds = numberIn(IDC_ROUNDS, MCMissionLimit::Rounds);
    }

    if (!endFields.empty())
    {
        brain->until.seconds = numberIn(IDC_END_AFTER, MCMissionLimit::DelaySeconds);
        brain->until.hit = IsDlgButtonChecked(IDC_END_WHEN_HIT) != BST_UNCHECKED;
        brain->until.enemyWithin = numberIn(IDC_END_ENEMY, MCMissionLimit::EngageMost);
        brain->until.damagedTo = numberIn(IDC_END_HEALTH, MCMissionLimit::Percent);
    }
}

bool UnitOrdersDialog::check()
{
    for (int32_t i = FIRST_OWN_VALUE; i < brain->parameterCount(); i++)
    {
        const Parameter* value = brain->parameter(i);

        if (value == nullptr || value->isSet())
        {
            continue;
        }

        CString message;
        message.Format(IDS_THE_S_PARAMETER_IS, static_cast<LPCTSTR>(value->name));
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        MessageBox(message, caption, MB_OK);

        if (const std::unique_ptr<ParameterField>& field = fields[static_cast<size_t>(i)]; field != nullptr)
        {
            field->SetFocus();
        }

        return false;
    }

    return true;
}
