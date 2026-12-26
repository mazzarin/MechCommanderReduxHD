#include "stdafx.h"
#include "window/MissionBoxes.h"
#include "EditorText.h"
#include "MapDocument.h"
#include "MissionForceAction.h"
#include "MultiMap.h"
#include "UndoList.h"
#include "resource.h"
#include "window/ForceBoxes.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/ElementText.h>

#include <format>
#include <iterator>

namespace
{
    // The elements of the boxes and what they're for.
    constexpr char TITLE[] = "title";
    constexpr char TECHNOLOGY_BASE[] = "technology-base";
    constexpr char BRIEFING[] = "briefing";
    constexpr int32_t INNER_SPHERE = 0;
    constexpr int32_t CLAN = 1;
    constexpr char MISSION_TITLE[] = "mission-title";
    constexpr char OBJECTIVES[] = "objectives";
    constexpr char DESCRIPTION[] = "description";
    constexpr char TACTICAL_WARNINGS[] = "tactical-warnings";
    constexpr char TACTICAL_NOTICES[] = "tactical-notices";
    constexpr char SIDE_NAME[] = "side-name";
    constexpr char FIGHTS[] = "fights";
    constexpr char TIME_LIMIT[] = "time-limit";
    constexpr char MATCH_OPTIONS[] = "match-options";
    constexpr char WEAPON_OPTIONS[] = "weapon-options";

    /// <summary>The fields of a side's numbers, by <see cref="SettingNumber"/>, each in a row of its own.</summary>
    constexpr const char* NUMBER_FIELDS[] = {"camera-drones", "drop-weight",     "large-artillery", "resource-points",
                                             "sensor-probes", "small-artillery", "time-limit"};
    static_assert(std::size(NUMBER_FIELDS) == std::size(SETTING_NUMBERS));

    const char* fieldOf(SettingNumber number)
    {
        return NUMBER_FIELDS[static_cast<size_t>(number)];
    }

    /// <summary>A line the box broke itself, as Windows' boxes give their text, and one the map maker ended.</summary>
    constexpr char BROKEN_LINE[] = "\r\r\n";
    constexpr char ENDED_LINE[] = "\r\n";

    std::string optionId(size_t row)
    {
        return std::format("option-{}", row);
    }

    void openSettings(MapDocument& document, bool isTeam2, const BoxRunner& run)
    {
        SettingsBox box(*document.map, isTeam2, run);
        const bool isAccepted = run(box);

        if (isAccepted)
        {
            putSettings(*document.map, isTeam2, box.settings());
        }

        if (isAccepted || box.isBriefingChanged())
        {
            document.SetModifiedFlag(TRUE);
        }
    }

    void openDescription(MapDocument& document, const BoxRunner& run)
    {
        if (DescriptionBox box(document.map->description); run(box))
        {
            document.map->description = box.description();
            document.SetModifiedFlag(TRUE);
        }
    }

    /// <summary>Marks the map changed when <paramref name="isChanged"/>.</summary>
    void markChanged(MapDocument& document, bool isChanged)
    {
        if (isChanged)
        {
            document.SetModifiedFlag(TRUE);
        }
    }

    void openMatchBox(uint32_t command, MapDocument& document, MultiMap& match, const BoxRunner& run)
    {
        if (command == ID_MISSION_DESCRIPTION)
        {
            openDescription(document, run);
        }
        else if (command == ID_MISSION_THIRD_SIDE)
        {
            ThirdSideBox box(match.thirdSide);
            markChanged(document, run(box) && putThirdSide(match, box.side()));
        }
        else if (command == ID_MISSION_TIME_LIMIT)
        {
            TimeLimitBox box(match.team1Settings().timeLimit);
            markChanged(document, run(box) && putTimeLimit(match, box.seconds()));
        }
        else if (command == ID_MISSION_MATCH_OPTIONS)
        {
            MatchOptionsBox box(match.matchOptions);
            markChanged(document, run(box) && putMatchOptions(match, box.options()));
        }
    }

    void openSoloBox(uint32_t command, SingleMap& solo, const BoxRunner& run)
    {
        const bool isShop = command == ID_MISSION_SHOP;
        std::unique_ptr<SoloStartAction> action;

        if (isShop)
        {
            ShopBox box(solo.shop, solo.baseShop());
            action = run(box) ? startSolo(resourceText(IDS_SHOP).GetString(), solo, solo.force, box.shop()) : nullptr;
        }
        else if (command == ID_MISSION_STARTING_FORCE)
        {
            StartingForceBox box(solo.force, run);
            action = run(box) ? startSolo(resourceText(IDS_STARTING_FORCE).GetString(), solo, box.force(), solo.shop)
                              : nullptr;
        }

        if (action != nullptr)
        {
            undoList->push(action.release());
        }
    }
}

bool isMissionBox(uint32_t command)
{
    constexpr uint32_t COMMANDS[] = {
        ID_MISSION_SETTINGS_TEAM_1, ID_MISSION_SETTINGS_TEAM_2, ID_MISSION_DESCRIPTION,    ID_MISSION_THIRD_SIDE,
        ID_MISSION_TIME_LIMIT,      ID_MISSION_MATCH_OPTIONS,   ID_MISSION_STARTING_FORCE, ID_MISSION_SHOP};
    return std::ranges::contains(COMMANDS, command);
}

void openMissionBox(uint32_t command, MapDocument& document, const BoxRunner& run)
{
    if (command == ID_MISSION_SETTINGS_TEAM_1 || command == ID_MISSION_SETTINGS_TEAM_2)
    {
        openSettings(document, command == ID_MISSION_SETTINGS_TEAM_2, run);
    }
    else if (auto* match = dynamic_cast<MultiMap*>(document.map); match != nullptr)
    {
        openMatchBox(command, document, *match, run);
    }
    else if (auto* solo = dynamic_cast<SingleMap*>(document.map); solo != nullptr)
    {
        openSoloBox(command, *solo, run);
    }
}

SettingsBox::SettingsBox(EditorMap& map, bool isTeam2, BoxRunner run)
    : _map(map), _isTeam2(isTeam2), _run(std::move(run)), _edit(settingsEditOf(map, isTeam2))
{
}

void SettingsBox::fill()
{
    say(TITLE, resourceText(settingsTitleOf(_map, _isTeam2)));

    for (const SettingNumber number : SETTING_NUMBERS)
    {
        const char* field = fieldOf(number);
        find(field).GetParentNode()->SetClass("hidden", !_edit.has(number));
        put(field, _edit.text(number), _edit.digits(number));
    }

    hide(TECHNOLOGY_BASE, !_edit.hasTechnologyBase());
    choose(TECHNOLOGY_BASE, _edit.isClan() ? CLAN : INNER_SPHERE);
    takeKeys(fieldOf(SettingNumber::SmallArtillery));
}

void SettingsBox::act(const UiAct& act)
{
    if (isClickOn(act, TECHNOLOGY_BASE))
    {
        _edit.setClan(wholeNumberOf(act.value) == CLAN);
        choose(TECHNOLOGY_BASE, _edit.isClan() ? CLAN : INNER_SPHERE);
    }
    else if (isClickOn(act, BRIEFING))
    {
        editBriefing();
    }
}

void SettingsBox::accept()
{
    for (const SettingNumber number : SETTING_NUMBERS)
    {
        if (!_edit.has(number))
        {
            continue;
        }

        if (const std::optional<CString> why = _edit.take(number, text(fieldOf(number))); why.has_value())
        {
            refuse(fieldOf(number), *why);
            return;
        }
    }

    end(true);
}

void SettingsBox::editBriefing()
{
    MissionText& briefing = briefingOf(_map, _isTeam2);

    if (BriefingBox box(briefingTextsOf(briefing)); _run(box))
    {
        putBriefing(briefing, box.texts());
        _isBriefingChanged = true;
    }
}

void BriefingBox::fill()
{
    put(MISSION_TITLE, _texts.missionTitle, MAX_BRIEFING_TITLE);
    put(OBJECTIVES, _texts.objectives);
    put(DESCRIPTION, _texts.description);
    put(TACTICAL_WARNINGS, _texts.tacticalWarnings);
    put(TACTICAL_NOTICES, _texts.tacticalNotices);
    takeKeys(MISSION_TITLE);
}

void BriefingBox::accept()
{
    _texts = {.missionTitle = text(MISSION_TITLE),
              .objectives = text(OBJECTIVES),
              .description = text(DESCRIPTION),
              .tacticalWarnings = text(TACTICAL_WARNINGS),
              .tacticalNotices = text(TACTICAL_NOTICES)};
    end(true);
}

void DescriptionBox::fill()
{
    // The box breaks its lines itself.
    _description.Replace(BROKEN_LINE, "");
    put(DESCRIPTION, _description, MAX_DESCRIPTION_TYPED);
    takeKeys(DESCRIPTION);
}

std::vector<DescriptionBox::Line> DescriptionBox::lines() const
{
    Rml::Element& field = find(DESCRIPTION);
    Rml::ElementText* shown = nullptr;

    // Its first child is the text it shows, whose lines are asked for as the field itself does (RmlUi's WidgetTextInput).
    for (int child = 0; shown == nullptr && child < field.GetNumChildren(true); child++)
    {
        shown = rmlui_dynamic_cast<Rml::ElementText*>(field.GetChild(child));
    }

    std::vector<Line> lines;

    if (shown == nullptr)
    {
        return {{.text = typed(DESCRIPTION)}};
    }

    const std::string text = typed(DESCRIPTION);
    const float width = field.GetClientWidth() - field.GetBox().GetFrameSize(Rml::BoxArea::Padding).x -
                        std::round(field.GetContext()->GetDensityIndependentPixelRatio());

    for (size_t begin = 0; begin < text.size();)
    {
        std::string line;
        int length = 0;
        float lineWidth = 0.0f;
        shown->GenerateLine(line, length, lineWidth, static_cast<int>(begin), width, 0.0f, false, false, false);
        size_t end = (std::min)(begin + static_cast<size_t>((std::max)(length, 1)), text.size());
        bool isEnded = text[end - 1] == '\n';

        // The spaces that end a broken line stay on it, and a line's end after them.
        if (!isEnded)
        {
            end = (std::min)(text.find_first_not_of(' ', end), text.size());
            isEnded = end < text.size() && text[end] == '\n';
            end += isEnded ? 1 : 0;
        }

        lines.push_back(
            {.text = text.substr(begin, end - begin - (isEnded ? 1 : 0)), .goesOn = !isEnded && end < text.size()});
        begin = end;
    }

    if (text.empty() || text.ends_with('\n'))
    {
        lines.emplace_back();
    }

    return lines;
}

void DescriptionBox::accept()
{
    const std::vector<Line> shown = lines();
    CString description;

    for (size_t line = 0; line < shown.size(); line++)
    {
        const char* const lineEnd = line + 1 == shown.size() ? "" : shown[line].goesOn ? BROKEN_LINE : ENDED_LINE;
        description += windowsText(shown[line].text) + lineEnd;
    }

    _description = description;
    end(true);
}

void ThirdSideBox::fill()
{
    put(SIDE_NAME, _side.Name.c_str(), MCThirdSideNameMost);
    choose(FIGHTS, _fights);
    takeKeys(SIDE_NAME);
}

void ThirdSideBox::act(const UiAct& act)
{
    if (isClickOn(act, FIGHTS))
    {
        _fights = wholeNumberOf(act.value).value_or(_fights);
        choose(FIGHTS, _fights);
    }
}

void ThirdSideBox::accept()
{
    _side = thirdSideOf(text(SIDE_NAME), _fights);
    end(true);
}

void TimeLimitBox::fill()
{
    put(TIME_LIMIT, timeLimitText(_seconds), TIME_LIMIT_DIGITS);
    takeKeys(TIME_LIMIT);
}

void TimeLimitBox::act(const UiAct& act)
{
    if (act.name == TIME_LIMIT && act.kind == Rml::EventId::Change)
    {
        keepDigits(TIME_LIMIT);
    }
}

void TimeLimitBox::accept()
{
    const std::expected<long, CString> seconds = timeLimitTyped(text(TIME_LIMIT), _seconds);

    if (!seconds.has_value())
    {
        refuse(TIME_LIMIT, seconds.error());
        return;
    }

    _seconds = *seconds;
    end(true);
}

void MatchOptionsBox::fill()
{
    const std::vector<MatchOptionRow> rows = matchOptionRows(_options);
    std::string columns[2];

    for (size_t row = 0; row < rows.size(); row++)
    {
        std::string choices;

        for (size_t choice = 0; choice < rows[row].choices.size(); choice++)
        {
            choices +=
                std::format("<option value=\"{}\"{}>{}</option>", choice,
                            choice == rows[row].picked ? " selected=\"\"" : "", uiText(rows[row].choices[choice]));
        }

        columns[row < MATCH_OPTION_ROWS ? 0 : 1] +=
            std::format("<div class=\"row\"><div class=\"name\">{}</div><select id=\"{}\">{}</select></div>",
                        uiText(rows[row].name), optionId(row), choices);
    }

    find(MATCH_OPTIONS).SetInnerRML(columns[0]);
    find(WEAPON_OPTIONS).SetInnerRML(columns[1]);
    find(optionId(0).c_str()).Focus();
}

void MatchOptionsBox::accept()
{
    std::vector<size_t> picked;

    for (size_t row = 0; row < MCMapOptionKeys.size(); row++)
    {
        picked.push_back(wholeNumberOf<size_t>(typed(optionId(row).c_str())).value_or(0));
    }

    _options = matchOptionsPicked(picked);
    end(true);
}
