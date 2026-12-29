#include "stdafx.h"
#include "window/UnitBoxes.h"
#include "EditorText.h"
#include "MissionStock.h"
#include "resource.h"
#include "window/ForceBoxes.h"
#include "window/WindowNumbers.h"

#include <format>
#include <utility>

namespace
{
    // The box's elements and what they're for.
    constexpr char TITLE[] = "title";
    constexpr char SIDE_ACT[] = "side";
    constexpr char SIDE_RADIOS[] = "sides";
    constexpr char VARIANT_ACT[] = "variant";
    constexpr char VARIANT_RADIOS[] = "variants";
    constexpr char COLOR[] = "color";
    constexpr char PILOT[] = "pilot";
    constexpr char EQUIPMENT[] = "equipment";
    constexpr char ENTRY_ACT[] = "entry";
    constexpr char ENTRY_TIME[] = "entry-time";
    constexpr char REPAIRS_AT[] = "repairs-at";
    constexpr char REPAIRS_NAME[] = "repairs-name";
    constexpr char SCRIPT[] = "script";
    constexpr char FOCUS_FIRE[] = "focus-fire";
    constexpr char UNIT_NUMBER[] = "unit-number";
    constexpr char ORDERS[] = "orders";
    constexpr char ORDER_ADD[] = "order-add";
    constexpr char ORDER_REMOVE[] = "order-remove";
    constexpr char ORDER_UP[] = "order-up";
    constexpr char ORDER_DOWN[] = "order-down";
    constexpr char ORDER_DESCRIPTION[] = "order-description";

    // An order's fields.
    constexpr char KIND[] = "kind";
    constexpr char ENGAGE_RADIUS[] = "engage-radius";
    constexpr char TACTIC[] = "tactic";
    constexpr char MOVE_SPEED[] = "move-speed";
    constexpr char ROUNDS[] = "rounds";
    constexpr char END_AFTER[] = "end-after";
    constexpr char END_WHEN_HIT[] = "end-when-hit";
    constexpr char END_AT_ENEMY[] = "end-at-enemy";
    constexpr char END_AT_HEALTH[] = "end-at-health";
    constexpr char CHASE[] = "chase";
    constexpr char LEAST_VALUE[] = "least-value";
    /// <summary>The fields of its own values, and those of what is destroyed or captured for it to end.</summary>
    constexpr const char* VALUES[] = {"value-0", "value-1", "value-2"};
    constexpr const char* END_TARGETS[] = {"end-destroyed", "end-captured"};

    /// <summary>The list of the orders has no headings.</summary>
    constexpr PickList::Column ORDER_COLUMNS[] = {{}};

    void tell(const CString& message)
    {
        showMessageBox(message, resourceText(IDS_MCEDITOR), MB_OK);
    }

    bool ask(const CString& question)
    {
        return showMessageBox(question, resourceText(IDS_MCEDITOR), MB_YESNO) == IDYES;
    }

    /// <summary>A text of the program's as it's read: Windows' dialogs show two of its signs for "and" as one.</summary>
    CString readText(CString text)
    {
        text.Replace("&&", "&");
        return text;
    }

    /// <summary>Radio buttons for <paramref name="names"/>, which are known by <paramref name="act"/> and their place.</summary>
    std::string radiosRml(std::string_view act, const std::vector<CString>& names, bool isEnabled)
    {
        std::string rml;

        for (size_t i = 0; i < names.size(); i++)
        {
            rml +=
                std::format("<button id=\"{0}-{1}\" class=\"radio{2}\" act=\"{0}\" value=\"{1}\"><div class=\"mark\">"
                            "<div class=\"dot\"></div></div><div>{3}</div></button>",
                            act, i, isEnabled ? "" : " off", uiText(names[i]));
        }

        return rml;
    }

    /// <summary>Has <paramref name="field"/> take <paramref name="columns"/> of its row (unit-settings.rml's classes).</summary>
    void takeColumns(Rml::Element& field, int32_t columns)
    {
        for (int32_t count = 2; count < OrderEdit::COLUMNS; count++)
        {
            field.SetClass(std::format("over-{}", count), count == columns);
        }
    }

    BoxField choiceOf(const char* id, const char* name, std::vector<CString> choices, int32_t chosen)
    {
        return {
            .id = id, .kind = BoxField::Kind::Choice, .name = name, .choices = std::move(choices), .chosen = chosen};
    }

    BoxField numberOfOrder(const char* id, const char* name, const CString& typed, bool isShown)
    {
        return {.id = id,
                .kind = BoxField::Kind::Number,
                .name = name,
                .text = typed,
                .longest = OrderEdit::LONGEST_NUMBER,
                .isShown = isShown};
    }
}

UnitSettingsBox::UnitSettingsBox(WindowBoxHost& host, EditorMap& map, MoverObject& mover)
    : _host(host), _edit(map, mover)
{
}

void UnitSettingsBox::fill()
{
    say(TITLE, _edit.title());
    find(SIDE_RADIOS).SetInnerRML(radiosRml(SIDE_ACT, _edit.alignments(), true));
    find(VARIANT_RADIOS).SetInnerRML(radiosRml(VARIANT_ACT, UnitSettingsEdit::variants(), _edit.isMech()));
    choose(VARIANT_ACT, _edit.isMech() ? std::optional(_edit.variant) : std::nullopt);
    showAlignment();

    _fields.attach(*find(TITLE).GetOwnerDocument());
    _fields.show(choiceOf(COLOR, "Color", UnitSettingsEdit::paintSchemes(), _edit.paintScheme()));
    BoxField pilot = choiceOf(PILOT, "Pilot", _edit.pilots(), _edit.pilot());
    pilot.isEnabled = _edit.isMech();
    _fields.show(pilot);

    enable(EQUIPMENT, !_edit.isInfantry());
    showEquipment();
    put(ENTRY_TIME, _edit.entryTime, UnitSettingsEdit::LONGEST_ENTRY_TIME);
    put(REPAIRS_AT, _edit.repairsAt, static_cast<size_t>(UnitSettingsEdit::LONGEST_REPAIRS_AT));
    allow(REPAIRS_AT, !_edit.isInfantry());
    enable(REPAIRS_NAME, !_edit.isInfantry());
    put(SCRIPT, _edit.script, static_cast<size_t>(UnitSettingsEdit::LONGEST_SCRIPT));
    _fields.show(
        {.id = FOCUS_FIRE, .kind = BoxField::Kind::Check, .name = "Focus fire", .chosen = _edit.focusFire ? 1 : 0});
    showEntry();

    _orders.attach(find(ORDERS), ORDER_COLUMNS);
    showOrders();
    find(std::format("{}-{}", SIDE_ACT, _edit.alignment()).c_str()).Focus();
}

void UnitSettingsBox::showAlignment()
{
    choose(SIDE_ACT, _edit.alignment());
    say(UNIT_NUMBER, _edit.unitNumber());
}

void UnitSettingsBox::showEntry()
{
    choose(ENTRY_ACT, static_cast<int32_t>(_edit.entry));
    allow(ENTRY_TIME, _edit.entry == UnitSettingsEdit::Entry::ComesIn);
}

void UnitSettingsBox::listOrders()
{
    std::vector<PickList::Line> lines;

    for (size_t i = 0; i < _edit.orderCount(); i++)
    {
        lines.push_back({.key = i, .texts = {_edit.orderLine(i)}});
    }

    _orders.setLines(std::move(lines));
    _orders.pick(_edit.shownOrder());
    enable(ORDER_ADD, _edit.canAddOrder());
    enable(ORDER_REMOVE, _edit.canRemoveOrder());
    enable(ORDER_UP, _edit.canMoveOrder(-1));
    enable(ORDER_DOWN, _edit.canMoveOrder(1));
}

void UnitSettingsBox::showOrder()
{
    const OrderEdit& order = _edit.order();
    _fields.show(choiceOf(KIND, "Order", orderKindNames(), order.kind()));

    for (BoxField& field : std::array{choiceOf(ENGAGE_RADIUS, "Engage Radius", order.radii(), order.radius),
                                      choiceOf(TACTIC, "Tactic", order.tactics(), order.tactic),
                                      choiceOf(MOVE_SPEED, "Move Speed", OrderEdit::speeds(), order.isRunning ? 1 : 0)})
    {
        field.isShown = order.hasCommonValues();
        _fields.show(field);
    }

    say(ORDER_DESCRIPTION, readText(order.description()));

    const std::vector<OrderEdit::Place> places = order.places();

    for (size_t i = 0; i < std::size(VALUES); i++)
    {
        const bool isThere = i < order.fields().size() && order.fields()[i] != nullptr;
        BoxField field = isThere ? boxFieldOf(*order.fields()[i], VALUES[i]) : BoxField{.id = VALUES[i]};
        field.name = readText(field.name);
        field.isShown = isThere;
        _fields.show(field);
        takeColumns(find(VALUES[i]), isThere ? places[i].columns : 1);
    }

    _fields.show(numberOfOrder(ROUNDS, "Rounds (0 for no end)", order.rounds, order.hasRounds()));
    const bool canEnd = order.canEnd();
    _fields.show(numberOfOrder(END_AFTER, "End After (sec)", order.endAfter, canEnd));
    _fields.show({.id = END_WHEN_HIT,
                  .kind = BoxField::Kind::Check,
                  .name = "End When Hit",
                  .chosen = order.endsWhenHit ? 1 : 0,
                  .isShown = canEnd});
    _fields.show(numberOfOrder(END_AT_ENEMY, "End at Enemy Within (m)", order.endAtEnemy, canEnd));
    _fields.show(numberOfOrder(END_AT_HEALTH, "End at Health (%)", order.endAtHealth, canEnd));

    for (size_t i = 0; i < std::size(END_TARGETS); i++)
    {
        BoxField field = canEnd ? boxFieldOf(*order.endFields()[i], END_TARGETS[i]) : BoxField{.id = END_TARGETS[i]};
        field.isShown = canEnd;
        _fields.show(field);
    }

    const bool hasEnemies = order.hasCommonValues();
    _fields.show(numberOfOrder(CHASE, "Chase (blank for 650 m)", order.chase, hasEnemies));
    _fields.show(numberOfOrder(LEAST_VALUE, "Least Enemy Value", order.leastValue, hasEnemies));
}

void UnitSettingsBox::showOrders()
{
    showOrder();
    listOrders();
}

void UnitSettingsBox::showPickedOrder()
{
    if (const std::optional<size_t> picked = _orders.picked(); picked.has_value() && *picked != _edit.shownOrder())
    {
        _edit.showOrder(*picked);
        showOrders();
    }
}

void UnitSettingsBox::act(const UiAct& act)
{
    if (const std::optional<BoxFieldChange> changed = _fields.take(act); changed.has_value())
    {
        change(*changed);
    }
    else if (_orders.act(act))
    {
        showPickedOrder();
    }
    else if (act.kind == Rml::EventId::Change && act.name == REPAIRS_AT)
    {
        keepDigits(REPAIRS_AT);
    }
    else if (isClickOn(act, EQUIPMENT) && !_edit.isInfantry())
    {
        editEquipment();
    }
    else if (act.kind == Rml::EventId::Click && !takeOrderButton(act))
    {
        takeRadio(act);
    }
}

void UnitSettingsBox::takeRadio(const UiAct& act)
{
    const std::optional<int32_t> value = wholeNumberOf(act.value);

    if (!value.has_value())
    {
        return;
    }

    if (act.name == SIDE_ACT && *value != _edit.alignment())
    {
        changeAlignment(*value);
    }
    else if (act.name == VARIANT_ACT && _edit.isMech())
    {
        _edit.variant = *value;
        choose(VARIANT_ACT, *value);
    }
    else if (act.name == ENTRY_ACT)
    {
        _edit.entry = static_cast<UnitSettingsEdit::Entry>(*value);
        showEntry();

        if (_edit.entry == UnitSettingsEdit::Entry::ComesIn)
        {
            takeKeys(ENTRY_TIME);
        }
    }
}

void UnitSettingsBox::changeAlignment(int32_t choice)
{
    if (_edit.changeAlignment(choice, ask) == UnitSettingsEdit::SideChange::OrdersReset)
    {
        showOrders();
    }

    showAlignment();
}

bool UnitSettingsBox::takeOrderButton(const UiAct& act)
{
    if (act.name == ORDER_ADD)
    {
        _edit.addOrder();
    }
    else if (act.name == ORDER_REMOVE)
    {
        _edit.removeOrder();
    }
    else if (act.name == ORDER_UP)
    {
        _edit.moveOrder(-1);
    }
    else if (act.name == ORDER_DOWN)
    {
        _edit.moveOrder(1);
    }
    else
    {
        return false;
    }

    showOrders();
    return true;
}

bool UnitSettingsBox::key(SDL_Keycode key)
{
    if (!_orders.hasKeys())
    {
        return false;
    }

    if (isDeleteKey(key))
    {
        _edit.removeOrder();
        showOrders();
        return true;
    }

    const bool isTaken = _orders.key(key);
    showPickedOrder();
    return isTaken;
}

void UnitSettingsBox::change(const BoxFieldChange& change)
{
    OrderEdit& order = _edit.order();
    const std::pair<const char*, int32_t&> choices[] = {{ENGAGE_RADIUS, order.radius}, {TACTIC, order.tactic}};
    const std::pair<const char*, CString&> numbers[] = {{ROUNDS, order.rounds},
                                                        {END_AFTER, order.endAfter},
                                                        {END_AT_ENEMY, order.endAtEnemy},
                                                        {END_AT_HEALTH, order.endAtHealth},
                                                        {CHASE, order.chase},
                                                        {LEAST_VALUE, order.leastValue}};

    if (change.id == KIND)
    {
        _edit.changeKind(change.chosen);
        showOrders();
        return;
    }

    if (change.id == COLOR)
    {
        _edit.choosePaintScheme(change.chosen);
        return;
    }

    if (change.id == PILOT)
    {
        _edit.choosePilot(change.chosen);
        return;
    }

    if (change.id == MOVE_SPEED)
    {
        order.isRunning = change.chosen != 0;
        return;
    }

    if (change.id == END_WHEN_HIT)
    {
        order.endsWhenHit = change.chosen != 0;
        return;
    }

    if (change.id == FOCUS_FIRE)
    {
        _edit.focusFire = change.chosen != 0;
        return;
    }

    for (const auto& [id, chosen] : choices)
    {
        if (change.id == id)
        {
            chosen = change.chosen;
            return;
        }
    }

    for (const auto& [id, typed] : numbers)
    {
        if (change.id == id)
        {
            typed = change.text;
            return;
        }
    }

    // One of its own values, or of what ends it: a pick waits for the map maker.
    for (const auto& [ids, edits] : {std::pair(std::span<const char* const>(VALUES), &order.fields()),
                                     std::pair(std::span<const char* const>(END_TARGETS), &order.endFields())})
    {
        const auto id = std::ranges::find(ids, change.id);

        if (id != ids.end())
        {
            changeValue(*(*edits)[static_cast<size_t>(id - ids.begin())], change, _host);
            showOrder();
        }
    }
}

void UnitSettingsBox::editEquipment()
{
    MissionStock stock;
    std::vector<MoverObject*> units = _edit.unitsToEquip();
    EquipmentBox box(stock, _edit.typeName(), _edit.equipment(), units.size());

    // Left as it was, it's no one's new equipment: the others selected may have their own.
    if (_host.runBox(box) && box.isChanged())
    {
        _edit.setEquipment(box.equipment(), std::move(units));
        showEquipment();
    }
}

void UnitSettingsBox::accept()
{
    using At = UnitSettingsEdit::Refusal::At;
    _edit.entryTime = text(ENTRY_TIME);
    _edit.repairsAt = text(REPAIRS_AT);
    _edit.script = text(SCRIPT);
    const std::optional<UnitSettingsEdit::Refusal> refusal = _edit.accept();

    if (!refusal.has_value())
    {
        end(true);
        return;
    }

    // An order refused is the one shown now.
    showOrders();
    tell(refusal->message);

    if (refusal->at == At::EntryTime)
    {
        takeKeys(ENTRY_TIME);
    }
    else if (refusal->at == At::Equipment)
    {
        takeKeys(EQUIPMENT);
    }
    else if (refusal->at == At::OrderValue)
    {
        _fields.focus(VALUES[refusal->field]);
    }
    else if (refusal->at == At::OrderChase)
    {
        _fields.focus(CHASE);
    }
    else if (refusal->at == At::OrderLeastValue)
    {
        _fields.focus(LEAST_VALUE);
    }
}
