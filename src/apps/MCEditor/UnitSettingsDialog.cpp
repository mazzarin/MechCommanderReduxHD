#include "stdafx.h"
#include "UnitSettingsDialog.h"
#include "DialogLayout.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "EquipmentDialog.h"
#include "MissionFile.h"
#include "MissionForce.h"
#include "MissionForceAction.h"
#include "MissionStock.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "Objective.h"
#include "UndoList.h"
#include "UnitBrain.h"
#include "UnitOrdersDialog.h"
#include "mission/MCMissionSource.h"
#include "mission/MCOrdersScript.h"
#include "network/MCMapUnits.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <sstream>
#include <utility>

namespace
{
    /// <summary>The pilot ranks a mech's list offers (Vehicle Crew, Green and on).</summary>
    inline constexpr int32_t RANK_COUNT = 5;
    /// <summary>The paint schemes' names start at Red/White.</summary>
    inline constexpr UINT FIRST_PAINT_SCHEME_NAME = IDS_RED_WHITE;
    /// <summary>The variant buttons, which a vehicle doesn't use.</summary>
    inline constexpr UINT FIRST_VARIANT = IDC_VARIANT_A;
    inline constexpr UINT VARIANT_END = IDC_VARIANT_J + 1;
    /// <summary>A variant read from no mech.</summary>
    inline constexpr int NO_VARIANT = -1;
    /// <summary>The sides, and (Redux HD) a match map's third side.</summary>
    inline constexpr int32_t ENEMY_SIDE = 1;
    inline constexpr int32_t PLAYER_SIDE = 2;
    inline constexpr int32_t THIRD_SIDE = 3;
    /// <summary>The Alignment buttons, in their order (the choice is the index); the third only on a match map.</summary>
    inline constexpr UINT ALIGNMENT_BUTTONS[] = {IDC_ALLIED, IDC_ENEMY, IDC_THIRD_SIDE};
    inline constexpr int32_t ALIGNMENT_SIDES[] = {PLAYER_SIDE, ENEMY_SIDE, THIRD_SIDE};
    /// <summary>Port-only (Redux HD): the entry buttons' choices, and the most characters of a time ("99:59").</summary>
    inline constexpr int IN_PLAY_CHOICE = 0;
    inline constexpr int COMES_IN_CHOICE = 1;
    inline constexpr int OUT_OF_PLAY_CHOICE = 2;
    inline constexpr int ASLEEP_CHOICE = 3;
    inline constexpr UINT ENTRY_TIME_CHARS = 5;
    /// <summary>The answers of <see cref="UnitSettingsDialog::changeSide"/>.</summary>
    inline constexpr int32_t RESET_ORDERS = -1;
    inline constexpr int32_t REFUSED = 0;
    inline constexpr int32_t UNCHANGED = 1;
    /// <summary>The caption of the dialogs' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = 2;

    /// <summary>The Alignment choice of a unit of <paramref name="side"/>: the third side's only on a match map.</summary>
    int alignmentOf(int32_t side, bool match)
    {
        if (side == PLAYER_SIDE)
        {
            return 0;
        }

        return side == THIRD_SIDE && match ? 2 : 1;
    }

    /// <summary>The side of Alignment choice <paramref name="choice"/>; the enemy's for none (Original behaviour).</summary>
    int32_t sideOfAlignment(int choice)
    {
        if (choice < 0 || choice >= static_cast<int>(std::size(ALIGNMENT_SIDES)))
        {
            return ENEMY_SIDE;
        }

        return ALIGNMENT_SIDES[choice];
    }

    /// <summary>
    /// Port-only (Redux HD): <paramref name="brain"/>'s orders as the mission saves them, after its brain's name (an
    /// attack's and a sentry's write the same values), to tell whether OK changed them.
    /// </summary>
    std::string ordersText(UnitBrain& brain, EditorMap& map, const MoverObject& unit)
    {
        if (brain.isScripted())
        {
            return MCOrdersScript({brain.scriptOrders(map, unit, 1)}, {});
        }

        std::ostringstream text;
        text << brain.brainName() << '\n';
        brain.write(text, map, 0);
        return text.str();
    }

    /// <summary>Port-only (Redux HD): the entry choice of a unit of entry <paramref name="entry"/> (MCUnitEntry).</summary>
    int entryChoiceOf(int32_t entry)
    {
        switch (entry)
        {
            case MCUnitEntry::InPlay:
                return IN_PLAY_CHOICE;
            case MCUnitEntry::OutOfPlay:
                return OUT_OF_PLAY_CHOICE;
            case MCUnitEntry::Asleep:
                return ASLEEP_CHOICE;
            default:
                return COMES_IN_CHOICE;
        }
    }

    /// <summary>Shows <paramref name="message"/> in a box with <paramref name="buttons"/>.</summary>
    /// <returns>The button pressed.</returns>
    int showMessage(CWnd& window, const CString& message, UINT buttons = MB_OK)
    {
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        return window.MessageBox(message, caption, buttons);
    }

    /// <summary>Asks <paramref name="message"/> in a Yes/No box.</summary>
    bool askYesNo(CWnd& window, const CString& message)
    {
        return showMessage(window, message, MB_YESNO) == IDYES;
    }

    /// <summary>Whether what orders of kind <paramref name="type"/> are about depends on the unit's side.</summary>
    bool dependsOnSide(int32_t type)
    {
        return type == BRAIN_GUARD || type == BRAIN_DESTROY || type == BRAIN_KILL || type == BRAIN_ESCORT;
    }
}

UnitSettingsDialog::UnitSettingsDialog(EditorMap& map, MoverObject& mover, CDocument& document, CWnd* pParent)
    : CDialog(IDD, pParent), mover(mover), map(map), document(document), equipment(mover.equipment)
{
    for (EditorObject* object : map.movers)
    {
        if (object->selected)
        {
            selected.push_back(static_cast<MoverObject*>(object));
        }
    }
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
    title = objectLibrary->moverName(mover.id);
    SetWindowText(title);
    const bool match = map.isMatchMap();
    alignment = alignmentOf(mover.side, match);
    checkedAlignment = ALIGNMENT_BUTTONS[alignment];
    CString text;

    // Port-only (Redux HD): a match map's units are Team 1's, Team 2's or its third side's; a single-player map has no
    // third side.
    if (match)
    {
        text.LoadString(IDS_SIDE_TEAM_1);
        SetDlgItemText(IDC_ALLIED, text);
        text.LoadString(IDS_SIDE_TEAM_2);
        SetDlgItemText(IDC_ENEMY, text);
    }
    else if (CWnd* third = GetDlgItem(IDC_THIRD_SIDE); third != nullptr)
    {
        third->EnableWindow(FALSE);
        third->ShowWindow(SW_HIDE);
    }

    // Port-only (Redux HD): when the unit comes into play, and its number there.
    entryChoice = entryChoiceOf(mover.entryTime);
    SendDlgItemMessage(IDC_ENTRY_TIME, EM_LIMITTEXT, ENTRY_TIME_CHARS, 0);

    if (entryChoice == COMES_IN_CHOICE)
    {
        SetDlgItemText(IDC_ENTRY_TIME, MCUnitEntryTimeText(mover.entryTime).c_str());
    }

    // Port-only (Redux HD): how much of it is left when it goes for repairs; two digits, so 99 at most.
    SendDlgItemMessage(IDC_REPAIRS_AT, EM_LIMITTEXT, std::to_string(MCMissionLimit::Percent).size(), 0);
    DialogLayout::showNumber(*this, IDC_REPAIRS_AT, mover.repairsAt);

    // Port-only (Redux HD): an Elemental always has the same weapons, and no bay takes it.
    if (objectLibrary->isInfantry(mover.id))
    {
        GetDlgItem(IDC_EQUIPMENT)->EnableWindow(FALSE);
        GetDlgItem(IDC_REPAIRS_AT)->EnableWindow(FALSE);
    }

    // Port-only (Redux HD): the script it runs in place of its orders.
    SendDlgItemMessage(IDC_UNIT_SCRIPT, EM_LIMITTEXT, MCMissionLimit::Name, 0);
    SetDlgItemText(IDC_UNIT_SCRIPT, mover.script.c_str());

    if (objectIdClass(mover.id) == OBJECT_CLASS_MECH)
    {
        variant = static_cast<MechObject&>(mover).variant;

        for (int32_t i = 0; i < RANK_COUNT; i++)
        {
            text.LoadString(IDS_RANK_VEHICLE_CREW + i);
            pilotList.AddString(text);
        }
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

        text.LoadString(IDS_RANK_VEHICLE_CREW);
        pilotList.AddString(text);
        pilotList.SetCurSel(0);
        pilotList.EnableWindow(FALSE);
    }

    UpdateData(FALSE);
    showEntryTime();
    showUnitNumber();
    showEquipment();

    for (int32_t i = 0; i < PAINT_SCHEME_COUNT; i++)
    {
        text.LoadString(FIRST_PAINT_SCHEME_NAME + i);
        paintSchemeList.AddString(text);
    }

    pilotList.SetCurSel(mover.rank);
    paintSchemeList.SetCurSel(mover.paintScheme);

    // The unit's own orders, copied.
    orders.emplace_back(mover.brain->clone());
    std::ranges::move(std::exchange(orders.front()->then, {}), std::back_inserter(orders));
    ordersDialog = std::make_unique<UnitOrdersDialog>(orders.front().get(), checkedSide(), this,
                                                      [this](int32_t kind) { changeKind(kind); });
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

void UnitSettingsDialog::changeKind(int32_t kind)
{
    std::unique_ptr<UnitBrain> changed(createBrain(kind));

    // To leave the map, or to begin again, ends the list.
    if (kind != BRAIN_WITHDRAW && kind != BRAIN_START_OVER)
    {
        ordersDialog->take(map);
        changed->until = orders[shownOrder]->until;
    }

    ordersDialog->setBrain(changed.get());
    orders[shownOrder] = std::move(changed);
    listOrders();
}

void UnitSettingsDialog::showOrder(size_t index)
{
    ordersDialog->take(map);
    shownOrder = index;
    ordersDialog->setBrain(orders[index].get());
    listOrders();
}

void UnitSettingsDialog::listOrders()
{
    const auto count = static_cast<int>(orders.size());

    while (orderList.GetItemCount() > count)
    {
        orderList.DeleteItem(count);
    }

    for (int item = 0; item < count; item++)
    {
        CString line;
        line.Format("%d. %s", item + 1,
                    static_cast<LPCTSTR>(ordersDialog->kindName(orders[static_cast<size_t>(item)]->type)));

        if (item == orderList.GetItemCount())
        {
            orderList.InsertItem(item, line);
        }
        else
        {
            orderList.SetItemText(item, 0, line);
        }
    }

    const auto shown = static_cast<int>(shownOrder);
    orderList.SetItemState(shown, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    orderList.EnsureVisible(shown, FALSE);
    const std::pair<int, bool> buttons[] = {{IDC_ORDER_ADD, orders.size() < MCMissionLimit::Orders},
                                            {IDC_ORDER_REMOVE, orders.size() > 1},
                                            {IDC_ORDER_UP, shownOrder > 0},
                                            {IDC_ORDER_DOWN, shownOrder + 1 < orders.size()}};

    for (const auto& [id, enabled] : buttons)
    {
        DialogLayout::enableButton(*this, id, enabled, orderList);
    }
}

void UnitSettingsDialog::OnOrderPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto& change = *reinterpret_cast<const NMLISTVIEW*>(pNMHDR);
    const bool picked = (change.uNewState & LVIS_SELECTED) != 0 && (change.uOldState & LVIS_SELECTED) == 0;

    if (picked && static_cast<size_t>(change.iItem) != shownOrder && static_cast<size_t>(change.iItem) < orders.size())
    {
        showOrder(static_cast<size_t>(change.iItem));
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
    if (orders.size() < MCMissionLimit::Orders)
    {
        const size_t added = shownOrder + 1;
        orders.emplace(orders.begin() + static_cast<ptrdiff_t>(added), createBrain(BRAIN_GOTO));
        showOrder(added);
    }
}

void UnitSettingsDialog::OnRemoveOrder()
{
    if (orders.size() > 1)
    {
        const size_t removed = shownOrder;
        // Another is shown first: the dialog's fields are of the one shown.
        const bool last = removed + 1 == orders.size();
        showOrder(last ? removed - 1 : removed + 1);
        orders.erase(orders.begin() + static_cast<ptrdiff_t>(removed));
        shownOrder = last ? removed - 1 : removed;
        listOrders();
    }
}

void UnitSettingsDialog::moveOrder(int32_t places)
{
    const auto to = static_cast<size_t>(static_cast<ptrdiff_t>(shownOrder) + places);

    if (to < orders.size())
    {
        std::swap(orders[shownOrder], orders[to]);
        shownOrder = to;
        listOrders();
    }
}

void UnitSettingsDialog::OnOrderUp()
{
    moveOrder(-1);
}

void UnitSettingsDialog::OnOrderDown()
{
    moveOrder(1);
}

bool UnitSettingsDialog::checkOrders()
{
    for (size_t i = 0; i < orders.size(); i++)
    {
        UnitBrain& order = *orders[i];
        const bool isUnset = std::ranges::any_of(order.values(), [](const OrderValue& value)
                                                 { return !value.ends && !value.value.isSet(); });
        CString message;

        if (order.referencesObject(mover, map))
        {
            message.LoadString(IDS_ORDER_TARGETS_ITSELF);
        }
        else if (i + 1 < orders.size() && !order.ends())
        {
            message.Format(IDS_ORDER_NEVER_ENDS, static_cast<int>(i) + 1,
                           static_cast<LPCTSTR>(ordersDialog->kindName(order.type)));
        }
        else if (i == 0 && order.type == BRAIN_START_OVER)
        {
            message.LoadString(IDS_ORDER_STARTS_OVER_FIRST);
        }

        if (!isUnset && message.IsEmpty())
        {
            continue;
        }

        if (i != shownOrder)
        {
            showOrder(i);
        }

        // A value left unset is named by the dialog that has its field.
        if (!isUnset || ordersDialog->check())
        {
            showMessage(*this, message);
        }

        return false;
    }

    return true;
}

std::string UnitSettingsDialog::typeName() const
{
    return unitTypeNameOf(mover, variant);
}

std::vector<MoverObject*> UnitSettingsDialog::unitsToEquip() const
{
    const bool areOneType = std::ranges::all_of(selected, [type = typeName()](const MoverObject* unit)
                                                { return unitTypeNameOf(*unit) == type; });
    return areOneType && std::ranges::contains(selected, &mover) ? selected : std::vector<MoverObject*>{&mover};
}

void UnitSettingsDialog::showEquipment()
{
    // Its box opens: a button's name says so by its dots.
    SetDlgItemText(IDC_EQUIPMENT,
                   resourceText(equipment.has_value() ? IDS_EQUIPMENT_OWN : IDS_EQUIPMENT_STOCK) + "...");
}

void UnitSettingsDialog::OnEquipment()
{
    UpdateData(TRUE);
    MissionStock stock;
    const std::vector<MoverObject*> units = unitsToEquip();
    EquipmentDialog dialog(stock, typeName(), equipment, units.size(), this);

    // Left as it was, it's no one's new equipment: the others selected may have their own.
    if (dialog.DoModal() == IDOK && dialog.isChanged())
    {
        equipment = dialog.equipment();
        equipped = units;
        showEquipment();
    }
}

bool UnitSettingsDialog::checkEquipment()
{
    if (!equipment.has_value())
    {
        return true;
    }

    // Another variant may not carry what the one before did.
    MissionStock stock;
    const std::optional<MCEquippedUnit> unit = equipUnit(stock, typeName(), *equipment);

    if (!unit.has_value() || unit->Mistakes.empty())
    {
        return true;
    }

    showMessage(*this, sentenceOf(unit->Mistakes.front().What).c_str());
    GotoDlgCtrl(GetDlgItem(IDC_EQUIPMENT));
    return false;
}

void UnitSettingsDialog::giveEquipment()
{
    // With another variant picked since, it's what that one carries: the others keep theirs.
    std::erase_if(equipped, [this, type = typeName()](const MoverObject* unit)
                  { return unit != &mover && unitTypeNameOf(*unit) != type; });

    if (std::ranges::all_of(equipped, [this](const MoverObject* unit) { return unit->equipment == equipment; }))
    {
        return;
    }

    auto action = std::make_unique<EquipmentAction>(static_cast<LPCTSTR>(resourceText(IDS_EQUIPMENT)), map, equipped);
    std::ranges::for_each(equipped, [this](MoverObject* unit) { unit->equipment = equipment; });
    undoList->push(action.release());
}

int32_t UnitSettingsDialog::changeSide(int32_t side)
{
    int32_t answer = UNCHANGED;

    if (std::ranges::any_of(orders, [](const std::unique_ptr<UnitBrain>& order) { return dependsOnSide(order->type); }))
    {
        CString message;
        message.LoadString(IDS_CHANGING_THIS_UNITS_ALIGNMENT);
        answer = askYesNo(*this, message) ? RESET_ORDERS : REFUSED;
    }

    ordersDialog->side = side;
    return answer;
}

void UnitSettingsDialog::OnOK()
{
    UpdateData(TRUE);

    // Port-only (Redux HD): the time a unit comes in at is checked before anything is taken.
    int32_t entry = MCUnitEntry::InPlay;

    if (entryChoice == COMES_IN_CHOICE)
    {
        CString typed;
        GetDlgItemText(IDC_ENTRY_TIME, typed);
        const std::optional<int32_t> seconds = MCUnitEntryTimeOf(static_cast<LPCTSTR>(typed));

        if (!seconds.has_value())
        {
            CString message;
            message.LoadString(IDS_ENTRY_TIME_WRONG);
            showMessage(*this, message);
            GotoDlgCtrl(GetDlgItem(IDC_ENTRY_TIME));
            return;
        }

        entry = *seconds;
    }
    else if (entryChoice == OUT_OF_PLAY_CHOICE)
    {
        entry = MCUnitEntry::OutOfPlay;
    }
    else if (entryChoice == ASLEEP_CHOICE)
    {
        entry = MCUnitEntry::Asleep;
    }

    ordersDialog->take(map);

    if (!checkOrders() || !checkEquipment())
    {
        return;
    }

    // Before the variant is taken, so that undoing the equipment brings back the variant it was for.
    giveEquipment();
    std::unique_ptr<UnitBrain> first = std::move(orders.front());
    std::move(orders.begin() + 1, orders.end(), std::back_inserter(first->then));
    bool changed = ordersText(*mover.brain, map, mover) != ordersText(*first, map, mover);
    delete std::exchange(mover.brain, first.release());

    const int32_t rank = pilotList.GetCurSel();
    const int32_t paintScheme = paintSchemeList.GetCurSel();
    const int32_t side = sideOfAlignment(alignment);
    const int32_t repairsAt = DialogLayout::numberIn(*this, IDC_REPAIRS_AT, MCMissionLimit::Percent);
    CString typed;
    GetDlgItemText(IDC_UNIT_SCRIPT, typed);
    typed.Trim();
    std::string script(static_cast<LPCTSTR>(typed));
    changed = changed || mover.rank != rank || mover.paintScheme != paintScheme || mover.side != side ||
              mover.entryTime != entry || mover.repairsAt != repairsAt || mover.script != script;
    mover.rank = rank;
    mover.paintScheme = paintScheme;
    mover.side = side;
    mover.entryTime = entry;
    mover.repairsAt = repairsAt;
    mover.script = std::move(script);

    if (variant != NO_VARIANT && objectIdClass(mover.id) == OBJECT_CLASS_MECH)
    {
        auto& mech = static_cast<MechObject&>(mover);
        changed = changed || mech.variant != variant;
        mech.variant = variant;
    }

    // EB-136 fixed: the original doesn't mark the mission changed, so a session of only unit settings (orders, pilot,
    // paint, side, and in Redux HD the entry time) was lost without the question to save it on closing.
    if (changed)
    {
        document.SetModifiedFlag(TRUE);
    }

    CDialog::OnOK();
}

void UnitSettingsDialog::OnAlliedRange(UINT nID)
{
    int32_t answer = 1;
    bool proceed = true;

    // An objective about the unit goes when it changes sides.
    if (Objective* objective = map.objectiveFor(mover); objective != nullptr)
    {
        CString message;
        message.Format(IDS_THIS_S_IS_THE, static_cast<LPCTSTR>(title), static_cast<LPCTSTR>(objective->name));
        proceed = askYesNo(*this, message);

        if (proceed)
        {
            // EB-153 fixed: Cancel doesn't bring back the objective, nor the orders below. The original doesn't mark the
            // mission changed for them, so closing it lost them without the question to save.
            map.loseObjective(*objective);
            document.SetModifiedFlag(TRUE);
        }

        answer = proceed ? 1 : 0;
    }

    // So do the orders of the units that target it.
    for (EditorObject* object : map.movers)
    {
        auto& other = static_cast<MoverObject&>(*object);

        if (other.brain->referencesObject(mover, map))
        {
            const CString otherName = objectLibrary->moverName(other.id);
            CString message;
            message.Format(IDS_THIS_S_IS_TARGETED, objectLibrary->moverName(mover.id), static_cast<LPCTSTR>(otherName),
                           static_cast<LPCTSTR>(otherName));

            if (askYesNo(*this, message))
            {
                other.resetBrain();
                document.SetModifiedFlag(TRUE);
            }
            else
            {
                proceed = false;
                answer = 0;
            }
        }
    }

    if (proceed)
    {
        for (size_t i = 0; i < std::size(ALIGNMENT_BUTTONS); i++)
        {
            if (nID == ALIGNMENT_BUTTONS[i])
            {
                answer = changeSide(ALIGNMENT_SIDES[i]);
            }
        }
    }

    if (answer == RESET_ORDERS)
    {
        // Back to attack orders.
        std::unique_ptr<UnitBrain> attack(createBrain(BRAIN_ATTACK));
        ordersDialog->setBrain(attack.get());
        orders.clear();
        orders.push_back(std::move(attack));
        shownOrder = 0;
        listOrders();
    }
    else if (answer == REFUSED)
    {
        // The button checked before is checked again (port: the others unchecked, as a match map has three).
        for (const UINT button : ALIGNMENT_BUTTONS)
        {
            if (CWnd* radio = GetDlgItem(button); radio != nullptr)
            {
                radio->SendMessage(BM_SETCHECK, button == checkedAlignment ? BST_CHECKED : BST_UNCHECKED, 0);
            }
        }
    }
    else
    {
        checkedAlignment = nID;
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

int32_t UnitSettingsDialog::checkedSide()
{
    for (size_t i = 0; i < std::size(ALIGNMENT_BUTTONS); i++)
    {
        if (IsDlgButtonChecked(ALIGNMENT_BUTTONS[i]) != BST_UNCHECKED)
        {
            return ALIGNMENT_SIDES[i];
        }
    }

    return ENEMY_SIDE;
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
    SetDlgItemText(IDC_UNIT_NUMBER, MCUnitNumberText(map.unitPartId(mover, checkedSide())).c_str());
}
