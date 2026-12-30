#include "stdafx.h"
#include "window/ForceBoxes.h"
#include "EditorText.h"
#include "MissionForceText.h"
#include "mission/MCMissionSource.h"
#include "resource.h"
#include "window/WindowNumbers.h"

#include <format>
#include <utility>

namespace
{
    // The elements of the boxes and what they're for.
    constexpr char TITLE[] = "title";
    constexpr char ACCEPT[] = "ok";
    constexpr char MISTAKE[] = "mistake";
    constexpr char NUMBER[] = "number";
    constexpr char TONS_FREE[] = "tons-free";
    constexpr char UNIT_PARTS[] = "unit-parts";
    constexpr char PARTS[] = "parts";
    constexpr char PART_SEARCH[] = "part-search";
    constexpr char PART_ADD[] = "part-add";
    constexpr char TAKE_OFF[] = "take-off";
    constexpr char STOCK[] = "stock";
    constexpr char UNITS[] = "units";
    constexpr char GIVEN[] = "given";
    constexpr char THINGS[] = "things";
    constexpr char THING_SEARCH[] = "thing-search";
    constexpr char THING_ADD[] = "thing-add";
    constexpr char REMOVE[] = "remove";
    constexpr char EQUIPMENT[] = "equipment";
    constexpr char SHOP_START[] = "shop-start";
    constexpr char ONLY_CHANGED[] = "only-changed";
    constexpr char FOR_SALE[] = "for-sale";
    constexpr ForSale FOR_SALE_CHOICES[] = {ForSale::None, ForSale::NoLimit, ForSale::Number};

    constexpr PickList::Column UNIT_COLUMNS[] = {{.title = IDS_COLUMN_PART, .share = 3},
                                                 {.title = IDS_COLUMN_NUMBER, .share = 1},
                                                 {.title = IDS_COLUMN_TONS, .share = 1}};
    constexpr PickList::Column PART_COLUMNS[] = {{.title = IDS_COLUMN_PART, .share = 3},
                                                 {.title = IDS_COLUMN_TONS, .share = 1}};
    constexpr PickList::Column FORCE_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 5},
                                                  {.title = IDS_COLUMN_NUMBER, .share = 2},
                                                  {.title = IDS_COLUMN_EQUIPMENT, .share = 3}};
    constexpr PickList::Column THING_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 2},
                                                  {.title = IDS_COLUMN_KIND, .share = 1}};
    constexpr PickList::Column SALVAGE_COLUMNS[] = {{.title = IDS_COLUMN_PART, .share = 3},
                                                    {.title = IDS_COLUMN_NUMBER, .share = 1}};
    constexpr PickList::Column SALVAGE_PART_COLUMNS[] = {{.title = IDS_COLUMN_PART}};
    constexpr PickList::Column SHOP_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 3},
                                                 {.title = IDS_COLUMN_KIND, .share = 2},
                                                 {.title = IDS_COLUMN_FOR_SALE, .share = 2},
                                                 {.title = IDS_COLUMN_CHANGED_FROM, .share = 2}};

    bool isChangeOf(const UiAct& act, std::string_view field)
    {
        return act.kind == Rml::EventId::Change && act.name == field;
    }

    /// <summary>Whether the keys have left <paramref name="field"/>.</summary>
    bool isLeaving(const UiAct& act, std::string_view field)
    {
        return act.kind == Rml::EventId::Blur && act.name == field;
    }
}

EquipmentBox::EquipmentBox(MissionStock& stock, const std::string& type,
                           std::optional<std::vector<MCNamedCount>> equipment, size_t units)
    : _edit(stock, type, std::move(equipment)), _before(_edit.equipment()), _type(type), _units(units)
{
}

void EquipmentBox::fill()
{
    say(TITLE, equipmentTitle(_type, _units));
    _has.attach(find(UNIT_PARTS), UNIT_COLUMNS);
    _parts.attach(find(PARTS), PART_COLUMNS);
    std::vector<PickList::Line> lines;

    for (const EquipmentEdit::Part& part : _edit.offered())
    {
        lines.push_back({.key = lines.size(), .texts = {part.name.c_str(), tonsText(part.tons)}});
    }

    _parts.setLines(std::move(lines));
    showUnit();
    find(PART_SEARCH).Focus();
}

void EquipmentBox::showUnit()
{
    std::vector<PickList::Line> lines;

    for (const MCNamedCount& part : _edit.has())
    {
        lines.push_back({.key = lines.size(), .texts = carriedPartTexts(_edit, part)});
    }

    _has.setLines(std::move(lines));
    say(TONS_FREE, tonsFreeText(_edit));
    say(MISTAKE, equipmentMistake(_edit).c_str());
    enableButtons();
}

void EquipmentBox::enableButtons()
{
    enable(PART_ADD, _parts.picked().has_value());
    enable(TAKE_OFF, _has.picked().has_value());
    enable(STOCK, !_edit.isStock());
    enable(ACCEPT, _edit.checked().Mistakes.empty());
}

void EquipmentBox::act(const UiAct& act)
{
    if (isChangeOf(act, PART_SEARCH))
    {
        _parts.search(act.typed);
        enableButtons();
    }
    else if (_parts.isDoubleClick(act) || isClickOn(act, PART_ADD))
    {
        add();
    }
    else if (isClickOn(act, TAKE_OFF))
    {
        takeOff();
    }
    else if (isClickOn(act, STOCK))
    {
        _edit.reset();
        showUnit();
    }
    else if (_parts.act(act) || _has.act(act))
    {
        enableButtons();
    }
}

bool EquipmentBox::key(SDL_Keycode key)
{
    if (_has.hasKeys() && isDeleteKey(key))
    {
        takeOff();
        return true;
    }

    PickList* const list = _has.hasKeys() ? &_has : _parts.hasKeys() || hasKeys(PART_SEARCH) ? &_parts : nullptr;

    if (list == nullptr || !list->key(key))
    {
        return false;
    }

    enableButtons();
    return true;
}

void EquipmentBox::add()
{
    const std::optional<size_t> picked = _parts.picked();

    if (!picked.has_value())
    {
        return;
    }

    const std::string& part = _edit.offered()[*picked].name;
    _edit.add(part);
    showUnit();
    const auto line = std::ranges::find(_edit.has(), part, &MCNamedCount::Name);
    _has.pick(static_cast<size_t>(line - _edit.has().begin()));
    enableButtons();
}

void EquipmentBox::takeOff()
{
    if (const std::optional<size_t> picked = _has.picked(); picked.has_value())
    {
        // A copy: its line may go.
        const std::string part = _edit.has()[*picked].Name;
        _edit.takeOff(part);
        showUnit();
        _has.pickLastIfNone();
        enableButtons();
    }
}

void EquipmentBox::accept()
{
    if (_edit.checked().Mistakes.empty())
    {
        end(true);
    }
}

void EquipmentBox::enter()
{
    // Enter adds the part picked, as its button does, rather than closing the box.
    if (_parts.hasKeys() || hasKeys(PART_SEARCH))
    {
        add();
        return;
    }

    accept();
}

void EquipmentBox::update()
{
    _has.update();
    _parts.update();
}

ThingsBox::ThingsBox(ForceEdit edit, ThingsOf thingsOf, std::span<const PickList::Column> given,
                     std::span<const PickList::Column> offered)
    : _edit(std::move(edit)), _things(thingsOf(_stock)), _givenColumns(given), _offeredColumns(offered)
{
}

void ThingsBox::fill()
{
    _lines.attach(find(GIVEN), _givenColumns);
    _thingList.attach(find(THINGS), _offeredColumns);
    _number.attach(find(NUMBER));
    std::vector<PickList::Line> lines;

    for (const ForceThing& thing : _things)
    {
        const CString kind = forceKindText(thing.kind);
        lines.push_back({.key = lines.size(), .texts = {thing.name.c_str(), kind}, .kind = kind});
        lines.back().texts.resize(_offeredColumns.size());
    }

    _thingList.setLines(std::move(lines));
    showGiven();
    find(THING_SEARCH).Focus();
}

void ThingsBox::showGiven()
{
    std::vector<PickList::Line> lines;

    for (std::vector<CString>& texts : forceTexts(_edit))
    {
        texts.resize(_givenColumns.size());
        lines.push_back({.key = lines.size(), .texts = std::move(texts)});
    }

    _lines.setLines(std::move(lines));
    showCount();
    showLine();
}

void ThingsBox::showLine()
{
    const std::optional<size_t> line = _lines.picked();
    const int32_t most = line.has_value() ? _edit.mostOf(*line) : 1;
    // A pilot is one.
    _number.show(most > 1 ? std::optional(_edit.lines()[*line].number) : std::nullopt, most);
    enable(REMOVE, line.has_value());
    enable(THING_ADD, _thingList.picked().has_value());
}

void ThingsBox::act(const UiAct& act)
{
    if (isChangeOf(act, THING_SEARCH))
    {
        _thingList.search(act.typed);
        showLine();
    }
    else if (isChangeOf(act, NUMBER))
    {
        setNumber(act.typed);
    }
    else if (_thingList.isDoubleClick(act) || isClickOn(act, THING_ADD))
    {
        add();
    }
    else if (isClickOn(act, REMOVE))
    {
        remove();
    }
    else if (_lines.act(act) || _thingList.act(act) || isLeaving(act, NUMBER))
    {
        showLine();
    }
}

bool ThingsBox::key(SDL_Keycode key)
{
    if (_lines.hasKeys() && isDeleteKey(key))
    {
        remove();
        return true;
    }

    PickList* const list = _lines.hasKeys()                                ? &_lines
                           : _thingList.hasKeys() || hasKeys(THING_SEARCH) ? &_thingList
                                                                           : nullptr;

    if (list == nullptr || !list->key(key))
    {
        return false;
    }

    showLine();
    return true;
}

void ThingsBox::add()
{
    if (const std::optional<size_t> thing = _thingList.picked(); thing.has_value())
    {
        const size_t line = _edit.add(_things[*thing]);
        showGiven();
        _lines.pick(line);
        showLine();
    }
}

void ThingsBox::remove()
{
    if (const std::optional<size_t> line = _lines.picked(); line.has_value())
    {
        _edit.remove(*line);
        // The one after it takes its place, picked.
        showGiven();
        _lines.pickLastIfNone();
        showLine();
    }
}

void ThingsBox::setNumber(const std::string& typed)
{
    const std::optional<int32_t> number = _number.typed(typed);
    const std::optional<size_t> line = _lines.picked();

    if (number.has_value() && line.has_value())
    {
        _edit.setNumber(*line, *number);
        std::vector<CString> texts = forceLineTexts(_edit, *line);
        texts.resize(_givenColumns.size());
        _lines.setTexts(*line, std::move(texts));
        showCount();
    }
}

void ThingsBox::accept()
{
    if (_number.lacksNumber())
    {
        showLine();
        _number.takeKeys();
        return;
    }

    end(true);
}

void ThingsBox::enter()
{
    // Enter adds what's picked, as its button does, rather than closing the box.
    if (_thingList.hasKeys() || hasKeys(THING_SEARCH))
    {
        add();
        return;
    }

    accept();
}

void ThingsBox::update()
{
    _lines.update();
    _thingList.update();
}

StartingForceBox::StartingForceBox(const MCMissionForce& force, BoxRunner run)
    : ThingsBox(ForceEdit(force), forceThings, FORCE_COLUMNS, THING_COLUMNS), _run(std::move(run))
{
}

void StartingForceBox::showCount()
{
    say(UNITS, forceUnitsText(_edit));
    const std::string mistake = _edit.mistake();
    say(MISTAKE, mistake.c_str());
    enable(ACCEPT, mistake.empty());
}

void StartingForceBox::showLine()
{
    ThingsBox::showLine();
    const std::optional<size_t> line = _lines.picked();
    enable(EQUIPMENT, line.has_value() && _edit.unitOf(*line) != nullptr);
}

void StartingForceBox::act(const UiAct& act)
{
    if (_lines.isDoubleClick(act) || isClickOn(act, EQUIPMENT))
    {
        editEquipment();
        return;
    }

    ThingsBox::act(act);
}

void StartingForceBox::editEquipment()
{
    const std::optional<size_t> line = _lines.picked();
    const MCStartingUnit* unit = line.has_value() ? _edit.unitOf(*line) : nullptr;

    if (unit == nullptr)
    {
        return;
    }

    if (EquipmentBox box(_stock, unit->Type, unit->Equipment, static_cast<size_t>(unit->Number)); _run(box))
    {
        _edit.setEquipment(*line, box.equipment());
        showGiven();
    }
}

void StartingForceBox::accept()
{
    if (_edit.mistake().empty())
    {
        ThingsBox::accept();
    }
}

SalvageBox::SalvageBox(std::string type, const std::vector<MCNamedCount>& salvage)
    : ThingsBox(ForceEdit({.Units = {}, .Pilots = {}, .Parts = salvage}, MCMissionLimit::Salvage), partThings,
                SALVAGE_COLUMNS, SALVAGE_PART_COLUMNS)
    , _type(std::move(type))
{
}

void SalvageBox::fill()
{
    say(TITLE, salvageTitle(_type));
    ThingsBox::fill();
}

ShopBox::ShopBox(const MCMissionShop& shop, MCShopStart base) : _edit(_stock, shop, base)
{
}

void ShopBox::fill()
{
    std::string starts;

    for (size_t start = 0; start < SHOP_STARTS; start++)
    {
        starts += std::format("<option value=\"{}\"{}>{}</option>", start,
                              start == static_cast<size_t>(_edit.start()) ? " selected=\"\"" : "",
                              uiText(shopStartText(start)));
    }

    find(SHOP_START).SetInnerRML(starts);
    _things.attach(find(THINGS), SHOP_COLUMNS, true);
    _number.attach(find(NUMBER));
    showThings();
    find(THING_SEARCH).Focus();
}

void ShopBox::showThings()
{
    std::vector<PickList::Line> lines;

    for (size_t line = 0; line < _edit.lines().size(); line++)
    {
        if (const ShopEdit::Line& thing = _edit.lines()[line]; !_onlyChanged || thing.forSale != thing.starts)
        {
            lines.push_back({.key = line, .texts = shopLineTexts(thing), .kind = forceKindText(thing.kind)});
        }
    }

    _things.setLines(std::move(lines));
    showPicked();
}

void ShopBox::showPicked()
{
    const ShopChoice shown = shopChoiceOf(_edit, _things.allPicked());

    for (const ForSale choice : FOR_SALE_CHOICES)
    {
        const std::string button = std::format("{}-{}", FOR_SALE, static_cast<int32_t>(choice));
        enable(button.c_str(), shown.canChoose && (choice != ForSale::NoLimit || shown.canHaveNoLimit));
    }

    choose(FOR_SALE, shown.choice.has_value() ? std::optional(static_cast<int32_t>(*shown.choice)) : std::nullopt);
    _number.show(shown.number, shown.most);
}

void ShopBox::sellPicked(int32_t count)
{
    for (const size_t line : _things.allPicked())
    {
        _edit.setForSale(line, count);
        _things.setTexts(line, shopLineTexts(_edit.lines()[line]));
    }
}

void ShopBox::takeChoice(const std::string& value)
{
    const auto choice = std::ranges::find(FOR_SALE_CHOICES, wholeNumberOf(value).value_or(-1),
                                          [](ForSale made) { return static_cast<int32_t>(made); });

    if (choice == std::ranges::end(FOR_SALE_CHOICES))
    {
        return;
    }

    sellPicked(shopChoiceOf(_edit, _things.allPicked()).countFor(*choice));
    showPicked();

    if (*choice == ForSale::Number)
    {
        _number.takeKeys();
    }
}

void ShopBox::act(const UiAct& act)
{
    if (isChangeOf(act, THING_SEARCH))
    {
        _things.search(act.typed);
        showPicked();
    }
    else if (isChangeOf(act, SHOP_START))
    {
        const auto start = wholeNumberOf<size_t>(act.typed);

        if (start.has_value() && *start < SHOP_STARTS && static_cast<MCShopStart>(*start) != _edit.start())
        {
            _edit.setStart(static_cast<MCShopStart>(*start));
            showThings();
        }
    }
    else if (isChangeOf(act, NUMBER))
    {
        if (const std::optional<int32_t> number = _number.typed(act.typed); number.has_value())
        {
            sellPicked(*number);
        }
    }
    else if (isClickOn(act, ONLY_CHANGED))
    {
        _onlyChanged = !_onlyChanged;
        find(ONLY_CHANGED).SetClass("on", _onlyChanged);
        showThings();
    }
    else if (isClickOn(act, FOR_SALE))
    {
        takeChoice(act.value);
    }
    else if (_things.act(act) || isLeaving(act, NUMBER))
    {
        showPicked();
    }
}

bool ShopBox::key(SDL_Keycode key)
{
    if ((!_things.hasKeys() && !hasKeys(THING_SEARCH)) || !_things.key(key))
    {
        return false;
    }

    showPicked();
    return true;
}

void ShopBox::accept()
{
    if (_number.lacksNumber())
    {
        showPicked();
        _number.takeKeys();
        return;
    }

    end(true);
}

void ShopBox::enter()
{
    // Enter in the search goes on to what it found, rather than closing the box.
    if (hasKeys(THING_SEARCH))
    {
        _things.takeKeys();
        return;
    }

    accept();
}
