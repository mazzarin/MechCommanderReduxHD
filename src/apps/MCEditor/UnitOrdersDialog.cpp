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
    inline constexpr int ROUNDS_CONTROLS[] = {IDC_ROUNDS_LABEL, IDC_ROUNDS};

    /// <summary>Fills <paramref name="list"/> with <paramref name="lines"/>, line <paramref name="chosen"/> chosen.</summary>
    void fillList(CComboBox& list, const std::vector<CString>& lines, int32_t chosen)
    {
        list.ResetContent();

        for (const CString& line : lines)
        {
            list.AddString(line);
        }

        list.SetCurSel(chosen);
    }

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

    for (const int control : {IDC_ROUNDS, IDC_END_AFTER, IDC_END_ENEMY, IDC_END_HEALTH})
    {
        SendDlgItemMessage(control, EM_LIMITTEXT, OrderEdit::LONGEST_NUMBER, 0);
    }

    fillList(kindList, orderKindNames(), order->kind());
    fillList(moveSpeedList, OrderEdit::speeds(), 0);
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

    fillList(engageRadiusList, order->radii(), order->radius);
    fillList(tacticList, order->tactics(), order->tactic);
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
    for (const int control : ROUNDS_CONTROLS)
    {
        GetDlgItem(control)->ShowWindow(order->hasRounds() ? SW_SHOW : SW_HIDE);
    }

    for (const int control : END_CONTROLS)
    {
        // After the order's own fields for Tab too.
        CWnd* shown = GetDlgItem(control);
        shown->SetWindowPos(&CWnd::wndBottom, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        shown->ShowWindow(order->canEnd() ? SW_SHOW : SW_HIDE);
    }

    SetDlgItemText(IDC_ROUNDS, order->rounds);
    SetDlgItemText(IDC_END_AFTER, order->endAfter);
    CheckDlgButton(IDC_END_WHEN_HIT, order->endsWhenHit ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemText(IDC_END_ENEMY, order->endAtEnemy);
    SetDlgItemText(IDC_END_HEALTH, order->endAtHealth);

    for (const std::shared_ptr<ParameterEdit>& edit : order->endFields())
    {
        endFields.push_back(std::make_unique<TargetField>(edit));
    }

    // The next row, as far below as this one is below the order's own.
    const int apart = fieldPlace(IDC_END_AFTER, {}).top - fieldPlace(IDC_ROUNDS, {}).top;

    for (size_t i = 0; i < endFields.size(); i++)
    {
        CRect place = fieldPlace(IDC_END_AFTER, {.column = static_cast<int32_t>(i) * OrderEdit::END_FIELD_COLUMNS,
                                                 .columns = OrderEdit::END_FIELD_COLUMNS});
        place.OffsetRect(0, apart);
        endFields[i]->createField(FIELD_STYLE, place, this, FIRST_END_FIELD + static_cast<UINT>(i));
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
