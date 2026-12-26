#include "stdafx.h"
#include "MissionSettingsEdit.h"

#include "EditorText.h"
#include "MultiMap.h"
#include "resource.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    constexpr long SECONDS_PER_MINUTE = 60;
    /// <summary>The shortest time limit there can be, in minutes (shorter ones but 0, none, are refused).</summary>
    constexpr int32_t MIN_TIME_LIMIT = 3;

    /// <summary>A number's range, and the digits its box takes.</summary>
    struct Range
    {
        int32_t least;
        int32_t most;
        UINT digits;
    };

    /// <summary>The strikes, probes and drones a side can have.</summary>
    constexpr Range SUPPORT = {.least = 0, .most = 5, .digits = 1};
    constexpr Range RESOURCE_POINTS = {.least = 0, .most = 9999999, .digits = 7};
    /// <summary>The drop weight of a match's team, and of a solo mission's player.</summary>
    constexpr Range MATCH_DROP_WEIGHT = {.least = 5, .most = 0x3de, .digits = 3};
    constexpr Range SOLO_DROP_WEIGHT = {.least = 5, .most = 0x4b0, .digits = 4};

    Range rangeOf(SettingNumber number, bool isMatch)
    {
        switch (number)
        {
            case SettingNumber::DropWeight:
                return isMatch ? MATCH_DROP_WEIGHT : SOLO_DROP_WEIGHT;
            case SettingNumber::ResourcePoints:
                return RESOURCE_POINTS;
            default:
                return SUPPORT;
        }
    }

    /// <summary>The setting the number is.</summary>
    constexpr long MissionSettings::* settingOf(SettingNumber number)
    {
        switch (number)
        {
            case SettingNumber::CameraDrones:
                return &MissionSettings::artilleryCamera;
            case SettingNumber::DropWeight:
                return &MissionSettings::playerForceLimit;
            case SettingNumber::LargeArtillery:
                return &MissionSettings::artilleryLarge;
            case SettingNumber::ResourcePoints:
                return &MissionSettings::resourcePoints;
            case SettingNumber::SensorProbes:
                return &MissionSettings::artillerySensor;
            case SettingNumber::SmallArtillery:
                return &MissionSettings::artillerySmall;
            default:
                return &MissionSettings::timeLimit;
        }
    }

    // What MFC says of a number that isn't one, or is out of its range (its DDX_Text and DDV_MinMaxInt).
    constexpr char NOT_A_NUMBER[] = "Enter an integer.";
    constexpr char NOT_A_POSITIVE_NUMBER[] = "Enter a positive integer.";
    constexpr char NOT_IN_RANGE[] = "Enter an integer between %d and %d.";

    /// <summary>The number <paramref name="typed"/> is, blanks round it aside; none for anything else.</summary>
    std::optional<int32_t> numberOf(CString typed)
    {
        constexpr int DECIMAL = 10;
        typed.Trim();
        char* end = nullptr;
        errno = 0;
        const long number = std::strtol(typed, &end, DECIMAL);
        const bool isNumber = !typed.IsEmpty() && *end == '\0' && errno == 0;
        return isNumber && std::in_range<int32_t>(number) ? std::optional(static_cast<int32_t>(number)) : std::nullopt;
    }

    /// <summary>The first choice of every row of Match Options: its value left to the host.</summary>
    constexpr char HOSTS_CHOICE[] = "HOST'S CHOICE";

    /// <summary><paramref name="word"/> in capitals, as the room shows its values ("off": "OFF").</summary>
    CString inCapitals(std::string_view word)
    {
        std::string capitals(word);
        std::ranges::transform(capitals, capitals.begin(), [](char letter)
                               { return static_cast<char>(std::toupper(static_cast<unsigned char>(letter))); });
        return capitals.c_str();
    }

    /// <summary>Puts <paramref name="now"/> in the place of <paramref name="was"/>.</summary>
    /// <returns>Whether they aren't the same.</returns>
    template <typename Value> bool replace(Value& was, const Value& now)
    {
        return std::exchange(was, now) != now;
    }
}

bool SettingsEdit::has(SettingNumber number) const
{
    return !_isMatch || (number != SettingNumber::CameraDrones && number != SettingNumber::TimeLimit);
}

CString SettingsEdit::text(SettingNumber number) const
{
    const long value = _settings.*settingOf(number);
    return number == SettingNumber::TimeLimit ? timeLimitText(value) : CString(std::format("{}", value).c_str());
}

UINT SettingsEdit::digits(SettingNumber number) const
{
    return number == SettingNumber::TimeLimit ? TIME_LIMIT_DIGITS : rangeOf(number, _isMatch).digits;
}

std::optional<CString> SettingsEdit::take(SettingNumber number, const CString& typed)
{
    long& value = _settings.*settingOf(number);

    if (number == SettingNumber::TimeLimit)
    {
        const std::expected<long, CString> seconds = timeLimitTyped(typed, value);
        value = seconds.value_or(value);
        return seconds.has_value() ? std::nullopt : std::optional(seconds.error());
    }

    const std::optional<int32_t> now = numberOf(typed);

    if (!now.has_value())
    {
        return NOT_A_NUMBER;
    }

    if (const Range range = rangeOf(number, _isMatch); *now < range.least || *now > range.most)
    {
        CString why;
        why.Format(NOT_IN_RANGE, range.least, range.most);
        return why;
    }

    value = *now;
    return std::nullopt;
}

MissionSettings settingsOf(const EditorMap& map, bool isTeam2)
{
    if (const auto* match = dynamic_cast<const MultiMap*>(&map); match != nullptr)
    {
        return isTeam2 ? match->team2Settings() : match->team1Settings();
    }

    return static_cast<const SingleMap&>(map).settings();
}

SettingsEdit settingsEditOf(const EditorMap& map, bool isTeam2)
{
    return SettingsEdit(settingsOf(map, isTeam2), dynamic_cast<const MultiMap*>(&map) != nullptr);
}

void putSettings(EditorMap& map, bool isTeam2, const MissionSettings& settings)
{
    if (auto* match = dynamic_cast<MultiMap*>(&map); match != nullptr)
    {
        isTeam2 ? match->setTeam2Settings(settings) : match->setTeam1Settings(settings);
        return;
    }

    static_cast<SingleMap&>(map).setSettings(settings);
}

MissionText& briefingOf(EditorMap& map, bool isTeam2)
{
    return isTeam2 ? static_cast<MultiMap&>(map).clanText : map.missionText;
}

UINT settingsTitleOf(const EditorMap& map, bool isTeam2)
{
    if (dynamic_cast<const MultiMap*>(&map) == nullptr)
    {
        return IDS_SETTINGS;
    }

    return isTeam2 ? IDS_SETTINGS_TEAM_2 : IDS_SETTINGS_TEAM_1;
}

BriefingTexts briefingTextsOf(const MissionText& text)
{
    return {.missionTitle = text.title,
            .objectives = text.dispatch,
            .description = text.fireSupport,
            .tacticalWarnings = text.tacticalNotice,
            .tacticalNotices = text.closing};
}

void putBriefing(MissionText& text, const BriefingTexts& texts)
{
    text.title = texts.missionTitle;
    text.dispatch = texts.objectives;
    text.fireSupport = texts.description;
    text.tacticalNotice = texts.tacticalWarnings;
    text.closing = texts.tacticalNotices;
}

CString timeLimitText(long seconds)
{
    return std::format("{}", (std::max)(seconds, 0L) / SECONDS_PER_MINUTE).c_str();
}

std::expected<long, CString> timeLimitTyped(const CString& typed, long before)
{
    const std::optional<int32_t> minutes = numberOf(typed);

    if (!minutes.has_value() || *minutes < 0)
    {
        return std::unexpected(NOT_A_POSITIVE_NUMBER);
    }

    if (*minutes != 0 && *minutes < MIN_TIME_LIMIT)
    {
        return std::unexpected(resourceText(IDS_THE_TIME_LIMIT_MUST));
    }

    return *minutes == before / SECONDS_PER_MINUTE ? before : *minutes * SECONDS_PER_MINUTE;
}

bool putTimeLimit(MultiMap& map, long seconds)
{
    MissionSettings settings = map.team1Settings();
    const bool isOther = replace(settings.timeLimit, seconds);
    map.setTeam1Settings(settings);
    return isOther;
}

int32_t thirdSideFights(const MCThirdSide& side)
{
    return side.Ally.has_value() ? 1 + *side.Ally : 0;
}

MCThirdSide thirdSideOf(const CString& name, int32_t fights)
{
    MCThirdSide side;
    side.Name = MCThirdSideNameOf(static_cast<LPCTSTR>(name));
    side.Ally = fights > 0 ? std::optional<int32_t>(fights - 1) : std::nullopt;
    return side;
}

bool putThirdSide(MultiMap& map, const MCThirdSide& side)
{
    return replace(map.thirdSide, side);
}

std::vector<MatchOptionRow> matchOptionRows(const std::vector<MCMapOptionValue>& set)
{
    std::vector<MatchOptionRow> rows;

    for (const MCMapOptionKey& key : MCMapOptionKeys)
    {
        MatchOptionRow row{.name = inCapitals(key.Label), .choices = {HOSTS_CHOICE}};
        const auto its = std::ranges::find(set, key.Key, &MCMapOptionValue::Key);

        for (const std::string_view value : key.Values)
        {
            row.picked = its != set.end() && its->Value == value ? row.choices.size() : row.picked;
            row.choices.push_back(inCapitals(value));
        }

        rows.push_back(std::move(row));
    }

    return rows;
}

std::vector<MCMapOptionValue> matchOptionsPicked(const std::vector<size_t>& picked)
{
    std::vector<MCMapOptionValue> options;

    for (size_t row = 0; row < (std::min)(picked.size(), MCMapOptionKeys.size()); row++)
    {
        const MCMapOptionKey& key = MCMapOptionKeys[row];

        if (const size_t choice = picked[row]; choice > 0 && choice <= key.Values.size())
        {
            options.push_back({.Key = std::string(key.Key), .Value = std::string(key.Values[choice - 1])});
        }
    }

    return options;
}

bool putMatchOptions(MultiMap& map, const std::vector<MCMapOptionValue>& options)
{
    return replace(map.matchOptions, options);
}
