#include "stdafx.h"
#include "window/ObjectiveBoxes.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "resource.h"
#include "window/WindowNumbers.h"

#include <format>
#include <utility>

namespace
{
    // The box's elements, and what they do.
    constexpr char ROWS[] = "rows";
    constexpr char CAPTION[] = "caption";
    constexpr char OTHER_ROWS[] = "others";
    constexpr char MORE[] = "more";
    constexpr char OFF_CLASS[] = "off";
    constexpr char PLACE_CLASS[] = "place";
    constexpr char HIDDEN_CLASS[] = "hidden";

    // A row's fields, by what their ids have after the row's place; a target's or an area's is VALUE and its number.
    constexpr char KIND[] = "kind";
    constexpr char DESCRIPTION[] = "description";
    constexpr char PRIMARY[] = "primary";
    constexpr char MARKER[] = "marker";
    constexpr char COMPLETES_PREVIOUS[] = "previous";
    constexpr char SETTINGS[] = "settings";
    constexpr std::string_view VALUE = "value-";

    /// <summary>The id of a part of the row in <paramref name="place"/>: "row-0-kind".</summary>
    std::string idIn(size_t place, std::string_view part)
    {
        return std::format("row-{}-{}", place, part);
    }

    std::string valueId(size_t place, size_t field)
    {
        return idIn(place, std::format("{}{}", VALUE, field));
    }

    std::string rowRml(size_t place)
    {
        std::string values;

        for (size_t field = 0; field < ObjectiveRowEdit::FIELD_COLUMNS; field++)
        {
            values += std::format("<div id=\"{}\" class=\"field\"></div>", valueId(place, field));
        }

        return std::format(
            "<div class=\"row\"><div id=\"{}\" class=\"kind\"></div><div id=\"{}\" class=\"words\"></div>"
            "<div class=\"checks\"><div id=\"{}\"></div><div id=\"{}\"></div><div id=\"{}\"></div></div>"
            "<div class=\"parameters\"><div class=\"lines\"><div class=\"values\">{}</div>"
            "<button id=\"{}\" class=\"push\" act=\"{}\" value=\"{}\">More...</button></div>"
            "<div id=\"{}\" class=\"settings\"></div></div></div>",
            idIn(place, KIND), idIn(place, DESCRIPTION), idIn(place, PRIMARY), idIn(place, MARKER),
            idIn(place, COMPLETES_PREVIOUS), values, idIn(place, MORE), MORE, place, idIn(place, SETTINGS));
    }

    void tell(const CString& message)
    {
        showMessageBox(message, resourceText(IDS_MCEDITOR), MB_OK);
    }

    using Setting = ObjectiveMoreEdit::Setting;

    /// <summary>A setting's field in More's box: its id, which the setting's place in here is its number for.</summary>
    struct SettingField
    {
        const char* id;
        const char* name;
        BoxField::Kind kind;
    };

    /// <summary>In <see cref="Setting"/>'s order.</summary>
    constexpr SettingField SETTING_FIELDS[] = {
        {"number", "Number (blank for all)", BoxField::Kind::Number},
        {"unit-type", "Unit Type", BoxField::Kind::Choice},
        {"force", "Force", BoxField::Kind::Choice},
        {"who", "Who Must Be There", BoxField::Kind::Choice},
        {"radius", "Radius (m)", BoxField::Kind::Number},
        {"time-limit", "Time Limit (min)", BoxField::Kind::Text},
        {"reward", "Reward (RP)", BoxField::Kind::Number},
        {"withdrawn", "Withdrawn Count", BoxField::Kind::Check},
        {"clear", "Clear of Enemies", BoxField::Kind::Check},
        {"ends", "Lost Once Primaries Are Won", BoxField::Kind::Check},
    };

    static_assert(std::size(SETTING_FIELDS) == std::to_underlying(Setting::EndsWithPrimaries) + 1);

    /// <summary>The type list's first line.</summary>
    constexpr char ANY_TYPE[] = "Any";

    /// <summary>Where <paramref name="value"/> is among <paramref name="words"/>; -1 for nowhere.</summary>
    int32_t placeOf(const std::vector<ObjectiveMoreEdit::Word>& words, int32_t value)
    {
        const auto word = std::ranges::find(words, value, &ObjectiveMoreEdit::Word::value);
        return word != words.end() ? static_cast<int32_t>(word - words.begin()) : -1;
    }

    std::vector<CString> namesOf(const std::vector<ObjectiveMoreEdit::Word>& words)
    {
        std::vector<CString> names;
        std::ranges::transform(words, std::back_inserter(names), &ObjectiveMoreEdit::Word::name);
        return names;
    }
}

ObjectivesBox::ObjectivesBox(WindowBoxHost& host, EditorMap& map, int32_t side, CString caption)
    : _host(host), _map(map), _side(map, side), _caption(std::move(caption))
{
}

void ObjectivesBox::opened(Rml::ElementDocument& document)
{
    _document = &document;
    document.GetElementById(CAPTION)->SetInnerRML(uiText(_caption));
    std::string rows;

    for (size_t place = 0; place < SideObjectivesEdit::ROWS_SHOWN; place++)
    {
        rows += rowRml(place);
    }

    document.GetElementById(ROWS)->SetInnerRML(rows);
    _fields.attach(document);
    show();
    _fields.focus(idIn(0, KIND));
}

void ObjectivesBox::show()
{
    for (size_t place = 0; place < SideObjectivesEdit::ROWS_SHOWN; place++)
    {
        showRow(place);
    }

    _document->GetElementById(OTHER_ROWS)->SetInnerRML(uiText(_side.otherRowsText()));
}

void ObjectivesBox::showRow(size_t place)
{
    ObjectiveRowEdit& row = rowIn(place);
    const std::vector<int32_t> kinds = row.kinds();
    std::vector<CString> names;
    std::ranges::transform(kinds, std::back_inserter(names), [](int32_t kind) { return objectiveKindName(kind); });
    _fields.show({.id = idIn(place, KIND),
                  .kind = BoxField::Kind::Choice,
                  .choices = std::move(names),
                  .chosen = static_cast<int32_t>(std::ranges::find(kinds, row.kind()) - kinds.begin())});
    _fields.show(
        {.id = idIn(place, DESCRIPTION), .text = row.description, .longest = ObjectiveRowEdit::LONGEST_DESCRIPTION});

    const auto showCheck = [&](const char* part, const char* name, bool isOn, bool isOffered)
    {
        _fields.show({.id = idIn(place, part),
                      .kind = BoxField::Kind::Check,
                      .name = name,
                      .chosen = isOn ? 1 : 0,
                      .isEnabled = isOffered});
    };

    showCheck(PRIMARY, "Primary", row.isPrimary() && row.mayBePrimary(), row.mayBePrimary());
    showCheck(MARKER, "Marker", row.hasMarker, row.mayHaveMarker());
    showCheck(COMPLETES_PREVIOUS, "Complete Previous", row.completesPrevious, row.mayCompletePrevious());

    const size_t shown = row.shownFields();

    for (size_t i = 0; i < ObjectiveRowEdit::FIELD_COLUMNS; i++)
    {
        const std::string id = valueId(place, i);
        BoxField field = i < row.fields().size() ? boxFieldOf(*row.fields()[i], id) : BoxField{.id = id};
        field.isShown = i < shown;

        // One that goes as the target before it is cleared leaves the keys to that one.
        if (!field.isShown && shown > 0 && _fields.hasKeys(id))
        {
            _fields.focus(valueId(place, shown - 1));
        }

        _fields.show(field);
        _document->GetElementById(id)->SetClass(PLACE_CLASS, row.isAboutPlace());
    }

    Rml::Element& settings = *_document->GetElementById(idIn(place, SETTINGS));
    settings.SetInnerRML(uiText(row.settingsText()));
    settings.SetClass(HIDDEN_CLASS, row.settingsText().IsEmpty());
    _document->GetElementById(idIn(place, MORE))->SetClass(OFF_CLASS, !row.hasMore());
}

void ObjectivesBox::act(const UiAct& act)
{
    const bool isClick = act.kind == Rml::EventId::Click;

    if (isClick && act.name == OTHER_ROWS)
    {
        _side.showOtherRows();
        show();
        return;
    }

    if (isClick && act.name == MORE)
    {
        showMore(wholeNumberOf<size_t>(act.value).value_or(0));
        return;
    }

    const std::optional<BoxFieldChange> changed = _fields.take(act);

    for (size_t place = 0; changed.has_value() && place < SideObjectivesEdit::ROWS_SHOWN; place++)
    {
        if (const std::string row = idIn(place, ""); changed->id.starts_with(row))
        {
            change(place, changed->id.substr(row.size()), *changed);
            showRow(place);
        }
    }
}

void ObjectivesBox::change(size_t place, const std::string& part, const BoxFieldChange& change)
{
    ObjectiveRowEdit& row = rowIn(place);
    const bool isOn = change.chosen != 0;

    if (part == KIND)
    {
        row.chooseKind(row.kinds()[static_cast<size_t>(change.chosen)]);
    }
    else if (part == DESCRIPTION)
    {
        row.description = change.text;
    }
    else if (part == PRIMARY)
    {
        row.setPrimary(isOn);
    }
    else if (part == MARKER)
    {
        row.hasMarker = isOn;
    }
    else if (part == COMPLETES_PREVIOUS)
    {
        row.completesPrevious = isOn;
    }
    else if (part.starts_with(VALUE))
    {
        const size_t field = wholeNumberOf<size_t>(part.substr(VALUE.size())).value_or(0);
        changeValue(*row.fields()[field], change, _host);
    }
}

void ObjectivesBox::showMore(size_t place)
{
    ObjectiveMoreBox box(rowIn(place).objective(), _map.isMatchMap());

    if (_host.runBox(box))
    {
        showRow(place);
    }
}

void ObjectivesBox::accept()
{
    for (size_t i = 0; i < _side.count(); i++)
    {
        if (const CString wrong = _side.row(i).take(_map); !wrong.IsEmpty())
        {
            tell(wrong);
            _side.showRowsWith(i);
            show();
            return;
        }
    }

    _isChanged = _side.put();
    end(true);
}

ObjectiveMoreBox::ObjectiveMoreBox(Objective& objective, bool isMatch)
    : FieldsBox(objectiveKindName(objective.type)), _edit(objective, isMatch)
{
}

std::vector<BoxField> ObjectiveMoreBox::fields() const
{
    std::vector<BoxField> fields;

    for (size_t i = 0; i < std::size(SETTING_FIELDS); i++)
    {
        const auto setting = static_cast<Setting>(i);
        fields.push_back({.id = SETTING_FIELDS[i].id,
                          .kind = SETTING_FIELDS[i].kind,
                          .name = SETTING_FIELDS[i].name,
                          .longest = ObjectiveMoreEdit::longest(setting),
                          .isEnabled = _edit.offers(setting)});
    }

    const auto fieldOf = [&fields](Setting setting) -> BoxField& { return fields[std::to_underlying(setting)]; };
    fieldOf(Setting::Number).text = _edit.number;
    fieldOf(Setting::Radius).text = _edit.radius;
    fieldOf(Setting::TimeLimit).text = _edit.timeLimit;
    fieldOf(Setting::Reward).text = _edit.reward;
    fieldOf(Setting::Withdrawn).chosen = _edit.withdrawnCount ? 1 : 0;
    fieldOf(Setting::Clear).chosen = _edit.clearOfEnemies ? 1 : 0;
    fieldOf(Setting::EndsWithPrimaries).chosen = _edit.endsWithPrimaries ? 1 : 0;

    BoxField& type = fieldOf(Setting::UnitType);
    type.choices = _edit.unitTypes();
    type.choices.insert(type.choices.begin(), ANY_TYPE);
    type.chosen = _edit.unitType.IsEmpty()
                      ? 0
                      : static_cast<int32_t>(std::ranges::find(type.choices, _edit.unitType) - type.choices.begin());
    fieldOf(Setting::Force).choices = namesOf(_edit.forces());
    fieldOf(Setting::Force).chosen = placeOf(_edit.forces(), _edit.force);
    fieldOf(Setting::Who).choices = namesOf(_edit.movers());
    fieldOf(Setting::Who).chosen = placeOf(_edit.movers(), _edit.who);
    return fields;
}

void ObjectiveMoreBox::change(const BoxFieldChange& change)
{
    const auto known = std::ranges::find(SETTING_FIELDS, change.id, &SettingField::id);
    const auto chosen = static_cast<size_t>(change.chosen);

    switch (static_cast<Setting>(known - std::begin(SETTING_FIELDS)))
    {
        case Setting::Number:
            _edit.number = change.text;
            break;
        case Setting::UnitType:
            _edit.unitType = chosen == 0 ? CString() : _edit.unitTypes()[chosen - 1];
            break;
        case Setting::Force:
            _edit.force = _edit.forces()[chosen].value;
            break;
        case Setting::Who:
            _edit.who = _edit.movers()[chosen].value;
            break;
        case Setting::Radius:
            _edit.radius = change.text;
            break;
        case Setting::TimeLimit:
            _edit.timeLimit = change.text;
            break;
        case Setting::Reward:
            _edit.reward = change.text;
            break;
        case Setting::Withdrawn:
            _edit.withdrawnCount = chosen != 0;
            break;
        case Setting::Clear:
            _edit.clearOfEnemies = chosen != 0;
            break;
        case Setting::EndsWithPrimaries:
            _edit.endsWithPrimaries = chosen != 0;
            break;
    }
}

void ObjectiveMoreBox::accept()
{
    if (!_edit.save())
    {
        tell(resourceText(IDS_OBJECTIVE_TIME));
        _fields.focus(SETTING_FIELDS[std::to_underlying(Setting::TimeLimit)].id);
        return;
    }

    end(true);
}
