#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events in its text (mission/MCMissionFields.h
// says how), and the checks of what they name.

#include "mission/MCMissionFields.h"
#include "mission/MCMissionOrderFields.h"

#include <cstdint>
#include <limits>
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
    inline constexpr std::string_view TrainKey = "train";
    inline constexpr std::string_view NumberKey = "number";
    inline constexpr std::string_view SecondsKey = "seconds";
    inline constexpr std::string_view AlwaysKey = "always";
    inline constexpr std::string_view WithKey = "with";
    inline constexpr std::string_view PartsKey = "parts";
    inline constexpr std::string_view SilentKey = "silent";
    inline constexpr std::string_view HiddenKey = "hidden";
    inline constexpr std::string_view AwakeKey = "awake";
    inline constexpr std::string_view AnyStateKey = "any state";
    inline constexpr std::string_view AsleepKey = "asleep";
    /// <summary>For "at least": every one of them.</summary>
    inline constexpr std::array<std::string_view, 1> AllWord = {"all"};
    inline constexpr std::array<int32_t, 1> AllNumber = {0};
    /// <summary>For a building's picture: the one it has at first, without lights or movement.</summary>
    inline constexpr std::array<std::string_view, 1> PlainWord = {"plain"};
    inline constexpr std::array<int32_t, 1> PlainNumber = {-1};
    /// <summary>For a number that is written whatever it is: no value starts so.</summary>
    inline constexpr int32_t NoStart = (std::numeric_limits<int32_t>::min)();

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
                io.Number(TrainKey, ask.Train, 1, MCMissionLimit::Trains);

                if (ask.Train > 0)
                {
                    io.Numbers(key, ask.Cars, 1, MCTrainPartIds);
                }
                else
                {
                    io.Things(key, ask.Things, MCEventLimit::Things);
                }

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
                io.Number(TrainKey, ask.Train, 1, MCMissionLimit::Trains);

                if (ask.Train > 0)
                {
                    break;
                }

                io.WordOrNames(WhoKey, ask.Force, ask.Units, forces, MCEventLimit::Things);
                io.WordOrNumber(AtLeastKey, ask.Number, AllWord, AllNumber, MCEventLimit::Units, 1);
                io.Flag(AnyStateKey, ask.IsAnyState);
                break;
            }
            case MCEventAsk::UnitsLeft:
            {
                io.WordOrNames(key, ask.Force, ask.Units, forces, MCEventLimit::Things);
                io.Number("at most", ask.Number, 0, MCEventLimit::Units);
                io.Flag(AwakeKey, ask.IsAwake);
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
                io.Number(SecondsKey, ask.Seconds, 1, MCMissionLimit::DelaySeconds);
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
            case MCEventAsk::Switch:
            {
                io.Text(key, ask.Event, MCNeed::Must, MCMissionLimit::Name);
                io.Either(IsKey, ask.IsDone, MCEventWords::OnOff, MCNeed::Must);
                break;
            }
            case MCEventAsk::Counter:
            {
                io.Text(key, ask.Event, MCNeed::Must, MCMissionLimit::Name);
                DescribeKind(io, IsKey, ask.Compare, MCEventWords::Compares, MCNeed::Must);
                io.Number(NumberKey, ask.Number, -MCEventLimit::Count, MCEventLimit::Count, NoStart);
                break;
            }
            case MCEventAsk::Timer:
            {
                io.Text(key, ask.Event, MCNeed::Must, MCMissionLimit::Name);
                io.Number("left", ask.Seconds, 0, MCMissionLimit::DelaySeconds);
                break;
            }
            case MCEventAsk::Alarm:
            {
                io.Either(key, ask.IsDone, MCEventWords::Raised, MCNeed::Must);

                if (ask.IsDone)
                {
                    io.Number(SecondsKey, ask.Seconds, 1, MCMissionLimit::DelaySeconds);
                }

                break;
            }
            case MCEventAsk::UnitsLost:
            {
                io.WordOrNames(key, ask.Force, ask.Units, forces, MCEventLimit::Things);
                io.WordOrNumber(AtLeastKey, ask.Number, AllWord, AllNumber, MCEventLimit::Units);
                DescribeKind(io, "how", ask.Loss, MCEventWords::Losses, MCNeed::May);
                break;
            }
            case MCEventAsk::Gate:
            {
                io.Things(key, ask.Things, 1);
                io.Either(IsKey, ask.IsDone, MCEventWords::OpenOrClosed, MCNeed::Must);
                break;
            }
            case MCEventAsk::AnyOf:
            case MCEventAsk::AllOf:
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
            {
                io.NameOrNames(key, act.Units, MCEventLimit::Things);

                if (!match)
                {
                    io.Flag(AsleepKey, act.IsSilent);
                }

                break;
            }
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
            {
                io.Either(key, act.IsFirst, MCEventWords::OnOff, MCNeed::Must);
                io.Flag(SilentKey, act.IsSilent);
                break;
            }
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
                io.Flag(HiddenKey, act.IsSilent);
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

                if (!match)
                {
                    io.Flag(SilentKey, act.IsSilent);
                    io.Number("spoken", act.Spoken, 1, MCEventLimit::Spoken);
                    io.Number("music", act.Music, 1, MCEventLimit::Music);
                }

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
                // In place of a cell: it follows a unit.
                io.Text(WithKey, act.Named, MCNeed::May, MCMissionLimit::Name);
                io.Number(TrainKey, act.Train, 1, MCMissionLimit::Trains);
                break;
            }
            case MCEventAct::Strike:
            {
                io.Things(key, act.Things, 1);
                io.Either(WithKey, act.IsFirst, MCEventWords::Strikes, MCNeed::May);

                if (!match)
                {
                    io.Word("by", act.Team, MCEventWords::Callers);
                    io.Number(SecondsKey, act.Seconds, MCEventLimit::SoonestStrike, MCEventLimit::StrikeDelay);
                    io.Number("scatter", act.Number, 1, MCEventLimit::Within);
                }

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
                if constexpr (!std::is_const_v<T>)
                {
                    act.Train = 1;
                }

                // Written where it is 0 too, which stops the train.
                io.Number(key, act.Number, 0, MCEventLimit::TrainSpeed, NoStart);
                io.Number(TrainKey, act.Train, 1, MCMissionLimit::Trains, 1);
                break;
            }
            case MCEventAct::Switch:
            {
                io.Text(key, act.Named, MCNeed::Must, MCMissionLimit::Name);
                io.Either(IsKey, act.IsFirst, MCEventWords::OnOff, MCNeed::Must);
                break;
            }
            case MCEventAct::Counter:
            {
                io.Text(key, act.Named, MCNeed::Must, MCMissionLimit::Name);
                DescribeKind(io, "change", act.Change, MCEventWords::Changes, MCNeed::Must);
                const bool isByChance = act.Change == MCCounterChange::ByChance;

                if constexpr (!std::is_const_v<T>)
                {
                    // One or none, where the text has no number.
                    act.Number = isByChance ? 1 : act.Number;
                }

                io.Number(NumberKey, act.Number, isByChance ? 1 : -MCEventLimit::Count,
                          isByChance ? MCEventLimit::Chance : MCEventLimit::Count, NoStart);
                break;
            }
            case MCEventAct::Timer:
            {
                io.Text(key, act.Named, MCNeed::Must, MCMissionLimit::Name);
                io.Number(SecondsKey, act.Seconds, 0, MCMissionLimit::DelaySeconds);
                break;
            }
            case MCEventAct::Power:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                io.Either(IsKey, act.IsFirst, MCEventWords::OnOff, MCNeed::Must);
                break;
            }
            case MCEventAct::Contact:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                io.Either(IsKey, act.IsFirst, MCEventWords::Shown, MCNeed::Must);
                io.Flag("on sensors", act.OnSensors);
                break;
            }
            case MCEventAct::Animation:
            {
                io.Things(key, act.Things, MCEventLimit::Things);
                // In place of a picture: the counter that has its number.
                io.Text(WithKey, act.Named, MCNeed::May, MCMissionLimit::Name);
                io.WordOrNumber("picture", act.Number, PlainWord, PlainNumber, MCEventLimit::Animation,
                                act.Named.empty() ? NoStart : 0);
                break;
            }
            case MCEventAct::Sound:
                io.WordOrNumber(key, act.Number, MCEventWords::Sounds, MCEventWords::SoundNumbers, MCEventLimit::Sound,
                                NoStart);
                break;
            case MCEventAct::Support:
            {
                if constexpr (!std::is_const_v<T>)
                {
                    act.Number = 1;
                }

                io.Word(key, act.Support, MCEventWords::Supports, MCNeed::Must);
                io.Number(NumberKey, act.Number, 1, MCEventLimit::Strikes, 1);
                break;
            }
            case MCEventAct::CloseBay:
                io.Things(key, act.Things, MCEventLimit::Things);
                break;
            case MCEventAct::End:
                DescribeKind(io, key, act.Ending, MCEventWords::Ends, MCNeed::Must);
                break;
            case MCEventAct::Salvage:
            {
                io.Things(key, act.Things, 1);
                io.Counts(PartsKey, act.Parts, MCCountRange{.Least = 1, .Most = MCEventLimit::Salvage});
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
        io.Flag(AlwaysKey, event.Always);
        io.OneOrList(DoKey, event.Do, MCEventLimit::Actions, MCNeed::Must,
                     [kind](auto& inside, auto& one) { DescribeAction(inside, one, kind); });
    }
}
