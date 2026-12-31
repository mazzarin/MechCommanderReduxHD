#include "stdafx.h"
#include "window/EventBoxes.h"
#include "EditorText.h"
#include "EventSettingsLayout.h"
#include "MissionForceText.h"
#include "mission/MCMissionSource.h"
#include "window/ForceBoxes.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/ElementUtilities.h>

#include <format>
#include <utility>

namespace
{
    // The elements of the boxes and what they're for.
    constexpr char ACCEPT[] = "ok";
    constexpr char FINDING[] = "finding";

    constexpr char EVENTS[] = "events";
    constexpr char NAME[] = "name";
    constexpr char TIMES[] = "times";
    constexpr char ADD[] = "add";
    constexpr char COPY[] = "copy";
    constexpr char DELETE_EVENT[] = "delete";
    constexpr char UP[] = "up";
    constexpr char DOWN[] = "down";
    constexpr char LINE_ADD[] = "line-add";
    constexpr char LINE_EDIT[] = "line-edit";
    constexpr char LINE_REMOVE[] = "line-remove";
    constexpr char LINE_UP[] = "line-up";
    constexpr char LINE_DOWN[] = "line-down";

    /// <summary>An event's list, and the button that adds to it: of <see cref="EVENT_LISTS"/>.</summary>
    struct ListElements
    {
        const char* list;
        const char* add;
    };

    constexpr ListElements LIST_ELEMENTS[] = {{"when", "when-add"}, {"only-if", "only-if-add"}, {"do", "do-add"}};
    static_assert(std::size(LIST_ELEMENTS) == std::size(EVENT_LISTS));

    constexpr char TITLE[] = "title";
    constexpr char KIND[] = "kind";
    constexpr char NOT[] = "not";
    constexpr char SETTINGS[] = "settings";
    constexpr char PICK[] = "pick";
    constexpr char AMONG_ADD[] = "among-add";
    constexpr char AMONG_EDIT[] = "among-edit";
    constexpr char AMONG_REMOVE[] = "among-remove";
    /// <summary>What the element of a setting is called, before its place; and that of a cell's row, and a list, after it.</summary>
    constexpr std::string_view SETTING = "setting-";
    constexpr std::string_view ROW = "-row";
    constexpr std::string_view LIST = "-list";

    constexpr PickList::Column EVENT_COLUMNS[] = {{.title = 0, .share = 2}, {.title = 0, .share = 3}};
    constexpr PickList::Column LINE_COLUMNS[] = {{.title = 0, .share = 1}};
    constexpr PickList::Column NAME_COLUMNS[] = {
        {.title = 0, .share = 5}, {.title = 0, .share = 4}, {.title = 0, .share = 2}};

    /// <summary>A dialog unit of Windows' box, in points.</summary>
    constexpr float UNIT_WIDTH = 1.75f;
    constexpr float UNIT_HEIGHT = 1.875f;
    /// <summary>From a setting's top to its field's, under its caption, in points (look.rcss' label).</summary>
    constexpr float CAPTION_HEIGHT = 22.0f;
    /// <summary>What is beside the text in a drop-down list, in points (look.rcss' select).</summary>
    constexpr float DROP_DOWN_SIDES = 42.0f;
    /// <summary>From one of a list's buttons to the next, in points.</summary>
    constexpr float BUTTON_STEP = 34.0f;

    /// <summary>Shows what a box says of what's in it, after its sign.</summary>
    void showRemark(Rml::Element& line, const EventRemark& remark)
    {
        line.SetClass("quiet", remark.tone == FindingTone::Warning);
        line.SetInnerRML(std::format("{}<div>{}</div>", signRml(remark.tone), uiText(remark.text)));
    }

    std::vector<PickList::Line> pickLinesOf(std::vector<EventListLine> lines)
    {
        std::vector<PickList::Line> listed;

        for (EventListLine& line : lines)
        {
            listed.push_back({.key = listed.size(), .texts = std::move(line.texts), .sign = line.sign});
        }

        return listed;
    }

    std::string idOf(size_t setting)
    {
        return std::format("{}{}", SETTING, setting);
    }

    std::string rowIdOf(size_t setting)
    {
        return idOf(setting).append(ROW);
    }

    /// <summary>The setting whose element is <paramref name="id"/>, or has it in it; none for another's.</summary>
    std::optional<size_t> settingOf(std::string_view id)
    {
        if (!id.starts_with(SETTING))
        {
            return std::nullopt;
        }

        const std::string_view rest = id.substr(SETTING.size());
        return wholeNumberOf<size_t>(rest.substr(0, rest.find('-')));
    }

    /// <summary>A setting's place in the box, from its settings' corner; <paramref name="under"/> points further down.</summary>
    std::string styleOf(int left, int top, int width, float under = 0.0f)
    {
        return std::format("style=\"left: {}dp; top: {}dp; width: {}dp;\"", static_cast<float>(left) * UNIT_WIDTH,
                           static_cast<float>(top) * UNIT_HEIGHT + under, static_cast<float>(width) * UNIT_WIDTH);
    }

    std::string buttonRml(const char* act, size_t setting, UINT text, int left, int top, float under)
    {
        return std::format("<button id=\"{0}-{1}\" class=\"push\" act=\"{1}\" value=\"{2}\" {3}>{4}</button>",
                           idOf(setting), act, setting, styleOf(left, top, EventSettings::COLUMN_WIDTH, under),
                           uiText(resourceText(text)));
    }

    /// <summary>The elements of a setting in its place: its fields are made in theirs (BoxFields).</summary>
    std::string rmlOf(const EventSetting& setting, size_t index, const EventSettingPlace& place)
    {
        const std::string id = idOf(index);
        const auto fieldRml = [](const std::string& field, const std::string& style)
        { return std::format("<div id=\"{}\" class=\"field\" {}></div>", field, style); };

        if (EventSettings::isList(setting))
        {
            std::string rml =
                std::format("<div {}><div class=\"label\">{}</div><div id=\"{}{}\" class=\"table\"></div></div>",
                            styleOf(place.left, place.top, place.width), uiText(shownText(setting.caption)), id, LIST);

            if (setting.kind == EventSettingKind::Names)
            {
                return rml + buttonRml(PICK, index, IDS_PICK_ON_MAP, *place.button, place.top, CAPTION_HEIGHT);
            }

            float under = CAPTION_HEIGHT;

            for (const auto& [act, text] : {std::pair(AMONG_ADD, IDS_LIST_ADD), std::pair(AMONG_EDIT, IDS_LIST_EDIT),
                                            std::pair(AMONG_REMOVE, IDS_LIST_REMOVE)})
            {
                rml += buttonRml(act, index, text, *place.button, place.top, under);
                under += BUTTON_STEP;
            }

            return rml;
        }

        // A salvage's field has its own button in it.
        const int width =
            setting.kind == EventSettingKind::Salvage ? EventSettings::widthOf(EventSettings::COLUMNS) : place.width;
        std::string rml = fieldRml(id, styleOf(place.left, place.top, width));

        if (setting.kind == EventSettingKind::Cell)
        {
            const int row = place.left + place.width + DialogLayout::APART_GAP;
            rml += fieldRml(rowIdOf(index), styleOf(row, place.top, place.width, CAPTION_HEIGHT));
        }

        return place.button.has_value() && setting.kind != EventSettingKind::Salvage
                   ? rml + buttonRml(PICK, index, IDS_PICK_ON_MAP, *place.button, place.top, CAPTION_HEIGHT)
                   : rml;
    }

    /// <summary>The field of a setting that is no list, and of a cell its column.</summary>
    BoxField fieldOf(const EventSetting& setting, size_t index, const EventPartEdit& edit)
    {
        BoxField field{.id = idOf(index), .name = shownText(setting.caption)};

        switch (setting.kind)
        {
            case EventSettingKind::Choice:
            {
                field.kind = BoxField::Kind::Choice;
                std::ranges::transform(setting.choices, std::back_inserter(field.choices), shownText);
                field.chosen = setting.value.value_or(-1);
                break;
            }
            case EventSettingKind::Number:
            {
                // Digits alone, but where less than none can be meant.
                field.kind = setting.least < 0 ? BoxField::Kind::Text : BoxField::Kind::Number;
                field.text = EventSettings::numberText(setting.value, setting.least);
                field.longest = EventSettings::NUMBER_CHARS;
                break;
            }
            case EventSettingKind::Salvage:
            {
                field.kind = BoxField::Kind::Pick;
                field.text = salvageText(edit.salvage());
                field.button = resourceText(IDS_EVENT_SALVAGE);
                break;
            }
            case EventSettingKind::Cell:
            {
                field.kind = BoxField::Kind::Number;
                field.text = EventSettings::numberText(setting.col);
                field.longest = EventSettings::CELL_CHARS;
                break;
            }
            default:
            {
                field.text = shownText(setting.text);
                field.longest = setting.kind == EventSettingKind::Clock ? EventSettings::CLOCK_CHARS : setting.most;
                break;
            }
        }

        return field;
    }
}

void EventsBox::fill()
{
    _fields.attach(*find(EVENTS).GetOwnerDocument());
    _events.attach(find(EVENTS), EVENT_COLUMNS);
    _events.setEmptyText(resourceText(IDS_EVENTS_NONE));

    for (size_t list = 0; list < std::size(EVENT_LISTS); list++)
    {
        _lines[list].attach(find(LIST_ELEMENTS[list].list), LINE_COLUMNS);
    }

    showEvent();

    // The first thing to do: the list, or adding to an empty one.
    if (_box.event().has_value())
    {
        _events.takeKeys();
    }
    else
    {
        takeKeys(ADD);
    }
}

void EventsBox::showLists()
{
    _events.setLines(pickLinesOf(_box.events()));

    for (const EventListWords& words : EVENT_LISTS)
    {
        listOf(words.list).setEmptyText(_box.emptyText(words.list));
        listOf(words.list).setLines(pickLinesOf(_box.lines(words.list)));
    }
}

void EventsBox::showPicks()
{
    if (const std::optional<size_t> event = _box.event(); event.has_value())
    {
        _events.pick(*event);
    }

    const std::optional<EventLine>& at = _box.line();

    for (const EventListWords& words : EVENT_LISTS)
    {
        if (at.has_value() && at->list == words.list)
        {
            listOf(words.list).pick(at->line);
        }
        else
        {
            listOf(words.list).pickNone();
        }
    }
}

void EventsBox::showEvent()
{
    showLists();
    showPicks();
    _fields.show({.id = NAME,
                  .text = _box.name(),
                  .longest = static_cast<int32_t>(MCMissionLimit::Name),
                  .isEnabled = _box.canRename()});
    showState();
}

void EventsBox::enableButton(const char* id, bool isEnabled, PickList& next)
{
    if (!isEnabled && hasKeys(id))
    {
        next.takeKeys();
    }

    enable(id, isEnabled);
}

void EventsBox::showState()
{
    const bool hasEvent = _box.event().has_value();
    const std::optional<EventLine>& at = _box.line();
    enableButton(ADD, _box.canAdd(), _events);
    enableButton(COPY, _box.canCopy(), _events);
    enableButton(DELETE_EVENT, hasEvent, _events);
    enableButton(UP, _box.canMoveEvent(-1), _events);
    enableButton(DOWN, _box.canMoveEvent(1), _events);
    _fields.show({.id = TIMES,
                  .kind = BoxField::Kind::Choice,
                  .choices = _box.timesChoices(),
                  .chosen = hasEvent ? _box.times() : -1,
                  .isEnabled = hasEvent});

    for (size_t list = 0; list < std::size(EVENT_LISTS); list++)
    {
        enableButton(LIST_ELEMENTS[list].add, _box.canAddLine(EVENT_LISTS[list].list), _lines[list]);
    }

    PickList& used = listOf(at.has_value() ? at->list : EventList::When);
    enableButton(LINE_EDIT, _box.canEditLine(), used);
    enableButton(LINE_REMOVE, at.has_value(), used);
    enableButton(LINE_UP, _box.canMoveLine(-1), used);
    enableButton(LINE_DOWN, _box.canMoveLine(1), used);
    showRemark(find(FINDING), _box.remark());
    enable(ACCEPT, _box.canAccept());
}

void EventsBox::act(const UiAct& act)
{
    if (const std::optional<BoxFieldChange> changed = _fields.take(act); changed.has_value())
    {
        if (changed->id == NAME)
        {
            _box.typeName(changed->text);
        }
        else
        {
            _box.setTimes(changed->chosen);
            showLists();
        }

        showState();
    }
    else if (act.name == NAME && act.kind == Rml::EventId::Blur)
    {
        if (_box.leaveName())
        {
            showEvent();
        }
    }
    else if (_events.isDoubleClick(act))
    {
        _fields.focus(NAME);
    }
    else if (_events.act(act))
    {
        takeEventPick();
    }
    else if (act.kind == Rml::EventId::Click)
    {
        press(act.name, act.value);
    }
    else
    {
        for (const EventListWords& words : EVENT_LISTS)
        {
            if (listOf(words.list).isDoubleClick(act))
            {
                openLine(words.list, listOf(words.list).picked());
                return;
            }

            if (listOf(words.list).act(act))
            {
                takeLinePick(words.list);
                return;
            }
        }
    }
}

void EventsBox::press(std::string_view name, const std::string& value)
{
    if (name == ADD || name == COPY)
    {
        name == ADD ? _box.add() : _box.copy();
        showEvent();
        // Its name is a number until it's given one.
        _fields.focus(NAME);
    }
    else if (name == DELETE_EVENT)
    {
        deleteEvent();
    }
    else if (name == UP || name == DOWN)
    {
        _box.moveEvent(name == UP ? -1 : 1);
        showEvent();
    }
    else if (const auto list = wholeNumberOf(value); name == LINE_ADD && list.has_value())
    {
        openLine(static_cast<EventList>(*list), std::nullopt);
    }
    else if (const std::optional<EventLine> at = _box.line(); name == LINE_EDIT && at.has_value())
    {
        openLine(at->list, at->line);
    }
    else if (name == LINE_REMOVE)
    {
        removeLine();
    }
    else if (name == LINE_UP || name == LINE_DOWN)
    {
        _box.moveLine(name == LINE_UP ? -1 : 1);
        showLists();
        showPicks();
        showState();
    }
}

void EventsBox::takeEventPick()
{
    if (const std::optional<size_t> picked = _events.picked(); picked.has_value() && picked != _box.event())
    {
        _box.pickEvent(*picked);
        showEvent();
    }
}

void EventsBox::takeLinePick(EventList list)
{
    if (const std::optional<size_t> picked = listOf(list).picked(); picked.has_value())
    {
        _box.pickLine(EventLine{.list = list, .line = *picked});
        showPicks();
        showState();
    }
}

void EventsBox::deleteEvent()
{
    _box.remove();
    showEvent();
}

void EventsBox::removeLine()
{
    _box.removeLine();
    showLists();
    showPicks();
    showState();
}

bool EventsBox::key(SDL_Keycode key)
{
    if (_events.hasKeys())
    {
        if (isDeleteKey(key))
        {
            deleteEvent();
            return true;
        }

        const bool isTaken = _events.key(key);
        takeEventPick();
        return isTaken;
    }

    const auto* const words =
        std::ranges::find_if(EVENT_LISTS, [this](const EventListWords& list) { return listOf(list.list).hasKeys(); });

    if (words == std::end(EVENT_LISTS))
    {
        return false;
    }

    PickList& list = listOf(words->list);

    if (isDeleteKey(key))
    {
        // A list can have the keys with the line picked in another.
        if (list.picked().has_value())
        {
            removeLine();
        }

        return true;
    }

    const bool isTaken = list.key(key);
    takeLinePick(words->list);
    return isTaken;
}

void EventsBox::enter()
{
    // A name typed, what sets the event off is next.
    if (find(NAME).Contains(find(NAME).GetContext()->GetFocusElement()))
    {
        listOf(EventList::When).takeKeys();
        return;
    }

    // Enter does what a double click does, rather than closing the box.
    if (_events.hasKeys())
    {
        if (_box.event().has_value())
        {
            _fields.focus(NAME);
        }

        return;
    }

    for (const EventListWords& words : EVENT_LISTS)
    {
        if (listOf(words.list).hasKeys())
        {
            openLine(words.list, listOf(words.list).picked());
            return;
        }
    }

    accept();
}

void EventsBox::openLine(EventList list, std::optional<size_t> line)
{
    std::optional<EventPartEdit> edit = _box.editLine(list, line);

    if (!edit.has_value())
    {
        return;
    }

    EventPartBox box(*std::move(edit), resourceText(wordsOf(list).title), _map, _host, [this] { _box.refresh(); });
    const bool isTaken = _host.runBox(box);
    _box.endLine(list, line, isTaken ? std::optional(box.part()) : std::nullopt);
    showLists();
    showPicks();
    showState();
    listOf(list).takeKeys();
}

void EventsBox::accept()
{
    // The Enter key leaves the field as it is.
    if (_box.takeName())
    {
        showEvent();
    }

    if (_box.canAccept())
    {
        _isMapChanged = _box.put();
        end(true);
    }
}

void EventsBox::cancel()
{
    if (_box.takeName())
    {
        showEvent();
    }

    if (!_box.isChanged() || showMessageBox(resourceText(IDS_EVENTS_LEAVE), resourceText(IDS_EVENTS),
                                            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
    {
        end(false);
    }
}

void EventsBox::update()
{
    _events.update();
    std::ranges::for_each(_lines, &PickList::update);
}

EventPartBox::EventPartBox(EventPartEdit edit, CString title, EditorMap& map, WindowBoxHost& host,
                           std::function<void()> refresh)
    : _edit(std::move(edit)), _title(std::move(title)), _map(map), _host(host), _refresh(std::move(refresh))
{
}

void EventPartBox::fill()
{
    say(TITLE, _title);
    _fields.attach(*find(TITLE).GetOwnerDocument());
    CString kindName = resourceText(wordsOf(_edit.list()).kinds);
    // The mark of Windows' key for it.
    kindName.Remove('&');
    BoxField kind{.id = KIND, .kind = BoxField::Kind::Choice, .name = std::move(kindName)};
    std::ranges::transform(_edit.kinds(), std::back_inserter(kind.choices),
                           [](std::string_view name) { return shownText(std::string(name)); });
    kind.chosen = static_cast<int32_t>(_edit.kind());
    _fields.show(kind);
    _fields.show({.id = NOT,
                  .kind = BoxField::Kind::Check,
                  .name = "Not",
                  .chosen = _edit.isNot() ? 1 : 0,
                  .isShown = _edit.canBeNot()});
    // RmlUi knows the letters' face, which hasRoom measures by, once the document is laid out.
    find(SETTINGS).GetOwnerDocument()->UpdateDocument();
    place();
    _fields.focus(KIND);
}

bool EventPartBox::hasRoom(const std::vector<std::string>& choices, int width) const
{
    Rml::Element& settings = find(SETTINGS);
    const float room = (static_cast<float>(width) * UNIT_WIDTH - DROP_DOWN_SIDES) *
                       settings.GetContext()->GetDensityIndependentPixelRatio();
    return std::ranges::all_of(
        choices, [&settings, room](const std::string& choice)
        { return static_cast<float>(Rml::ElementUtilities::GetStringWidth(&settings, choice)) <= room; });
}

std::optional<EventSettingId> EventPartBox::focusedSetting() const
{
    for (const Rml::Element* element = find(SETTINGS).GetContext()->GetFocusElement(); element != nullptr;
         element = element->GetParentNode())
    {
        if (const std::optional<size_t> index = settingOf(element->GetId());
            index.has_value() && *index < _settings.size())
        {
            return _settings[*index].id;
        }
    }

    return std::nullopt;
}

void EventPartBox::focus(EventSettingId id)
{
    const auto setting = std::ranges::find(_settings, id, &EventSetting::id);

    if (setting == _settings.end())
    {
        _fields.focus(KIND);
    }
    else if (EventSettings::isList(*setting))
    {
        _list->takeKeys();
    }
    else
    {
        _fields.focus(idOf(static_cast<size_t>(setting - _settings.begin())));
    }
}

void EventPartBox::place()
{
    const std::optional<EventSettingId> kept = focusedSetting();
    _settings = _edit.settings();
    const EventSettings::Layout layout = EventSettings::layoutOf(
        _settings, [this](const std::vector<std::string>& choices, int width) { return hasRoom(choices, width); });
    std::string rml;

    // Tab goes from the top down: the lists are the last.
    for (const bool lists : {false, true})
    {
        for (size_t i = 0; i < _settings.size(); i++)
        {
            rml += EventSettings::isList(_settings[i]) == lists ? rmlOf(_settings[i], i, layout.places[i]) : "";
        }
    }

    _list.reset();
    Rml::Element& settings = find(SETTINGS);
    settings.SetInnerRML(rml);
    settings.SetProperty("height", std::format("{}dp", static_cast<float>(layout.height) * UNIT_HEIGHT));
    // A kind with nothing to set leaves no gap for it.
    settings.SetClass("empty", layout.height == 0);

    for (size_t i = 0; i < _settings.size(); i++)
    {
        const EventSetting& setting = _settings[i];

        if (EventSettings::isList(setting))
        {
            fillList(i);
            continue;
        }

        _fields.show(fieldOf(setting, i, _edit));

        if (setting.kind == EventSettingKind::Cell)
        {
            _fields.show({.id = rowIdOf(i),
                          .kind = BoxField::Kind::Number,
                          .text = EventSettings::numberText(setting.row),
                          .longest = EventSettings::CELL_CHARS});
        }
    }

    if (kept.has_value())
    {
        focus(*kept);
    }

    showChange();
}

void EventPartBox::fillList(size_t index)
{
    const EventSetting& setting = _settings[index];
    Rml::Element& element = find(idOf(index).append(LIST).c_str());
    std::vector<PickList::Line> lines;
    _listed = index;
    _list.emplace();

    if (setting.kind == EventSettingKind::Names)
    {
        _list->attach(element, NAME_COLUMNS);
        _list->setEmptyText(shownText(setting.nothing));

        for (const EventName& name : setting.names)
        {
            lines.push_back({.key = lines.size(),
                             .texts = {shownText(name.name), shownText(name.type), shownText(name.side)},
                             .tick = name.isTicked});
        }
    }
    else
    {
        _list->attach(element, LINE_COLUMNS);

        for (const std::string& sentence : _edit.among())
        {
            lines.push_back({.key = lines.size(), .texts = {shownText(sentence)}});
        }
    }

    _list->setLines(std::move(lines));
}

bool EventPartBox::hasAmong() const
{
    return _list.has_value() && _settings[_listed].kind == EventSettingKind::Parts;
}

std::optional<size_t> EventPartBox::pickedAmong() const
{
    return hasAmong() ? _list->picked() : std::nullopt;
}

void EventPartBox::showChange()
{
    if (EventSettings::shapesOf(_edit.settings()) != EventSettings::shapesOf(_settings))
    {
        place();
        return;
    }

    const std::optional<size_t> among = pickedAmong();

    if (hasAmong())
    {
        const auto enableIn = [this](const char* act, bool isEnabled)
        { enable(std::format("{}-{}", idOf(_listed), act).c_str(), isEnabled); };
        enableIn(AMONG_ADD, _edit.canAddAmong());
        enableIn(AMONG_EDIT, among.has_value() && _edit.canEditAmong(*among));
        enableIn(AMONG_REMOVE, among.has_value());
    }

    const EventRemark remark = eventPartRemark(_edit, among);
    showRemark(find(FINDING), remark);
    enable(ACCEPT, remark.tone != FindingTone::Mistake);
}

std::optional<int32_t> EventPartBox::numberIn(const std::string& id) const
{
    return wholeNumberOf(std::string_view(_fields.text(id).GetString()));
}

void EventPartBox::change(const BoxFieldChange& change)
{
    if (change.id == KIND)
    {
        _edit.setKind(static_cast<size_t>(change.chosen));
        place();
        return;
    }

    if (change.id == NOT)
    {
        _edit.setNot(change.chosen != 0);
        showChange();
        return;
    }

    const std::optional<size_t> index = settingOf(change.id);

    if (!index.has_value() || *index >= _settings.size())
    {
        return;
    }

    const EventSetting& setting = _settings[*index];

    switch (setting.kind)
    {
        case EventSettingKind::Choice:
            _edit.setValue(setting.id, change.chosen);
            break;
        case EventSettingKind::Number:
            _edit.setValue(setting.id, numberIn(change.id));
            break;
        case EventSettingKind::Cell:
            _edit.setCell(setting.id, numberIn(idOf(*index)), numberIn(rowIdOf(*index)));
            break;
        case EventSettingKind::Salvage:
        {
            editSalvage(change, *index);
            break;
        }
        default:
            _edit.setText(setting.id, MCWindows1252::Utf8Of(change.text.GetString()));
            break;
    }

    showChange();
}

void EventPartBox::editSalvage(const BoxFieldChange& change, size_t index)
{
    if (change.kind == BoxFieldChange::Kind::Clear)
    {
        _edit.setSalvage({});
    }
    else if (SalvageBox box(_edit.salvageOwner(), _edit.salvage()); _host.runBox(box))
    {
        _edit.setSalvage(box.salvage());
    }

    _fields.show(fieldOf(_settings[index], index, _edit));
}

void EventPartBox::turnTick(size_t name)
{
    EventSetting& setting = _settings[_listed];
    bool& isTicked = setting.names[name].isTicked;
    isTicked = !isTicked;
    _list->setTick(name, isTicked);
    _edit.setTicked(setting.id, name, isTicked);
    showChange();
}

void EventPartBox::act(const UiAct& act)
{
    if (const std::optional<BoxFieldChange> changed = _fields.take(act); changed.has_value())
    {
        change(*changed);
    }
    else if (const std::optional<size_t> index = wholeNumberOf<size_t>(act.value);
             isClickOn(act, PICK) && index.has_value() && *index < _settings.size())
    {
        pickOnMap(*index);
    }
    else if (isClickOn(act, AMONG_ADD))
    {
        editAmong(std::nullopt);
    }
    else if (isClickOn(act, AMONG_REMOVE))
    {
        removeAmong();
    }
    else if (const std::optional<size_t> among = pickedAmong();
             among.has_value() && (isClickOn(act, AMONG_EDIT) || _list->isDoubleClick(act)))
    {
        editAmong(among);
    }
    else if (const std::optional<size_t> name = _list.has_value() ? _list->tickOf(act) : std::nullopt; name.has_value())
    {
        turnTick(*name);
    }
    else if (_list.has_value() && _list->act(act))
    {
        showChange();
    }
}

bool EventPartBox::key(SDL_Keycode key)
{
    if (!_list.has_value() || !_list->hasKeys())
    {
        return false;
    }

    if (hasAmong() && isDeleteKey(key))
    {
        removeAmong();
        return true;
    }

    if (const std::optional<size_t> picked = _list->picked(); key == SDLK_SPACE && !hasAmong() && picked.has_value())
    {
        turnTick(*picked);
        return true;
    }

    const bool isTaken = _list->key(key);
    showChange();
    return isTaken;
}

void EventPartBox::accept()
{
    if (_edit.mistake().empty())
    {
        end(true);
    }
}

void EventPartBox::enter()
{
    // Enter edits the condition picked, as a double click does, rather than closing the box.
    if (hasAmong() && _list->hasKeys())
    {
        if (const std::optional<size_t> among = pickedAmong(); among.has_value())
        {
            editAmong(among);
        }

        return;
    }

    accept();
}

void EventPartBox::update()
{
    if (_list.has_value())
    {
        _list->update();
    }
}

void EventPartBox::pickOnMap(size_t index)
{
    const EventSettingId id = _settings[index].id;

    if (const std::optional<MapPick> pick = _host.pickOnMap(eventPickMode(_edit, id)); pick.has_value())
    {
        setEventPick(_edit, id, _map, pick->point);
    }

    // The map may have changed since the pick was asked for.
    _refresh();
    place();
}

void EventPartBox::editAmong(std::optional<size_t> line)
{
    if (line.has_value() ? !_edit.canEditAmong(*line) : !_edit.canAddAmong())
    {
        return;
    }

    EventPartBox box(_edit.editAmong(line), resourceText(amongTitleOf(_edit)), _map, _host, _refresh);

    if (_host.runBox(box))
    {
        _edit.setAmong(line, box.part());
        line = line.value_or(_edit.among().size() - 1);
    }

    showAmong(line);
}

void EventPartBox::removeAmong()
{
    if (const std::optional<size_t> line = pickedAmong(); line.has_value())
    {
        _edit.removeAmong(*line);
        // The one after it takes its place, picked.
        const size_t left = _edit.among().size();
        showAmong(left > 0 ? std::optional((std::min)(*line, left - 1)) : std::nullopt);
    }
}

void EventPartBox::showAmong(std::optional<size_t> line)
{
    place();

    if (line.has_value() && hasAmong())
    {
        _list->pick(*line);
        // OK is Enter's again: the button that opened the box was, and is gone.
        _list->takeKeys();
        showChange();
    }
}
