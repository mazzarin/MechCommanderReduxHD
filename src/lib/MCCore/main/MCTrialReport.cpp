#include "main/MCTrialReport.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <type_traits>
#include <utility>

namespace
{
    using Json = nlohmann::ordered_json;

    constexpr std::string_view SoloWord = "solo";
    constexpr std::string_view MatchWord = "match";
    constexpr std::string_view AttackWord = "attack";
    constexpr std::string_view StandWord = "stand";

    constexpr std::string_view EventKey = "event";
    constexpr std::string_view AtKey = "at";
    constexpr std::string_view PartKey = "part";
    constexpr std::string_view NameKey = "name";
    constexpr std::string_view SideKey = "side";
    constexpr std::string_view PlayersKey = "player's";
    constexpr std::string_view CellKey = "cell";
    constexpr std::string_view NumberKey = "number";
    constexpr std::string_view StateKey = "state";
    constexpr std::string_view ConditionKey = "condition";
    constexpr std::string_view WentKey = "went";
    constexpr std::string_view WhyKey = "why";

    constexpr std::array<std::pair<MCTrialEvent, std::string_view>, 17> Events = {{
        {MCTrialEvent::Started, "started"},
        {MCTrialEvent::Arrived, "arrived"},
        {MCTrialEvent::Disabled, "disabled"},
        {MCTrialEvent::Destroyed, "destroyed"},
        {MCTrialEvent::ShutDown, "shut down"},
        {MCTrialEvent::StartedUp, "started up"},
        {MCTrialEvent::Withdrew, "withdrew"},
        {MCTrialEvent::NextOrder, "next order"},
        {MCTrialEvent::Captured, "captured"},
        {MCTrialEvent::Objective, "objective"},
        {MCTrialEvent::MissionEvent, "mission event"},
        {MCTrialEvent::Result, "result"},
        {MCTrialEvent::Unit, "unit"},
        {MCTrialEvent::UnitAtEnd, "unit at end"},
        {MCTrialEvent::Note, "note"},
        {MCTrialEvent::Ended, "ended"},
        {MCTrialEvent::Stopped, "stopped"},
    }};

    /// <summary>The member <paramref name="key"/> of <paramref name="json"/> where it's a <typeparamref name="T"/>.</summary>
    template <typename T> std::optional<T> Member(const Json& json, std::string_view key)
    {
        const auto found = json.find(key);

        if (found == json.end())
        {
            return std::nullopt;
        }

        if constexpr (std::is_same_v<T, std::string>)
        {
            return found->is_string() ? std::optional(found->template get<std::string>()) : std::nullopt;
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
            return found->is_boolean() ? std::optional(found->template get<bool>()) : std::nullopt;
        }
        else
        {
            return found->is_number() ? std::optional(found->template get<T>()) : std::nullopt;
        }
    }
}

std::vector<std::string> MCTrialAsked::Words() const
{
    return {std::string(Solo ? SoloWord : MatchWord),
            Name,
            std::to_string(Seconds),
            std::string(Attack ? AttackWord : StandWord),
            GameFolder,
            UserFolder,
            Report};
}

std::expected<MCTrialAsked, std::string> MCTrialAsked::Read(std::span<const std::string_view> words)
{
    if (words.size() != WordCount)
    {
        return std::unexpected(std::format("{} needs {} words after it", Option, WordCount));
    }

    const std::string_view kind = words[0];
    const std::string_view seconds = words[2];
    const std::string_view force = words[3];
    MCTrialAsked asked{.Name = std::string(words[1]),
                       .Solo = kind == SoloWord,
                       .Attack = force == AttackWord,
                       .GameFolder = std::string(words[4]),
                       .UserFolder = std::string(words[5]),
                       .Report = std::string(words[6])};
    const auto [end, error] = std::from_chars(seconds.data(), seconds.data() + seconds.size(), asked.Seconds);

    if ((!asked.Solo && kind != MatchWord) || (!asked.Attack && force != StandWord))
    {
        return std::unexpected(std::format("{} can't be \"{}\", \"{}\"", Option, kind, force));
    }

    if (error != std::errc() || end != seconds.data() + seconds.size() || asked.Seconds < 1 ||
        asked.Seconds > MostSeconds)
    {
        return std::unexpected(std::format("{} plays from 1 to {} seconds, not \"{}\"", Option, MostSeconds, seconds));
    }

    if (std::ranges::any_of(words, &std::string_view::empty))
    {
        return std::unexpected(
            std::format("{} needs a map's name, the game's folder, a user folder and a file for its report", Option));
    }

    return asked;
}

std::string MCTrialLine::Text() const
{
    Json json;
    json[EventKey] = std::ranges::find(Events, Event, &std::pair<MCTrialEvent, std::string_view>::first)->second;
    json[AtKey] = At;

    if (Part != 0)
    {
        json[PartKey] = Part;
    }

    if (!Name.empty())
    {
        json[NameKey] = Name;
    }

    if (Side.has_value())
    {
        json[SideKey] = *Side;
    }

    if (IsPlayers)
    {
        json[PlayersKey] = true;
    }

    if (Cell.has_value())
    {
        json[CellKey] = *Cell;
    }

    if (Number.has_value())
    {
        json[NumberKey] = *Number;
    }

    if (!State.empty())
    {
        json[StateKey] = State;
    }

    if (Condition.has_value())
    {
        json[ConditionKey] = *Condition;
    }

    if (Went.has_value())
    {
        json[WentKey] = *Went;
    }

    if (!Why.empty())
    {
        json[WhyKey] = Why;
    }

    // The game's own names and errors aren't all UTF-8: an odd byte is marked, not thrown over.
    return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::optional<MCTrialLine> MCTrialLine::Read(std::string_view text)
{
    const Json json = Json::parse(text, nullptr, false);

    if (!json.is_object())
    {
        return std::nullopt;
    }

    const std::string word = Member<std::string>(json, EventKey).value_or("");
    const auto event = std::ranges::find(Events, word, &std::pair<MCTrialEvent, std::string_view>::second);

    if (event == Events.end())
    {
        return std::nullopt;
    }

    MCTrialLine line{.Event = event->first,
                     .At = Member<double>(json, AtKey).value_or(0.0),
                     .Part = Member<int32_t>(json, PartKey).value_or(0),
                     .Name = Member<std::string>(json, NameKey).value_or(""),
                     .Side = Member<int32_t>(json, SideKey),
                     .IsPlayers = Member<bool>(json, PlayersKey).value_or(false),
                     .Number = Member<int32_t>(json, NumberKey),
                     .State = Member<std::string>(json, StateKey).value_or(""),
                     .Condition = Member<int32_t>(json, ConditionKey),
                     .Went = Member<int32_t>(json, WentKey),
                     .Why = Member<std::string>(json, WhyKey).value_or("")};

    if (const auto cell = json.find(CellKey); cell != json.end() && cell->is_array() && cell->size() == 2 &&
                                              cell->front().is_number() && cell->back().is_number())
    {
        line.Cell = {cell->front().get<int32_t>(), cell->back().get<int32_t>()};
    }

    return line;
}
