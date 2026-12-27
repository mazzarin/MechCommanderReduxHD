#include "stdafx.h"
#include "UnitOrdersDialog.h"
#include "DialogLayout.h"
#include "ParameterFields.h"
#include "resource.h"

#include <utility>

namespace
{
    /// <summary>The fields' window style.</summary>
    inline constexpr DWORD FIELD_STYLE = WS_CHILD | WS_VISIBLE;
    /// <summary>
    /// The ids of the fields: those of the order's own values, clear of IDOK and IDCANCEL, then those of what ends it.
    /// </summary>
    inline constexpr UINT FIRST_FIELD = 3;
    inline constexpr UINT FIRST_END_FIELD = 32;
    /// <summary>The controls of what ends an order, in their order, and a patrol's of its rounds.</summary>
    inline constexpr int END_CONTROLS[] = {IDC_END_AFTER_LABEL, IDC_END_AFTER, IDC_END_WHEN_HIT,
                                           IDC_END_ENEMY_LABEL, IDC_END_ENEMY, IDC_END_HEALTH_LABEL,
                                           IDC_END_HEALTH};
    /// <summary>The label and the field of how often the order goes round.</summary>
    inline constexpr int ROUNDS_CONTROLS[] = {IDC_ROUNDS_LABEL, IDC_ROUNDS};
    /// <summary>The controls of how the unit follows and chooses its enemies, in their order.</summary>
    inline constexpr int ENEMY_CONTROLS[] = {IDC_CHASE_LABEL, IDC_CHASE, IDC_LEAST_VALUE_LABEL, IDC_LEAST_VALUE};

    /// <summary>The window of the field for <paramref name="edit"/>, a value of type <paramref name="type"/>.</summary>
    std::unique_ptr<ParameterField> fieldOf(const std::shared_ptr<ParameterEdit>& edit, ParameterType type)
    {
        switch (type)
        {
            case PARAMETER_STRUCTURE:
            case PARAMETER_UNIT:
                return std::make_unique<TargetField>(edit);
            case PARAMETER_AREA:
                return std::make_unique<AreaField>(edit);
            case PARAMETER_NUMBER:
                return std::make_unique<NumberField>(edit);
            case PARAMETER_PATH:
                return std::make_unique<PathField>(edit);
            case PARAMETER_BOOL:
                return std::make_unique<BoolField>(edit);
            case PARAMETER_DIRECTION:
                return std::make_unique<DirectionField>(edit);
            default:
                return nullptr;
        }
    }
}

UnitOrdersDialog::UnitOrdersDialog(OrderEdit& order, CWnd* pParent, std::function<void(int32_t)> kindChosen)
    : CDialog(IDD, pParent), order(&order), kindChosen(std::move(kindChosen))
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

    for (const int control : {IDC_ROUNDS, IDC_END_AFTER, IDC_END_ENEMY, IDC_END_HEALTH, IDC_CHASE, IDC_LEAST_VALUE})
    {
        SendDlgItemMessage(control, EM_LIMITTEXT, OrderEdit::LONGEST_NUMBER, 0);
    }

    alignLabels(ROUNDS_CONTROLS);
    alignLabels(ENEMY_CONTROLS);
    DialogLayout::fillList(kindList, orderKindNames(), order->kind());
    DialogLayout::fillList(moveSpeedList, OrderEdit::speeds(), 0);
    show(*order);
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
    if (const int kind = kindList.GetCurSel(); kind != CB_ERR && kind != order->kind())
    {
        kindChosen(kind);
    }
}

void UnitOrdersDialog::show(OrderEdit& newOrder)
{
    SetRedraw(FALSE);
    deleteFields();
    order = &newOrder;
    kindList.SetCurSel(order->kind());
    description.SetWindowText(order->description());
    showCommon();
    makeFields();
    showEnd();
    showEnemies();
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
    const int shown = order->hasCommonValues() ? SW_SHOW : SW_HIDE;

    for (CWnd* control : std::initializer_list<CWnd*>{&engageRadiusLabel, &engageRadiusList, &tacticLabel, &tacticList,
                                                      &moveSpeedLabel, &moveSpeedList})
    {
        control->ShowWindow(shown);
    }

    DialogLayout::fillList(engageRadiusList, order->radii(), order->radius);
    DialogLayout::fillList(tacticList, order->tactics(), order->tactic);
    moveSpeedList.SetCurSel(order->isRunning ? 1 : 0);
}

CRect UnitOrdersDialog::fieldPlace(int control, const OrderEdit::Place& place)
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
    const int step = second.left - first.left;
    const int left = first.left + place.column * step;
    return {left, row.top, left + (place.columns - 1) * step + first.Width(), row.bottom};
}

void UnitOrdersDialog::alignLabels(std::span<const int> controls)
{
    for (size_t i = 0; i + 1 < controls.size(); i += 2)
    {
        CRect field;
        GetDlgItem(controls[i + 1])->GetWindowRect(&field);
        ScreenToClient(&field);
        GetDlgItem(controls[i])->MoveWindow(ParameterField::labelPlace(field, *this));
    }
}

void UnitOrdersDialog::makeFields()
{
    const auto& edits = order->fields();
    const std::vector<OrderEdit::Place> places = order->places();

    for (size_t i = 0; i < edits.size(); i++)
    {
        fields.push_back(edits[i] != nullptr ? fieldOf(edits[i], order->valueType(i)) : nullptr);

        if (fields.back() != nullptr)
        {
            fields.back()->createField(FIELD_STYLE, fieldPlace(IDC_ROUNDS, places[i]), this,
                                       FIRST_FIELD + static_cast<UINT>(i));
        }
    }
}

void UnitOrdersDialog::showEnd()
{
    showLast(ROUNDS_CONTROLS, order->hasRounds());
    showLast(END_CONTROLS, order->canEnd());
    SetDlgItemText(IDC_ROUNDS, order->rounds);
    SetDlgItemText(IDC_END_AFTER, order->endAfter);
    CheckDlgButton(IDC_END_WHEN_HIT, order->endsWhenHit ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemText(IDC_END_ENEMY, order->endAtEnemy);
    SetDlgItemText(IDC_END_HEALTH, order->endAtHealth);

    for (const std::shared_ptr<ParameterEdit>& edit : order->endFields())
    {
        endFields.push_back(std::make_unique<TargetField>(edit));
    }

    for (size_t i = 0; i < endFields.size(); i++)
    {
        endFields[i]->createField(FIELD_STYLE, fieldPlace(IDC_CHASE, {.column = static_cast<int32_t>(i)}), this,
                                  FIRST_END_FIELD + static_cast<UINT>(i));
    }
}

void UnitOrdersDialog::showEnemies()
{
    showLast(ENEMY_CONTROLS, order->hasCommonValues());
    SetDlgItemText(IDC_CHASE, order->chase);
    SetDlgItemText(IDC_LEAST_VALUE, order->leastValue);
}

void UnitOrdersDialog::showLast(std::span<const int> controls, bool isShown)
{
    for (const int control : controls)
    {
        CWnd* const shown = GetDlgItem(control);
        shown->SetWindowPos(&CWnd::wndBottom, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        shown->ShowWindow(isShown ? SW_SHOW : SW_HIDE);
    }
}

void UnitOrdersDialog::read()
{
    order->radius = engageRadiusList.GetCurSel();
    order->tactic = tacticList.GetCurSel();
    order->isRunning = moveSpeedList.GetCurSel() != 0;
    GetDlgItemText(IDC_ROUNDS, order->rounds);
    GetDlgItemText(IDC_END_AFTER, order->endAfter);
    order->endsWhenHit = IsDlgButtonChecked(IDC_END_WHEN_HIT) != BST_UNCHECKED;
    GetDlgItemText(IDC_END_ENEMY, order->endAtEnemy);
    GetDlgItemText(IDC_END_HEALTH, order->endAtHealth);
    GetDlgItemText(IDC_CHASE, order->chase);
    GetDlgItemText(IDC_LEAST_VALUE, order->leastValue);

    for (const auto* made : {&fields, &endFields})
    {
        for (const std::unique_ptr<ParameterField>& field : *made)
        {
            if (field != nullptr)
            {
                field->read();
            }
        }
    }
}

void UnitOrdersDialog::focusField(size_t field)
{
    if (field < fields.size() && fields[field] != nullptr)
    {
        fields[field]->SetFocus();
    }
}

void UnitOrdersDialog::focusNumber(int control)
{
    GotoDlgCtrl(GetDlgItem(control));
}
