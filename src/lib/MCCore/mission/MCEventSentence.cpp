#include "mission/MCEventSentence.h"

#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>
#include <utility>
#include <vector>

using namespace MCMissionFields;

namespace
{
    /// <summary>The names a sentence says; of more it says how many.</summary>
    constexpr size_t NamesSaid = 4;
    constexpr std::string_view The = "the ";
    constexpr std::string_view NoOne = "none";
    /// <summary>What a sentence says of a kind this has no words for.</summary>
    constexpr std::string_view Unknown = "something this version has no words for";

    /// <summary>Whether a sentence says that something is so, or that it isn't.</summary>
    enum class Says
    {
        So,
        NotSo,
    };

    std::string WordAt(MCWords words, size_t place)
    {
        return std::string(place < words.size() ? words[place] : Unknown);
    }

    /// <summary>
    /// A thing of the map by its name: "the depot", but "Processing Plant 2" and "guard 1", which are names of their own.
    /// </summary>
    std::string Called(std::string_view name)
    {
        const bool isWord = !name.empty() && name.front() >= 'a' && name.front() <= 'z' && !name.starts_with(The) &&
                            std::ranges::none_of(name, [](char letter) { return letter >= '0' && letter <= '9'; });
        return isWord ? std::string(The) + std::string(name) : std::string(name);
    }

    std::string CellText(const MCMapCell& cell)
    {
        return std::format("[{}, {}]", cell.Col, cell.Row);
    }

    std::string PlaceText(const MCMapCell& cell)
    {
        return std::format("the place at {}", CellText(cell));
    }

    /// <summary>"a, b and c", the first of many alone.</summary>
    std::string Together(const std::vector<std::string>& names, std::string_view last = "and")
    {
        const size_t said = names.size() > NamesSaid ? NamesSaid : names.size();
        std::string text;

        for (size_t i = 0; i < said; i++)
        {
            const bool isLast = i + 1 == names.size();
            text += i == 0 ? "" : (isLast ? std::format(" {} ", last) : ", ");
            text += names[i];
        }

        return said == names.size() ? text : std::format("{} {} {} more", text, last, names.size() - said);
    }

    std::string TimeText(int32_t seconds)
    {
        return std::format("{}:{:02}", seconds / SecondsAMinute, seconds % SecondsAMinute);
    }

    std::string SecondsText(int32_t seconds)
    {
        return std::format("{} {}", seconds, seconds == 1 ? "second" : "seconds");
    }

    /// <summary>What a sentence says of an event's conditions and actions, without its capital.</summary>
    class EventWords
    {
    public:
        explicit EventWords(const MCMissionSource& mission)
            : _mission(mission), _isMatch(mission.Kind == MCMissionKind::Match)
        {
        }

        std::string Condition(const MCEventCondition& ask, Says says) const
        {
            const bool isSo = says == Says::So;

            switch (ask.Ask)
            {
                case MCEventAsk::Time:
                    return ask.Seconds == 0 && isSo ? "the mission begins"
                                                    : std::format("the mission {} run for {}", isSo ? "has" : "hasn't",
                                                                  TimeText(ask.Seconds));
                case MCEventAsk::TimeLeft:
                    return isSo ? std::format("the time left is {}{}", TimeText(ask.Seconds),
                                              ask.Seconds == 0 ? "" : " or less")
                                : std::format("the time left is more than {}", TimeText(ask.Seconds));
                case MCEventAsk::Captured:
                {
                    const std::string by =
                        ask.Force.has_value() ? std::format(" by {}", Force(*ask.Force)) : std::string();
                    return std::format("{} {} captured{}", Things(ask.Things), Is(ask.Things.size(), says), by);
                }
                case MCEventAsk::Destroyed:
                    return Destroyed(ask, says);
                case MCEventAsk::Damaged:
                    return isSo ? std::format("{} is at least {} % damaged", Things(ask.Things), ask.Number)
                                : std::format("{} is less than {} % damaged", Things(ask.Things), ask.Number);
                case MCEventAsk::Near:
                    return Near(ask, says);
                case MCEventAsk::UnitsLeft:
                    return UnitsLeft(ask, says);
                case MCEventAsk::Fighting:
                    return UnitsAre(ask, says, "fighting");
                case MCEventAsk::After:
                {
                    return ask.Seconds == 0
                               ? std::format("{} {} happened", Quoted(ask.Event), isSo ? "has" : "hasn't")
                               : std::format("{} {} passed since {}", SecondsText(ask.Seconds),
                                             ask.Seconds == 1 ? (isSo ? "has" : "hasn't") : (isSo ? "have" : "haven't"),
                                             Quoted(ask.Event));
                }
                case MCEventAsk::Objective:
                {
                    const std::string name = MCObjectiveName(_mission, ask.Number, ask.Team);
                    return ask.IsDone ? std::format("{} {} done", name, isSo ? "is" : "isn't")
                                      : std::format("{} {} failed", name, isSo ? "has" : "hasn't");
                }
                case MCEventAsk::Chance:
                {
                    constexpr int32_t Whole = 100;
                    return std::format("{} % of the time", isSo ? ask.Number : Whole - ask.Number);
                }
                case MCEventAsk::AnyOf:
                    return std::format("{} of these: {}", isSo ? "any" : NoOne, Among(ask));
                case MCEventAsk::Not:
                    return ask.Among.empty() ? std::string(Unknown)
                                             : Condition(ask.Among.front(), isSo ? Says::NotSo : Says::So);
            }

            return std::string(Unknown);
        }

        std::string Action(const MCEventAction& act) const
        {
            switch (act.Act)
            {
                case MCEventAct::Wait:
                    return std::format("wait {}",
                                       act.Seconds < SecondsAMinute ? SecondsText(act.Seconds) : TimeText(act.Seconds));
                case MCEventAct::Wake:
                    return std::format("wake {}", Units(act.Units));
                case MCEventAct::BringIn:
                    return std::format("bring in {}", Units(act.Units));
                case MCEventAct::Say:
                    return std::format("say{}: {}", Listener(act), act.Line);
                case MCEventAct::Voice:
                    return std::format("the computer's voice{}: {}", Listener(act),
                                       MCCapital(WordAt(MCEventWords::Voices, static_cast<size_t>(act.Number))));
                case MCEventAct::Alarm:
                    return act.IsFirst ? "sound the alarm" : "stop the alarm";
                case MCEventAct::Destroy:
                    return std::format("destroy {}", Things(act.Things));
                case MCEventAct::Damage:
                    return std::format("make {} {} % damaged", Things(act.Things), act.Number);
                case MCEventAct::Side:
                    return Side(act);
                case MCEventAct::Capture:
                    return act.IsFirst ? std::format("allow the capture of {}", Things(act.Things))
                                       : std::format("refuse the capture of {}", Things(act.Things));
                case MCEventAct::Gate:
                    return Gate(act);
                case MCEventAct::Objective:
                    return std::format("mark {} as {}", MCObjectiveName(_mission, act.Number, act.Team.value_or(0)),
                                       act.IsFirst ? "done" : "failed");
                case MCEventAct::Reveal:
                    return std::format("show {} the map within {} m of {}",
                                       _isMatch ? Told(act.Team) : Force(act.Team.value_or(MCEventForce::First)),
                                       act.Within, PlaceOf(act.Things));
                case MCEventAct::Marker:
                    return std::format("move the marker of {} to {}",
                                       MCObjectiveName(_mission, act.Number, act.Team.value_or(0)),
                                       act.At.has_value() ? CellText(*act.At) : std::string(NoOne));
                case MCEventAct::Strike:
                    return std::format("call {} artillery strike on {}", act.IsFirst ? "a large" : "a small",
                                       PlaceOf(act.Things));
                case MCEventAct::Earthquake:
                    return std::format("make an earthquake of {} % within {} m of {}", act.Number, act.Within,
                                       PlaceOf(act.Things));
                case MCEventAct::TrainSpeed:
                    return act.Number == 0 ? std::format("stop train {}", act.Train)
                                           : std::format("run train {} at {} m/s", act.Train, act.Number);
                case MCEventAct::Orders:
                    return std::format("give {} new orders: {}", Units(act.Units), OrdersText(act.Orders));
            }

            return std::string(Unknown);
        }

    private:
        /// <summary>What <paramref name="orders"/> are to do, one after another.</summary>
        static std::string OrdersText(const std::vector<MCMissionOrders>& orders)
        {
            std::vector<std::string> names;
            std::ranges::transform(orders, std::back_inserter(names), [](const MCMissionOrders& one)
                                   { return WordAt(MCMissionWords::Orders, static_cast<size_t>(one.Do)); });
            return Together(names, "then");
        }

        /// <summary>"is" or "are", or their opposites.</summary>
        static std::string_view Is(size_t count, Says says)
        {
            return says == Says::So ? (count > 1 ? "are" : "is") : (count > 1 ? "aren't" : "isn't");
        }

        /// <summary>The names of buildings, walls and bridges, each as <see cref="Called"/> says.</summary>
        static std::vector<std::string> NamesOf(const std::vector<MCEventThing>& things)
        {
            std::vector<std::string> names;
            std::ranges::transform(things, std::back_inserter(names),
                                   [](const MCEventThing& thing)
                                   {
                                       return thing.Cell.has_value()
                                                  ? std::format("the wall or bridge at {}", CellText(*thing.Cell))
                                                  : Called(thing.Name);
                                   });
            return names;
        }

        static std::vector<std::string> NamesOf(const std::vector<std::string>& units)
        {
            std::vector<std::string> names;
            std::ranges::transform(units, std::back_inserter(names), Called);
            return names;
        }

        static std::string Things(const std::vector<MCEventThing>& things)
        {
            return things.empty() ? "no building" : Together(NamesOf(things));
        }

        static std::string Units(const std::vector<std::string>& units)
        {
            return units.empty() ? "no unit" : Together(NamesOf(units));
        }

        /// <summary>The place an event is about: a building's, or any.</summary>
        static std::string PlaceOf(const std::vector<MCEventThing>& things)
        {
            return things.empty()                    ? "no place"
                   : things.front().Cell.has_value() ? PlaceText(*things.front().Cell)
                                                     : Called(things.front().Name);
        }

        /// <summary>Whose units or capture: "team 1", "the player".</summary>
        std::string Force(int32_t force) const
        {
            constexpr std::array<std::string_view, 3> MatchForces = {"team 1", "team 2", "the third side"};
            constexpr std::array<std::string_view, 3> SoloForces = {"the player", "the enemy", "the allies"};
            return WordAt(_isMatch ? MCWords(MatchForces) : MCWords(SoloForces), static_cast<size_t>(force));
        }

        /// <summary>Of a force: "team 1's", "the allies'".</summary>
        std::string ForceOwn(int32_t force) const
        {
            const std::string name = Force(force);
            return name + (name.ends_with('s') ? "'" : "'s");
        }

        std::string Destroyed(const MCEventCondition& ask, Says says) const
        {
            const size_t count = ask.Things.size();
            const bool isAll = ask.Number == 0 || static_cast<size_t>(ask.Number) == count;

            if (count < 2 || (isAll && says == Says::So))
            {
                return std::format("{} {} destroyed", Things(ask.Things), Is(count, says));
            }

            const std::string which = isAll              ? "not all of these are"
                                      : says == Says::So ? std::format("at least {} of these {}", ask.Number,
                                                                       Is(static_cast<size_t>(ask.Number), says))
                                                         : std::format("fewer than {} of these are", ask.Number);
            return std::format("{} destroyed: {}", which, Things(ask.Things));
        }

        std::string Near(const MCEventCondition& ask, Says says) const
        {
            return UnitsAre(ask, says, std::format("within {} m of {}", ask.Within, PlaceOf(ask.Things)));
        }

        /// <summary>How many of the units <paramref name="ask"/> is about are <paramref name="where"/>, or fighting.</summary>
        std::string UnitsAre(const MCEventCondition& ask, Says says, std::string_view where) const
        {
            const bool isSo = says == Says::So;

            if (!ask.Force.has_value() && ask.Units.size() < 2)
            {
                return std::format("{} {} {}", Units(ask.Units), Is(1, says), where);
            }

            if (!ask.Force.has_value() && isSo && ask.Number <= 1)
            {
                return ask.Number == 0 ? std::format("{} are {}", Units(ask.Units), where)
                                       : std::format("{} is {}", Together(NamesOf(ask.Units), "or"), where);
            }

            const std::string whose =
                ask.Force.has_value() ? std::format("{} units", ForceOwn(*ask.Force)) : "these units";
            std::string which;

            if (ask.Number == 0)
            {
                which = std::format("{} of {} are", isSo ? "all" : "not all", whose);
            }
            else if (ask.Number == 1)
            {
                which = std::format("{} of {} is", isSo ? "one" : NoOne, whose);
            }
            else
            {
                which = std::format("{} {} of {} are", isSo ? "at least" : "fewer than", ask.Number, whose);
            }

            return ask.Force.has_value() ? std::format("{} {}", which, where)
                                         : std::format("{} {}: {}", which, where, Units(ask.Units));
        }

        std::string UnitsLeft(const MCEventCondition& ask, Says says) const
        {
            const bool isSo = says == Says::So;

            if (!ask.Force.has_value() && ask.Units.size() == 1 && ask.Number == 0)
            {
                return std::format("{} is {} in play", Units(ask.Units), isSo ? "no longer" : "still");
            }

            const std::string whose = ask.Force.has_value() ? std::format("units of {} left", Force(*ask.Force))
                                                            : std::format("left of {}", Units(ask.Units));
            const std::string many = !isSo             ? std::format("more than {}", ask.Number)
                                     : ask.Number == 0 ? std::string(NoOne)
                                                       : std::format("{} or fewer", ask.Number);
            return std::format("{}: {}", whose, many);
        }

        /// <summary>What any of is needed: one after the other, a list in it in ( ).</summary>
        std::string Among(const MCEventCondition& ask) const
        {
            std::string text;

            for (const MCEventCondition& one : ask.Among)
            {
                const std::string said = Condition(one, Says::So);
                text += text.empty() ? "" : "; ";
                text += one.Among.size() > 1 ? std::format("({})", said) : said;
            }

            return text.empty() ? std::string(NoOne) : text;
        }

        /// <summary>Who an action tells: "team 1", "both teams", "the player".</summary>
        std::string Told(const std::optional<int32_t>& team) const
        {
            return !_isMatch ? "the player" : team.has_value() ? WordAt(MCMissionWords::Teams, *team) : "both teams";
        }

        /// <summary>" to team 1"; nothing in a solo mission, which has one player to tell.</summary>
        std::string Listener(const MCEventAction& act) const
        {
            return _isMatch ? std::format(" to {}", Told(act.Team)) : std::string();
        }

        std::string Side(const MCEventAction& act) const
        {
            constexpr std::array<std::string_view, 4> MatchSides = {"", "team 2", "team 1", "the third side"};
            constexpr std::array<std::string_view, 3> SoloSides = {"", "the enemy", "the player and the allies"};

            return act.Side == MCMapSide::Neutral
                       ? std::format("make {} neutral", Things(act.Things))
                       : std::format("give {} to {}", Things(act.Things),
                                     WordAt(_isMatch ? MCWords(MatchSides) : MCWords(SoloSides),
                                            static_cast<size_t>(act.Side)));
        }

        static std::string Gate(const MCEventAction& act)
        {
            const std::string gates = Things(act.Things);

            switch (act.Gate)
            {
                case MCGateState::Open:
                    return std::format("keep {} open", gates);
                case MCGateState::Closed:
                    return std::format("keep {} closed", gates);
                case MCGateState::Free:
                    return std::format("let {} open and close by {}", gates,
                                       act.Things.size() > 1 ? "themselves" : "itself");
            }

            return std::string(Unknown);
        }

        const MCMissionSource& _mission;
        bool _isMatch = false;
    };
}

std::string MCCapital(std::string text)
{
    if (!text.empty() && text.front() >= 'a' && text.front() <= 'z')
    {
        text.front() = static_cast<char>(text.front() - ('a' - 'A'));
    }

    return text;
}

std::string MCObjectiveName(const MCMissionSource& mission, int32_t number, int32_t team)
{
    const bool isMatch = mission.Kind == MCMissionKind::Match;
    const auto list = static_cast<size_t>(isMatch ? team : 0);

    if (number < 1)
    {
        return "a removed objective";
    }

    std::string name = std::format("objective {}", number);

    if (list >= mission.Objectives.size())
    {
        return name;
    }

    name += isMatch ? std::format(" of {}", MCMissionWords::Teams[list]) : "";

    if (static_cast<size_t>(number) > mission.Objectives[list].size())
    {
        return name;
    }

    const MCMissionObjective& objective = mission.Objectives[list][static_cast<size_t>(number) - 1];
    return std::format("{} ({})", name,
                       objective.Description.empty()
                           ? WordAt(MCMissionWords::Objectives, static_cast<size_t>(objective.Do))
                           : objective.Description);
}

std::string MCEventSentence(const MCEventCondition& condition, const MCMissionSource& mission)
{
    return MCCapital(EventWords(mission).Condition(condition, Says::So));
}

std::string MCEventSentence(const MCEventAction& action, const MCMissionSource& mission)
{
    return MCCapital(EventWords(mission).Action(action));
}
