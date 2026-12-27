#include "stdafx.h"
#include "UnitSettingsDialog.h"
#include "DialogLayout.h"
#include "EquipmentDialog.h"
#include "MissionStock.h"
#include "UnitOrdersDialog.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
    /// <summary>The variant buttons, which a vehicle doesn't use.</summary>
    inline constexpr UINT FIRST_VARIANT = IDC_VARIANT_A;
    inline constexpr UINT VARIANT_END = IDC_VARIANT_J + 1;
    /// <summary>The Alignment buttons, in their order (the choice is the index); the third only on a match map.</summary>
    inline constexpr UINT ALIGNMENT_BUTTONS[] = {IDC_ALLIED, IDC_ENEMY, IDC_THIRD_SIDE};
    /// <summary>The caption of the dialogs' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = 2;

    /// <summary>Shows <paramref name="message"/> in a box with <paramref name="buttons"/>.</summary>
    /// <returns>The button pressed.</returns>
    int showMessage(CWnd& window, const CString& message, UINT buttons = MB_OK)
    {
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        return window.MessageBox(message, caption, buttons);
    }

    /// <summary>Fills <paramref name="list"/> with <paramref name="lines"/>, line <paramref name="chosen"/> chosen.</summary>
    void fillList(CComboBox& list, const std::vector<CString>& lines, int32_t chosen)
    {
        for (const CString& line : lines)
        {
            list.AddString(line);
        }

        list.SetCurSel(chosen);
    }
}

UnitSettingsDialog::UnitSettingsDialog(EditorMap& map, MoverObject& mover, CDocument& document, CWnd* pParent)
    : CDialog(IDD, pParent), edit(map, mover), document(document)
{
}

UnitSettingsDialog::~UnitSettingsDialog() = default;

BEGIN_MESSAGE_MAP(UnitSettingsDialog, CDialog)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_ORDER_LIST, &UnitSettingsDialog::OnOrderPicked)
ON_NOTIFY(NM_CLICK, IDC_ORDER_LIST, &UnitSettingsDialog::OnOrderListClicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_ORDER_LIST, &UnitSettingsDialog::OnOrderListKey)
ON_BN_CLICKED(IDC_ORDER_ADD, &UnitSettingsDialog::OnAddOrder)
ON_BN_CLICKED(IDC_ORDER_REMOVE, &UnitSettingsDialog::OnRemoveOrder)
ON_BN_CLICKED(IDC_ORDER_UP, &UnitSettingsDialog::OnOrderUp)
ON_BN_CLICKED(IDC_ORDER_DOWN, &UnitSettingsDialog::OnOrderDown)
ON_BN_CLICKED(IDC_EQUIPMENT, &UnitSettingsDialog::OnEquipment)
ON_COMMAND_RANGE(IDC_ALLIED, IDC_ENEMY, &UnitSettingsDialog::OnAlliedRange)
ON_COMMAND_RANGE(IDC_THIRD_SIDE, IDC_THIRD_SIDE, &UnitSettingsDialog::OnAlliedRange)
ON_COMMAND_RANGE(IDC_IN_PLAY, IDC_OUT_OF_PLAY, &UnitSettingsDialog::OnEntryRange)
ON_COMMAND_RANGE(IDC_ASLEEP, IDC_ASLEEP, &UnitSettingsDialog::OnEntryRange)
END_MESSAGE_MAP()

void UnitSettingsDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_PARAMETERS, parametersGroup);
    DDX_Control(pDX, IDC_PILOT, pilotList);
    DDX_Control(pDX, IDC_ORDER_LIST, orderList);
    DDX_Control(pDX, IDC_PAINT_SCHEME, paintSchemeList);
    DDX_Radio(pDX, IDC_ALLIED, alignment);
    DDX_Radio(pDX, IDC_VARIANT_A, variant);
    DDX_Radio(pDX, IDC_IN_PLAY, entryChoice);
}

BOOL UnitSettingsDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    SetWindowText(edit.title());
    alignment = edit.alignment();

    // Port-only (Redux HD): a match map's units are Team 1's, Team 2's or its third side's; a single-player map has no
    // third side.
    const std::vector<CString> sides = edit.alignments();

    for (size_t i = 0; i < std::size(ALIGNMENT_BUTTONS); i++)
    {
        if (i < sides.size())
        {
            // A side the template has a caption for keeps it, with the letter that picks it: a match's teams have none.
            CString caption;
            GetDlgItemText(ALIGNMENT_BUTTONS[i], caption);
            caption.Remove('&');

            if (caption != sides[i])
            {
                SetDlgItemText(ALIGNMENT_BUTTONS[i], sides[i]);
            }
        }

        else if (CWnd* button = GetDlgItem(ALIGNMENT_BUTTONS[i]); button != nullptr)
        {
            button->EnableWindow(FALSE);
            button->ShowWindow(SW_HIDE);
        }
    }

    // Port-only (Redux HD): when the unit comes into play, and its number there.
    entryChoice = static_cast<int>(edit.entry);
    SendDlgItemMessage(IDC_ENTRY_TIME, EM_LIMITTEXT, UnitSettingsEdit::LONGEST_ENTRY_TIME, 0);
    SetDlgItemText(IDC_ENTRY_TIME, edit.entryTime);

    // Port-only (Redux HD): how much of it is left when it goes for repairs.
    SendDlgItemMessage(IDC_REPAIRS_AT, EM_LIMITTEXT, UnitSettingsEdit::LONGEST_REPAIRS_AT, 0);
    SetDlgItemText(IDC_REPAIRS_AT, edit.repairsAt);
    CheckDlgButton(IDC_FOCUS_FIRE, edit.focusFire ? BST_CHECKED : BST_UNCHECKED);

    if (edit.isInfantry())
    {
        GetDlgItem(IDC_EQUIPMENT)->EnableWindow(FALSE);
        GetDlgItem(IDC_REPAIRS_AT)->EnableWindow(FALSE);
    }

    // Port-only (Redux HD): the script it runs in place of its orders.
    SendDlgItemMessage(IDC_UNIT_SCRIPT, EM_LIMITTEXT, UnitSettingsEdit::LONGEST_SCRIPT, 0);
    SetDlgItemText(IDC_UNIT_SCRIPT, edit.script);

    if (edit.isMech())
    {
        variant = edit.variant;
    }
    else
    {
        for (UINT id = FIRST_VARIANT; id < VARIANT_END; id++)
        {
            if (CWnd* button = GetDlgItem(id); button != nullptr)
            {
                button->EnableWindow(FALSE);
            }
        }

        pilotList.EnableWindow(FALSE);
    }

    UpdateData(FALSE);
    showEntryTime();
    showUnitNumber();
    showEquipment();
    fillList(paintSchemeList, UnitSettingsEdit::paintSchemes(), edit.paintScheme);
    fillList(pilotList, edit.pilots(), edit.pilot);

    ordersDialog = std::make_unique<UnitOrdersDialog>(edit.order(), this, [this](int32_t kind)
                                                      { changeOrder([this, kind] { edit.changeKind(kind); }); });
    ordersDialog->Create(UnitOrdersDialog::IDD, this);
    CRect group;
    parametersGroup.GetWindowRect(&group);
    ScreenToClient(&group);
    // After the list and its buttons for Tab.
    ordersDialog->SetWindowPos(&parametersGroup, group.left, group.top, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    orderList.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    CRect list;
    orderList.GetClientRect(&list);
    orderList.InsertColumn(0, "", LVCFMT_LEFT, list.Width() - GetSystemMetrics(SM_CXVSCROLL));
    listOrders();
    return TRUE;
}

template <typename Change> void UnitSettingsDialog::changeOrder(Change change)
{
    ordersDialog->read();
    // The fields' windows go before what they edit.
    ordersDialog->deleteFields();
    change();
    ordersDialog->show(edit.order());
    listOrders();
}

void UnitSettingsDialog::listOrders()
{
    const auto count = static_cast<int>(edit.orderCount());

    while (orderList.GetItemCount() > count)
    {
        orderList.DeleteItem(count);
    }

    for (int item = 0; item < count; item++)
    {
        const CString line = edit.orderLine(static_cast<size_t>(item));

        if (item == orderList.GetItemCount())
        {
            orderList.InsertItem(item, line);
        }
        else
        {
            orderList.SetItemText(item, 0, line);
        }
    }

    const auto shown = static_cast<int>(edit.shownOrder());
    orderList.SetItemState(shown, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    orderList.EnsureVisible(shown, FALSE);
    const std::pair<int, bool> buttons[] = {{IDC_ORDER_ADD, edit.canAddOrder()},
                                            {IDC_ORDER_REMOVE, edit.canRemoveOrder()},
                                            {IDC_ORDER_UP, edit.canMoveOrder(-1)},
                                            {IDC_ORDER_DOWN, edit.canMoveOrder(1)}};

    for (const auto& [id, enabled] : buttons)
    {
        DialogLayout::enableButton(*this, id, enabled, orderList);
    }
}

void UnitSettingsDialog::OnOrderPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto& change = *reinterpret_cast<const NMLISTVIEW*>(pNMHDR);
    const bool picked = (change.uNewState & LVIS_SELECTED) != 0 && (change.uOldState & LVIS_SELECTED) == 0;
    const auto index = static_cast<size_t>(change.iItem);

    if (picked && index != edit.shownOrder() && index < edit.orderCount())
    {
        changeOrder([this, index] { edit.showOrder(index); });
    }

    *pResult = 0;
}

void UnitSettingsDialog::OnOrderListClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (orderList.GetNextItem(-1, LVNI_SELECTED) < 0)
    {
        listOrders();
    }

    *pResult = 0;
}

void UnitSettingsDialog::OnOrderListKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnRemoveOrder();
    }

    *pResult = 0;
}

void UnitSettingsDialog::OnAddOrder()
{
    if (edit.canAddOrder())
    {
        changeOrder([this] { edit.addOrder(); });
    }
}

void UnitSettingsDialog::OnRemoveOrder()
{
    if (edit.canRemoveOrder())
    {
        changeOrder([this] { edit.removeOrder(); });
    }
}

void UnitSettingsDialog::OnOrderUp()
{
    edit.moveOrder(-1);
    listOrders();
}

void UnitSettingsDialog::OnOrderDown()
{
    edit.moveOrder(1);
    listOrders();
}

void UnitSettingsDialog::showEquipment()
{
    SetDlgItemText(IDC_EQUIPMENT, edit.equipmentText());
}

void UnitSettingsDialog::read()
{
    UpdateData(TRUE);

    if (edit.isMech())
    {
        edit.variant = variant;
    }

    edit.paintScheme = paintSchemeList.GetCurSel();
    edit.pilot = pilotList.GetCurSel();
    edit.entry = static_cast<UnitSettingsEdit::Entry>(entryChoice);
    GetDlgItemText(IDC_ENTRY_TIME, edit.entryTime);
    GetDlgItemText(IDC_REPAIRS_AT, edit.repairsAt);
    edit.focusFire = IsDlgButtonChecked(IDC_FOCUS_FIRE) != BST_UNCHECKED;
    GetDlgItemText(IDC_UNIT_SCRIPT, edit.script);
    ordersDialog->read();
}

void UnitSettingsDialog::OnEquipment()
{
    read();
    MissionStock stock;
    std::vector<MoverObject*> units = edit.unitsToEquip();
    EquipmentDialog dialog(stock, edit.typeName(), edit.equipment(), units.size(), this);

    // Left as it was, it's no one's new equipment: the others selected may have their own.
    if (dialog.DoModal() == IDOK && dialog.isChanged())
    {
        edit.setEquipment(dialog.equipment(), std::move(units));
        showEquipment();
    }
}

void UnitSettingsDialog::OnOK()
{
    using At = UnitSettingsEdit::Refusal::At;
    read();
    const size_t shown = edit.shownOrder();
    const std::optional<UnitSettingsEdit::Refusal> refusal = edit.accept();

    if (!refusal.has_value())
    {
        // EB-136 fixed: the original doesn't mark the mission changed, so a session of only unit settings (orders, pilot,
        // paint, side, and in Redux HD the entry time) was lost without the question to save it on closing.
        if (edit.isChanged())
        {
            document.SetModifiedFlag(TRUE);
        }

        CDialog::OnOK();
        return;
    }

    if (edit.shownOrder() != shown)
    {
        ordersDialog->show(edit.order());
        listOrders();
    }

    showMessage(*this, refusal->message);

    if (refusal->at == At::EntryTime)
    {
        GotoDlgCtrl(GetDlgItem(IDC_ENTRY_TIME));
    }
    else if (refusal->at == At::Equipment)
    {
        GotoDlgCtrl(GetDlgItem(IDC_EQUIPMENT));
    }
    else if (refusal->at == At::OrderValue)
    {
        ordersDialog->focusField(refusal->field);
    }
    else if (refusal->at == At::OrderChase)
    {
        ordersDialog->focusChase();
    }
}

void UnitSettingsDialog::OnAlliedRange(UINT nID)
{
    const auto choice = static_cast<int32_t>(std::ranges::find(ALIGNMENT_BUTTONS, nID) - std::begin(ALIGNMENT_BUTTONS));
    ordersDialog->read();
    const auto ask = [this](const CString& question) { return showMessage(*this, question, MB_YESNO) == IDYES; };

    const UnitSettingsEdit::SideChange change = edit.changeAlignment(choice, ask);

    // Only then: fields made again lose the keys, and the marks of the letters that pick the others.
    if (change == UnitSettingsEdit::SideChange::OrdersReset)
    {
        ordersDialog->show(edit.order());
        listOrders();
    }
    else if (change == UnitSettingsEdit::SideChange::Refused)
    {
        // The button checked before is checked again (port: the others unchecked, as a match map has three).
        for (size_t i = 0; i < std::size(ALIGNMENT_BUTTONS); i++)
        {
            if (CWnd* radio = GetDlgItem(ALIGNMENT_BUTTONS[i]); radio != nullptr)
            {
                const bool isChosen = static_cast<int32_t>(i) == edit.alignment();
                radio->SendMessage(BM_SETCHECK, isChosen ? BST_CHECKED : BST_UNCHECKED, 0);
            }
        }
    }

    showUnitNumber();
}

void UnitSettingsDialog::OnEntryRange([[maybe_unused]] UINT nID)
{
    showEntryTime();

    if (IsDlgButtonChecked(IDC_COMES_IN) != BST_UNCHECKED)
    {
        GotoDlgCtrl(GetDlgItem(IDC_ENTRY_TIME));
    }
}

void UnitSettingsDialog::showEntryTime()
{
    if (CWnd* time = GetDlgItem(IDC_ENTRY_TIME); time != nullptr)
    {
        time->EnableWindow(IsDlgButtonChecked(IDC_COMES_IN) != BST_UNCHECKED ? TRUE : FALSE);
    }
}

void UnitSettingsDialog::showUnitNumber()
{
    SetDlgItemText(IDC_UNIT_NUMBER, edit.unitNumber());
}
