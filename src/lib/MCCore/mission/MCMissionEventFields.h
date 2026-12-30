#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events in its text (mission/MCMissionFields.h
// says how), and the checks of what they name.

#include "mission/MCMissionFields.h"
#include "mission/MCMissionOrderFields.h"

#include <cstdint>
#include <string_view>
#include <type_traits>
#include <vector>

/// <summary>
/// Notes what the events of <paramref name="reading"/>'s mission say that can't be: a name that is nothing's, a wall that
/// is captured, a unit woken that was never asleep.
/// </summary>
void MCCheckEvents(MCMissionReading& reading);

/// <summary>
/// What of <paramref name="mission"/>'s events will never come to anything, a sentence each: an event that can't happen (a
/// time past the mission's, one after another that can't happen) and an objective events decide that none does.
/// </summary>
std::vector<std::string> MCEventWarnings(const MCMissionSource& mission);

/// <summary><paramref name="condition"/> as the text of a mission of <paramref name="kind"/> has it.</summary>
MCOrderedJson MCConditionJson(const MCEventCondition& condition, MCMissionKind kind);

namespace MCMissionFields
{
    inline constexpr std::string_view EventsKey = "events";
    inline constexpr std::string_view WhenKey = "when";
    inline constexpr std::string_view OnlyIfKey = "only if";
    inline constexpr std::string_view DoKey = "do";
    inline constexpr std::string_view AtLeastKey = "at least";
    inline constexpr std::string_view IsKey = "is";
    inline constexpr std::string_view OfKey = "of";
    inline constexpr std::string_view ToKey = "to";
    inline constexpr std::string_view WithinKey = "within";
    inline constexpr std::string_view WhoKey = "who";
    inline constexpr std::string_view ForKey = "for";
    /// <summary>For "at least": every one of them.</summary>
    inline constexpr std::array<std::string_view, 1> AllWord = {"all"};
    inline constexpr std::array<int32_t, 1> AllNumber = {0};

    inline MCWords ForcesOf(MCMissionKind kind)
    {
        return kind == MCMissionKind::Match ? MCWords(MCEventWords::MatchForces) : MCWords(MCEventWords::SoloForces);
    }

    /// <summary>
    /// Which of <paramref name="words"/> this is, into <paramref name="value"/> on a reader's side; none for a text that
    /// has none of them, which has nothing more to say.
    /// </summary>
    template <typename TIo, typename TEnum> std::string_view DescribeWhich(TIo& io, TEnum& value, MCWords words)
    {
        auto number = static_cast<int32_t>(value);
        const bool isKnown = io.Kind(words, number);

        if constexpr (!std::is_const_v<TEnum>)
        {
            value = static_cast<TEnum>(number);
        }

        return isKnown ? words[static_cast<size_t>(number)] : std::string_view();
    }

    /// <summary>An objective by its number and, in a match, its team.</summary>
    template <typename TIo, typename T, typename TTeam>
    void DescribeObjectiveNumber(TIo& io, std::string_view key, T& number, TTeam& team, MCMissionKind kind)
    {
        io.Number(key, number, 1, static_cast<int32_t>(MCMissionLimit::Objectives));

        if (kind == MCMissionKind::Match)
        {
            io.Word(OfKey, team, MCMissionWords::Teams, MCNeed::Must);
        }
    }

    template <typename TIo, typename T> void DescribeCondition(TIo& io, T& ask, MCMissionKind kind)
    {
        const std::string_view key = DescribeWhich(io, ask.Ask, MCEventWords::Asks);

        if (key.empty())
        {
            return;
        }

        const MCWords forces = ForcesOf(kind);
        const auto inside = [kind](auto& deeper, auto& one) { DescribeCondition(deeper, one, kind); };
        constexpr bool IsReading = !std::is_const_v<T>;

        switch (ask.Ask)
        {
            case MCEventAsk::Time:
            case MCEventAsk::TimeLeft:
                io.Clock(key, ask.Seconds, 0);
                break;
            case MCEventAsk::Captured:
            {
                io.Things(key, ask.Things, 1);
                io.Word("by", ask.Force, forces);
                break;
            }
            case MCEventAsk::Destroyed:
            {
                io.Things(key, ask.Things, MCEventLimit::Things);
                io.Number(AtLeastKey, ask.Number, 1, static_cast<int32_t>(MCEventLimit::Things));
                break;
            }
            case MCEventAsk::Damaged:
            {
                io.Things(key, ask.Things, 1);
                io.Number(ToKey, ask.Number, 1, MCMissionLimit::Percent);
                break;
            }
            case MCEventAsk::Near:
            {
                if constexpr (IsReading)
                {
                    ask.Number = 1;
                }

                io.Things(key, ask.Things, 1);
                io.Number(WithinKey, ask.Within, 1, MCEventLimit::Within, MCEventLimit::WithinStart);
                io.WordOrNames(WhoKey, ask.Force, ask.Units, forces, MCEventLimit::Things);
                io.WordOrNumber(AtLeastKey, ask.Number, AllWord, AllNumber, MCEventLimit::Units, 1);
                break;
            }
            case MCEventAsk::UnitsLeft:
            {
                io.WordOrNames(key, ask.Force, ask.Units, forces, MCEventLimit::Things);
                io.Number("at most", ask.Number, 0, MCEventLimit::Units);
                break;
            }
            case MCEventAsk::Fighting:
            {
                if constexpr (IsReading)
                {
                    ask.Number = 1;
                }

                io.NameOrNames(key, ask.Units, MCEventLimit::Things);
                io.WordOrNumber(AtLeastKey, ask.Number, AllWord, AllNumber, static_cast<int32_t>(MCEventLimit::Things),
                                1);
                break;
            }
            case MCEventAsk::After:
            {
                io.Text(key, ask.Event, MCNeed::Must, MCMissionLimit::Name);
                io.Number("seconds", ask.Seconds, 1, MCMissionLimit::DelaySeconds);
                break;
            }
            case MCEventAsk::Objective:
            {
                DescribeObjectiveNumber(io, key, ask.Number, ask.Team, kind);
                io.Either(IsKey, ask.IsDone, MCEventWords::Done, MCNeed::Must);
                break;
            }
            case MCEventAsk::Chance:
                io.Number(key, ask.Number, 1, MCMissionLimit::Percent);
                break;
            case MCEventAsk::AnyOf:
                io.OneOrList(key, ask.Among, MCEventLimit::Conditions, MCNeed::Must, inside);
                break;
            case MCEventAsk::Not:
                io.OneOrList(key, ask.Among, 1, MCNeed::Must, inside);
                break;
        }
    }

    template <typename TIo, typename T> void DescribeAction(TIo& io, T& act, MCMissionKind kind)
    {
        const std::string_view key = DescribeWhich(io, act.Act, MCEventWords::Acts);

        if (key.empty())
        {
            return;
        }

        const bool match = kind == MCMissionKind::Match;
        // A solo mission has one player to tell.
        const auto team = [&](std::string_view word)
        {
            if (match)
            {
                io.Word(word, act.Team, MCMissionWords::Teams);
            }
        };

        switch (act.Act)
        {
            case MCEventAct::Wait:
                io.Clock(key, act.Seconds, 1);
                break;
            case MCEventAct::Wake:
            case MCEventAct::BringIn:
                io.NameOrNames(key, act.Units, MCEventLimit::Things);
                break;
            case MCEventAct::Say:
            {
                io.Text(key, act.Line, MCNeed::Must, MCEventLimit::Line);
                team(ToKey);
                break;
            }
            case MCEventAct::Voice:
            {
                io.Word(key, act.Number, MCEventWords::Voices, MCNeed::Must);
                team(ToKey);
                break;
            }
            case MCEventAct::Alarm:
                io.Either(key, act.IsFirst, MCEventWords::OnOff, MCNeed::Must);
                break;
            case MCEventAct::Destroy:
                io.Things(key, act.Things, MCEventLimit::Things);
                break;
            case MCEventAct::Damage:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                io.Number(ToKey, act.Number, 1, MCMissionLimit::Percent);
                break;
            }
            case MCEventAct::Side:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                io.Word(IsKey, act.Side, SidesOf(kind), MCNeed::Must);
                break;
            }
            case MCEventAct::Capture:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                io.Either(IsKey, act.IsFirst, MCEventWords::Allowed, MCNeed::Must);
                break;
            }
            case MCEventAct::Gate:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                DescribeKind(io, IsKey, act.Gate, MCEventWords::Gates, MCNeed::Must);
                break;
            }
            case MCEventAct::Objective:
            {
                io.Number(key, act.Number, 1, static_cast<int32_t>(MCMissionLimit::Objectives));
                team(OfKey);
                io.Either(IsKey, act.IsFirst, MCEventWords::Done, MCNeed::Must);
                break;
            }
            case MCEventAct::Reveal:
            {
                io.Things(key, act.Things, 1);
                io.Number(WithinKey, act.Within, 1, MCEventLimit::Within, MCEventLimit::WithinStart);
                io.Word(ToKey, act.Team, match ? MCWords(MCMissionWords::Teams) : MCWords(MCEventWords::SoloShown));
                break;
            }
            case MCEventAct::Marker:
            {
                io.Number(key, act.Number, 1, static_cast<int32_t>(MCMissionLimit::Objectives));
                team(OfKey);
                io.Cell("at", act.At);
                break;
            }
            case MCEventAct::Strike:
            {
                io.Things(key, act.Things, 1);
                io.Either("with", act.IsFirst, MCEventWords::Strikes, MCNeed::May);
                break;
            }
            case MCEventAct::Earthquake:
            {
                // Its reach isn't the one other actions start with.
                if constexpr (!std::is_const_v<T>)
                {
                    act.Within = MCEventLimit::QuakeWithinStart;
                    act.Number = MCEventLimit::Strength;
                }

                io.Things(key, act.Things, 1);
                io.Number(WithinKey, act.Within, 1, MCEventLimit::Within, MCEventLimit::QuakeWithinStart);
                io.Number("strength", act.Number, 1, MCEventLimit::Strength, MCEventLimit::Strength);
                break;
            }
            case MCEventAct::TrainSpeed:
            {
                // Written where it is 0 too, which stops the train.
                constexpr int32_t NoStart = -1;
                io.Number(key, act.Number, 0, MCEventLimit::TrainSpeed, NoStart);
                io.Number("train", act.Train, 1, MCMissionLimit::Trains, 1);
                break;
            }
            case MCEventAct::Orders:
            {
                io.OneOrList(key, act.Orders, MCMissionLimit::Orders, MCNeed::Must, DescribeOrders);
                io.NameOrNames(ForKey, act.Units, MCEventLimit::Things);
                break;
            }
        }
    }

    template <typename TIo, typename T> void DescribeEvent(TIo& io, T& event, MCMissionKind kind)
    {
        const auto condition = [kind](auto& inside, auto& one) { DescribeCondition(inside, one, kind); };
        io.OneOrList(WhenKey, event.When, MCEventLimit::Conditions, MCNeed::Must, condition);
        io.OneOrList(OnlyIfKey, event.OnlyIf, MCEventLimit::Conditions, MCNeed::May, condition);
        io.Flag("again", event.Again);
        io.OneOrList(DoKey, event.Do, MCEventLimit::Actions, MCNeed::Must,
                     [kind](auto& inside, auto& one) { DescribeAction(inside, one, kind); });
    }
}
