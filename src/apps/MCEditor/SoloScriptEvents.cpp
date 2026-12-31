#include "stdafx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "EditorMap.h"
#include "MissionFile.h"
#include "MissionScriptText.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "SoloScriptEvents.h"
#include "network/MCMapUnits.h"

// Port-only (Redux HD): 1998's look-outs, arrivals, wake-ups and trains as events (SoloScriptEvents.h). A statement is taken
// only where the events do the same at the same moment: anything else about it leaves it in the script.

namespace
{
    constexpr std::string_view CHECK_START = "if(";
    constexpr std::string_view CHECK_THEN = ")then";
    constexpr std::string_view CHECK_ENDS = "endif";
    /// <summary>What a save's FIT says a unit of the map is, and every mission's of 1998, in meters.</summary>
    constexpr double METERS = 0.2;

    /// <summary>The forces a script names, by their commander among the units' numbers (MCUnitPartId).</summary>
    struct Force
    {
        std::string_view name;
        /// <summary>Its groups' names, up to their number.</summary>
        std::string_view group;
        int32_t commander = 0;
        int32_t side = 0;
        int32_t event = 0;
    };

    constexpr std::array<Force, 3> FORCES = {{{.name = "player_force",
                                               .group = "player_lance",
                                               .commander = 0,
                                               .side = MCMapSide::Team1,
                                               .event = MCEventForce::First},
                                              {.name = "clan_force",
                                               .group = "clan_star",
                                               .commander = 1,
                                               .side = MCMapSide::Team2,
                                               .event = MCEventForce::Second},
                                              {.name = "allied_force",
                                               .group = "allied_lance",
                                               .commander = 2,
                                               .side = MCMapSide::Team1,
                                               .event = MCEventForce::Third}}};

    struct Point
    {
        std::array<std::optional<double>, 3> at;
    };

    /// <summary>What a statement does once what it waits for is so.</summary>
    struct Deed
    {
        std::vector<MCEventAction> does;
        /// <summary>The seconds that a unit comes in at, for its own setting.</summary>
        std::vector<std::pair<MoverObject*, int32_t>> arrivals;
        std::optional<MCEventCondition> when;
        /// <summary>The variable that says it isn't done yet, or that it is, "vehicleactivated[3]"; empty for none.</summary>
        std::string flag;
        /// <summary>What that has to be for it to be done.</summary>
        bool isFlagTrue = false;
        /// <summary>The unit asleep whose place it waits at, which has to stay there.</summary>
        MCOptionalRef<const MoverObject> beside;
    };

    /// <summary>What a statement does to a unit, or to one that can't be told, besides showing a place.</summary>
    struct Touch
    {
        const ScriptStatement* statement = nullptr;
        MCOptionalRef<const MoverObject> unit;
        bool isWaking = false;
    };

    /// <summary>A train's speed that a statement sets, by any of its cars; of one that can't be told, any train's.</summary>
    struct SpeedSet
    {
        const ScriptStatement* statement = nullptr;
        std::optional<int32_t> train;
    };

    constexpr std::string_view SETS_ACTIVE = "setobjectactive(";
    constexpr std::string_view SETS_SPEED = "settrainspeed(";

    /// <summary>"setobjectactive(x,true)": of what, and whether it is so.</summary>
    struct Setting
    {
        std::string of;
        bool isTrue = false;
    };

    /// <summary>What <paramref name="text"/> sets by <paramref name="call"/>, "setobjectactive("; none for another line.</summary>
    std::optional<Setting> settingIn(std::string_view text, std::string_view call)
    {
        const size_t comma = text.rfind(',');

        if (!text.starts_with(call) || comma == std::string_view::npos || comma < call.size())
        {
            return std::nullopt;
        }

        return Setting{.of = std::string(text.substr(call.size(), comma - call.size())),
                       .isTrue = text.substr(comma) == ",true)"};
    }

    std::optional<double> numberOf(std::string_view text)
    {
        const std::string whole(text);
        char* end = nullptr;
        const double number = std::strtod(whole.c_str(), &end);
        return !whole.empty() && end == whole.c_str() + whole.size() && std::isfinite(number) ? std::optional(number)
                                                                                              : std::nullopt;
    }

    /// <summary>What <paramref name="text"/>, a check's line, asks; none for another line.</summary>
    std::optional<std::string_view> askedIn(std::string_view text)
    {
        if (!text.starts_with(CHECK_START) || !text.ends_with(CHECK_THEN))
        {
            return std::nullopt;
        }

        text.remove_prefix(CHECK_START.size());
        text.remove_suffix(CHECK_THEN.size());
        return text;
    }

    MCOptionalRef<const Force> forceNamed(std::string_view name)
    {
        const auto found = std::ranges::find(FORCES, name, &Force::name);
        return found != FORCES.end() ? MCOptionalRef<const Force>(*found) : std::nullopt;
    }

    class ScriptEventReader
    {
    public:
        ScriptEventReader(EditorMap& map, const ScriptOutline& script, const std::set<size_t>& lines,
                          const ScriptedThings& things)
            : _map(map), _script(script), _lines(lines), _things(things)
        {
            for (const ScriptStatement& statement : script.start())
            {
                addCapturable(statement);
            }

            for (const std::vector<ScriptStatement>* const part :
                 {&script.start(), &script.passes(), &script.functions()})
            {
                for (const ScriptStatement& statement : *part)
                {
                    addStatement(statement);
                }
            }
        }

        ScriptAsEvents read()
        {
            for (const ScriptStatement& statement : _script.passes())
            {
                _statement = statement.first;

                if (const std::vector<Deed> deeds = windowOf(statement); !deeds.empty())
                {
                    put(deeds, statement, {});
                }
                else if (std::optional<Deed> once = onceOf(statement); once.has_value())
                {
                    if (const std::optional<std::set<size_t>> starts =
                            startsOfFlag(once->flag, once->isFlagTrue, statement);
                        starts.has_value())
                    {
                        put({std::move(*once)}, statement, *starts);
                    }
                }
            }

            _map.events.insert(_map.events.end(), std::make_move_iterator(_events.begin()),
                               std::make_move_iterator(_events.end()));
            return {.lines = std::move(_taken), .placeOf = std::move(_placeOf)};
        }

    private:
        const std::string& textAt(size_t line) const { return _script.script().lines[line].text; }

        /// <summary>Notes a building that a statement of the start lets be captured.</summary>
        void addCapturable(const ScriptStatement& statement)
        {
            const std::optional<Setting> lets = statement.first == statement.last
                                                    ? settingIn(textAt(statement.first), "setcaptureable(")
                                                    : std::nullopt;
            EditorObject* const building = lets.has_value() ? _things.building(lets->of) : nullptr;

            if (building == nullptr)
            {
                return;
            }

            if (lets->isTrue)
            {
                _capturable.insert(building);
            }
            else
            {
                _capturable.erase(building);
            }
        }

        /// <summary>Notes a statement's words, the units it wakes or puts to sleep, and a train's speed.</summary>
        void addStatement(const ScriptStatement& statement)
        {
            for (const std::string& word : _script.wordsOf(statement))
            {
                _naming[word].push_back(&statement);
            }

            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const std::string_view text = textAt(line);

                if (text.starts_with(SETS_SPEED))
                {
                    const auto parts = partsOf(text, "settrainspeed(?,?)");
                    const std::optional<int32_t> car = parts.has_value() ? wholeNumberOf(parts->front()) : std::nullopt;
                    const bool isCar = car.has_value() && *car >= MCFirstTrainPartId;
                    _speeds.push_back({.statement = &statement,
                                       .train = isCar ? std::optional((*car - MCFirstTrainPartId) / MCTrainPartIds + 1)
                                                      : std::nullopt});
                }

                if (const std::optional<Setting> sets = settingIn(text, SETS_ACTIVE);
                    sets.has_value() && _things.building(sets->of) == nullptr)
                {
                    const std::optional<ScriptedUnit> unit = unitOf(sets->of);
                    _touches.push_back(
                        {.statement = &statement,
                         .unit = unit.has_value() ? MCOptionalRef<const MoverObject>(*unit->unit) : std::nullopt,
                         .isWaking = sets->isTrue});
                }
            }
        }

        /// <summary>
        /// Whether what <paramref name="deed"/> does stands however late the statements that stay in the script come: the
        /// events are before them in each pass. No other sets that train's speed or puts that unit to sleep, and none but
        /// this moves the sleeping unit it waits at.
        /// </summary>
        bool isAlone(const Deed& deed, const ScriptStatement& statement) const
        {
            const auto isOf = [](const MCOptionalRef<const MoverObject>& unit, const MoverObject& one)
            { return !unit.has_value() || &unit->get() == &one; };

            for (const Touch& touch : _touches)
            {
                const bool isWaked = std::ranges::any_of(
                    deed.does,
                    [&touch](const MCEventAction& act)
                    {
                        return act.Act == MCEventAct::Wake &&
                               (!touch.unit.has_value() || std::ranges::contains(act.Units, touch.unit->get().name));
                    });

                if ((isWaked && !touch.isWaking) ||
                    (deed.beside.has_value() && touch.statement != &statement && isOf(touch.unit, deed.beside->get())))
                {
                    return false;
                }
            }

            const auto setsAnother = [&](const MCEventAction& act)
            {
                return act.Act == MCEventAct::TrainSpeed &&
                       std::ranges::any_of(_speeds,
                                           [&](const SpeedSet& other)
                                           {
                                               return other.statement != &statement &&
                                                      (!other.train.has_value() || other.train == act.Train);
                                           });
            };

            return std::ranges::none_of(deed.does, setsAnother);
        }

        /// <summary>
        /// Whether <paramref name="line"/>, which does something, is one that a save's script doesn't have: some of a
        /// look-out's are what the editor writes for a building to guard.
        /// </summary>
        bool isLeft(size_t line) const { return _lines.contains(line); }

        /// <summary>Takes "aPoint[0] = -2858;"; false for another line.</summary>
        static bool setPoint(std::string_view text, Point& point)
        {
            const auto parts = partsOf(text, "apoint[?]=?");
            const std::optional<int32_t> way = parts.has_value() ? wholeNumberOf(parts->front()) : std::nullopt;

            if (!way.has_value() || *way < 0 || static_cast<size_t>(*way) >= point.at.size())
            {
                return false;
            }

            point.at[static_cast<size_t>(*way)] = numberOf(parts->back());
            return true;
        }

        std::optional<MCEventThing> thingAt(const Point& point) const
        {
            return point.at[0].has_value() && point.at[1].has_value() ? eventPlaceAt(_map, *point.at[0], *point.at[1])
                                                                      : std::nullopt;
        }

        /// <summary>
        /// The condition that one of <paramref name="force"/>'s units is less than <paramref name="radius"/> meters from a
        /// place. 1998's map makers gave a radius past the end of the map for "at once"; where none of the units is there and
        /// awake, that has to wait for one, which an event can't.
        /// </summary>
        std::optional<MCEventCondition> nearOf(std::string_view force, std::optional<double> radius, double x,
                                               double y) const
        {
            const MCOptionalRef<const Force> who = forceNamed(force);

            if (!who.has_value() || !radius.has_value() || !(*radius > 0.0))
            {
                return std::nullopt;
            }

            const auto awake = [&](const EditorObject* object)
            {
                const auto& unit = static_cast<const MoverObject&>(*object);
                return unit.side == who->get().side && unit.entryTime == MCUnitEntry::InPlay && !unit.joinsPlayer;
            };

            if (isPastEveryCorner(_map, *radius, x, y))
            {
                return who->get().event == MCEventForce::First || std::ranges::any_of(_map.movers, awake)
                           ? std::optional(MCEventCondition{.Ask = MCEventAsk::Time, .Seconds = 0})
                           : std::nullopt;
            }

            const std::optional<MCEventThing> place = eventPlaceAt(_map, x, y);
            const double whole = std::floor(*radius);

            if (!place.has_value() || whole != *radius || *radius > MCEventLimit::Within)
            {
                return std::nullopt;
            }

            return MCEventCondition{.Ask = MCEventAsk::Near,
                                    .Things = {*place},
                                    .Force = who->get().event,
                                    .Within = static_cast<int32_t>(whole),
                                    .Number = 1};
        }

        /// <summary>
        /// What a check of <paramref name="deed"/>'s statement waits for; none for what an event has no words for.
        /// </summary>
        std::optional<MCEventCondition> waitsFor(std::string_view asked, const Point& point, Deed& deed) const
        {
            if (const auto parts = partsOf(asked, "distancetoposition(@,apoint)<?"); parts.has_value())
            {
                return point.at[0].has_value() && point.at[1].has_value()
                           ? nearOf(parts->front(), numberOf(parts->back()), *point.at[0], *point.at[1])
                           : std::nullopt;
            }

            constexpr std::string_view FromUnit = "distancetoobject(";
            constexpr std::string_view Less = ")<";

            if (const size_t less = asked.rfind(Less), comma = asked.find(',');
                asked.starts_with(FromUnit) && less != std::string_view::npos && comma < less)
            {
                const std::optional<ScriptedUnit> unit = unitOf(asked.substr(comma + 1, less - comma - 1));

                // It stays where it is for as long as it sleeps (isAlone).
                if (!unit.has_value() || unit->unit->entryTime != MCUnitEntry::Asleep)
                {
                    return std::nullopt;
                }

                deed.beside = *unit->unit;

                return nearOf(asked.substr(FromUnit.size(), comma - FromUnit.size()),
                              numberOf(asked.substr(less + Less.size())), unit->x, unit->y);
            }

            if (const auto parts = partsOf(asked, "gametime>=?"); parts.has_value())
            {
                const std::optional<int32_t> seconds = wholeNumberOf(parts->front());
                return seconds.has_value() && *seconds >= 0 && *seconds <= MCUnitEntry::Latest
                           ? std::optional(MCEventCondition{.Ask = MCEventAsk::Time, .Seconds = *seconds})
                           : std::nullopt;
            }

            if (const auto parts = partsOf(asked, "iscaptured(@)==1"); parts.has_value())
            {
                EditorObject* const building = _things.building(parts->front());

                // An event that waits for it lets it be captured from the start. A name that is another's first may have been
                // the other's there.
                if (building != nullptr && objectLibrary->isCapturable(building->id) &&
                    _capturable.contains(building) && !isSetAgain(parts->front()))
                {
                    return MCEventCondition{
                        .Ask = MCEventAsk::Captured,
                        .Things = {{.Name = nameBuilding(_map, *building, {}), .Cell = std::nullopt}}};
                }
            }

            return std::nullopt;
        }

        /// <summary>Whether more than one line gives a value to <paramref name="name"/>.</summary>
        bool isSetAgain(const std::string& name) const
        {
            const auto naming = _naming.find(name);
            size_t lines = 0;

            if (naming == _naming.end())
            {
                return false;
            }

            for (const ScriptStatement* const one : naming->second)
            {
                for (size_t line = one->first; line <= one->last; line++)
                {
                    lines += _script.sets({.first = line, .last = line}, name) ? 1 : 0;
                }
            }

            return lines > 1;
        }

        std::optional<ScriptedUnit> unitOf(std::string_view said) const
        {
            const std::optional<int32_t> number = unitNumberOf(said);
            const std::optional<ScriptedUnit> unit = number.has_value() ? _things.unit(*number) : std::nullopt;
            return unit.has_value() && !unit->unit->name.empty() ? unit : std::nullopt;
        }

        /// <summary>
        /// Takes what <paramref name="text"/> does into <paramref name="deed"/>: a place shown, a unit woken or brought in, a
        /// train's speed. A unit that comes in at <paramref name="time"/> has that as a setting of its own.
        /// </summary>
        bool addDoing(std::string_view text, const Point& point, std::optional<int32_t> time, Deed& deed) const
        {
            if (const auto parts = partsOf(text, "setrevealed(?,?,apoint)"); parts.has_value())
            {
                // The game takes a radius without its point for next to nothing.
                const std::optional<int32_t> side = wholeNumberOf(parts->front());
                const std::optional<int32_t> radius =
                    parts->back().contains('.') ? wholeNumberOf(parts->back()) : std::nullopt;
                const std::optional<MCEventThing> place = thingAt(point);

                if (!place.has_value() || (side != 1 && side != -1) || !radius.has_value() || *radius < 1 ||
                    *radius > MCEventLimit::Within)
                {
                    return false;
                }

                deed.does.push_back({.Act = MCEventAct::Reveal,
                                     .Things = {*place},
                                     .Team = side == -1 ? std::optional(MCEventForce::Second) : std::nullopt,
                                     .Within = *radius});
                return true;
            }

            if (const auto parts = partsOf(text, "settrainspeed(?,?)"); parts.has_value())
            {
                const std::optional<int32_t> car = wholeNumberOf(parts->front());
                const std::optional<int32_t> speed =
                    parts->back().contains('.') ? wholeNumberOf(parts->back()) : std::nullopt;
                const auto train = std::ranges::find_if(_things.trains, [&](int32_t number)
                                                        { return car == MCTrainPartId(number - 1, 0); });

                if (train == _things.trains.end() || !speed.has_value() || *speed < 0 ||
                    *speed > MCEventLimit::TrainSpeed)
                {
                    return false;
                }

                deed.does.push_back({.Act = MCEventAct::TrainSpeed, .Number = *speed, .Train = *train});
                return true;
            }

            constexpr std::string_view Creates = "objectcreate(";

            if (const std::optional<Setting> sets = settingIn(text, SETS_ACTIVE); sets.has_value() && sets->isTrue)
            {
                const std::optional<ScriptedUnit> unit = unitOf(sets->of);

                if (!unit.has_value() || unit->unit->entryTime != MCUnitEntry::Asleep)
                {
                    return false;
                }

                addUnit(deed, {.Act = MCEventAct::Wake}, *unit->unit);
                return true;
            }

            if (text.starts_with(Creates) && text.ends_with(')'))
            {
                const std::optional<ScriptedUnit> unit =
                    unitOf(text.substr(Creates.size(), text.size() - Creates.size() - 1));

                if (!unit.has_value() || unit->unit->entryTime != MCUnitEntry::OutOfPlay)
                {
                    return false;
                }

                if (!time.has_value())
                {
                    addUnit(deed, {.Act = MCEventAct::BringIn, .IsSilent = !unit->isAwake}, *unit->unit);
                    return true;
                }

                // One that comes in at a time is awake then.
                if (!unit->isAwake)
                {
                    return false;
                }

                deed.arrivals.emplace_back(unit->unit, *time);
                return *time > 0 && *time <= MCUnitEntry::Latest && !isBroughtIn(unit->unit->name);
            }

            return false;
        }

        /// <summary>Whether an event brings in the unit <paramref name="name"/>, which then has no time to come in at.</summary>
        bool isBroughtIn(const std::string& name) const
        {
            const auto brings = [&name](const MCMissionEvent& event)
            {
                return std::ranges::any_of(
                    event.Do, [&name](const MCEventAction& act)
                    { return act.Act == MCEventAct::BringIn && std::ranges::contains(act.Units, name); });
            };

            return std::ranges::any_of(_map.events, brings) || std::ranges::any_of(_events, brings);
        }

        /// <summary>
        /// Has the deed do <paramref name="act"/> to the unit, with those before it that it does the same to: one that comes
        /// in asleep isn't with those that are awake.
        /// </summary>
        static void addUnit(Deed& deed, const MCEventAction& act, const MoverObject& unit)
        {
            if (deed.does.empty() || deed.does.back().Act != act.Act || deed.does.back().IsSilent != act.IsSilent ||
                deed.does.back().Units.size() >= MCEventLimit::Things)
            {
                deed.does.push_back(act);
            }

            // The player's lances after the first have the same units that join them, by which of those they fill.
            if (std::vector<std::string>& units = deed.does.back().Units; !std::ranges::contains(units, unit.name))
            {
                units.push_back(unit.name);
            }
        }

        /// <summary>
        /// "if ((gametime > 29) AND (gametime < 40)) then", and in it checks "if (gametime > 33) then" of the units that come
        /// in or wake up after so many seconds; a deed for each. None when it does something else too: it does it in every
        /// pass until the window's end, which is once for these alone.
        /// </summary>
        std::vector<Deed> windowOf(const ScriptStatement& statement) const
        {
            const auto window = partsOf(textAt(statement.first), "if((gametime>?)and(gametime<?))then");
            const std::optional<int32_t> first = window.has_value() ? wholeNumberOf(window->front()) : std::nullopt;
            const std::optional<int32_t> last = window.has_value() ? wholeNumberOf(window->back()) : std::nullopt;

            if (!first.has_value() || !last.has_value())
            {
                return {};
            }

            std::vector<Deed> deeds;
            std::set<const MoverObject*> arrived;
            Point point;
            size_t line = statement.first + 1;

            while (line < statement.last)
            {
                if (setPoint(textAt(line), point))
                {
                    line++;
                    continue;
                }

                const auto after = partsOf(textAt(line), "if(gametime>?)then");
                const std::optional<int32_t> seconds = after.has_value() ? wholeNumberOf(after->front()) : std::nullopt;

                // A pass of the script comes many times a second, so one is sure to be in the second that is left.
                if (!seconds.has_value() || (std::max)(*seconds, *first) >= *last)
                {
                    return {};
                }

                const int32_t time = (std::max)((std::max)(*seconds, *first), 0);
                Deed deed{.when = MCEventCondition{.Ask = MCEventAsk::Time, .Seconds = time}};

                for (line++; line < statement.last && textAt(line) != CHECK_ENDS; line++)
                {
                    if (!setPoint(textAt(line), point) && (!isLeft(line) || !addDoing(textAt(line), point, time, deed)))
                    {
                        return {};
                    }
                }

                const auto isOfUnits = [](const MCEventAction& act)
                { return act.Act == MCEventAct::Wake || act.Act == MCEventAct::BringIn; };

                // One that comes in again was in since the first.
                const auto isNew = [&arrived](const std::pair<MoverObject*, int32_t>& arrival)
                { return arrived.insert(arrival.first).second; };

                if (!std::ranges::all_of(deed.does, isOfUnits) || !std::ranges::all_of(deed.arrivals, isNew) ||
                    !isAlone(deed, statement))
                {
                    return {};
                }

                line++;
                deeds.push_back(std::move(deed));
            }

            return line == statement.last && textAt(line) == CHECK_ENDS ? deeds : std::vector<Deed>();
        }

        /// <summary>
        /// Two checks, one in the other, the first of a flag and the second of what an event can wait for, or the other way
        /// round, and in them what to do and the flag's new value: "if (LOP0) then ... LOP0 = FALSE;". None when it does
        /// something else too.
        /// </summary>
        std::optional<Deed> onceOf(const ScriptStatement& statement) const
        {
            constexpr size_t Checks = 2;

            // As short as one can be: its checks, what it does, the flag, and the checks' ends.
            if (statement.last - statement.first + 1 < Checks + 2 + Checks || textAt(statement.last) != CHECK_ENDS ||
                textAt(statement.last - 1) != CHECK_ENDS)
            {
                return std::nullopt;
            }

            Deed deed;
            Point point;
            std::string after;
            size_t checks = 0;
            bool isDone = false;

            for (size_t line = statement.first; line + 1 < statement.last; line++)
            {
                const std::string& text = textAt(line);

                if (setPoint(text, point))
                {
                    continue;
                }

                if (const std::optional<std::string_view> asked = askedIn(text); asked.has_value())
                {
                    if (++checks > Checks)
                    {
                        return std::nullopt;
                    }

                    if (const std::optional<std::pair<std::string, bool>> flag = flagIn(*asked);
                        flag.has_value() && deed.flag.empty())
                    {
                        std::tie(deed.flag, deed.isFlagTrue) = *flag;
                        after = std::format("{}={}", deed.flag, deed.isFlagTrue ? "false" : "true");
                        continue;
                    }

                    const std::optional<MCEventCondition> when =
                        !deed.when.has_value() ? waitsFor(*asked, point, deed) : std::nullopt;

                    if (!when.has_value())
                    {
                        return std::nullopt;
                    }

                    deed.when = when;
                    continue;
                }

                if (checks < Checks || deed.flag.empty() || !deed.when.has_value())
                {
                    return std::nullopt;
                }

                if (text == after && !isDone)
                {
                    isDone = true;
                }
                else if (!isLeft(line) || !addDoing(text, point, std::nullopt, deed))
                {
                    return std::nullopt;
                }
            }

            return isDone && !deed.does.empty() && isAlone(deed, statement) ? std::optional(std::move(deed))
                                                                            : std::nullopt;
        }

        /// <summary>
        /// The variable that <paramref name="asked"/> asks for alone, "lop0" or "not vehicleactivated[3]", and whether for
        /// it to be true.
        /// </summary>
        std::optional<std::pair<std::string, bool>> flagIn(std::string_view asked) const
        {
            constexpr std::string_view Not = "not ";
            const bool isNot = asked.starts_with(Not);
            asked.remove_prefix(isNot ? Not.size() : 0);
            const bool isFlag = partsOf(asked, "@").has_value() || partsOf(asked, "@[?]").has_value();
            const MCOptionalRef<const ScriptName> name = _script.nameOf(asked.substr(0, asked.find('[')));
            return isFlag && name.has_value() && !name->get().isConstant && name->get().isKept
                       ? std::optional(std::pair(std::string(asked), !isNot))
                       : std::nullopt;
        }

        /// <summary>
        /// The lines that start <paramref name="flag"/> as <paramref name="isTrue"/>, when nothing but those and
        /// <paramref name="statement"/> has to do with it; none when another statement, a function or a unit's script does.
        /// </summary>
        std::optional<std::set<size_t>> startsOfFlag(const std::string& flag, bool isTrue,
                                                     const ScriptStatement& statement) const
        {
            const std::string name = flag.substr(0, flag.find('['));
            const std::string starts = std::format("{}={}", flag, isTrue ? "true" : "false");
            std::set<size_t> started;

            if (_things.unitsWords.contains(name))
            {
                return std::nullopt;
            }

            for (const ScriptStatement* const one : _naming.at(name))
            {
                if (one->first == statement.first)
                {
                    continue;
                }

                if (one->first == one->last && textAt(one->first) == starts && isOfStart(*one))
                {
                    started.insert(one->first);
                }
                else if (hasFlag(*one, flag, name))
                {
                    return std::nullopt;
                }
            }

            // One that nothing starts is false.
            return !isTrue || !started.empty() ? std::optional(std::move(started)) : std::nullopt;
        }

        bool isOfStart(const ScriptStatement& statement) const
        {
            return ScriptOutline::statementWith(_script.start(), statement.first).has_value();
        }

        /// <summary>
        /// Whether <paramref name="statement"/> may mean <paramref name="flag"/>: it, or one of the same list by a number that
        /// isn't written there.
        /// </summary>
        bool hasFlag(const ScriptStatement& statement, const std::string& flag, const std::string& name) const
        {
            if (flag == name)
            {
                return true;
            }

            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const std::vector<std::string> words = scriptWords(textAt(line));

                for (size_t at = 0; at < words.size(); at++)
                {
                    // "name [ 3 ]"
                    if (words[at] == name && (at + 3 >= words.size() || words[at + 1] != "[" || words[at + 3] != "]" ||
                                              !wholeNumberOf(words[at + 2]).has_value() ||
                                              std::format("{}[{}]", name, words[at + 2]) == flag))
                    {
                        return true;
                    }
                }
            }

            return false;
        }

        /// <summary>
        /// Makes the events of <paramref name="deeds"/>, all or none, and takes the statement's lines with those that start
        /// its flag, <paramref name="starts"/>.
        /// </summary>
        void put(const std::vector<Deed>& deeds, const ScriptStatement& statement, const std::set<size_t>& starts)
        {
            std::vector<MCMissionEvent> before = _events;

            for (const Deed& deed : deeds)
            {
                if (!deed.does.empty() && !addEvent(deed))
                {
                    _events = std::move(before);
                    return;
                }
            }

            for (const Deed& deed : deeds)
            {
                for (const auto& [unit, time] : deed.arrivals)
                {
                    unit->entryTime = time;
                }
            }

            for (size_t line = statement.first; line <= statement.last; line++)
            {
                _taken.insert(line);
            }

            _taken.insert(starts.begin(), starts.end());
        }

        /// <summary>Adds an event for <paramref name="deed"/>, or its actions to the one at the same second.</summary>
        bool addEvent(const Deed& deed)
        {
            if (deed.when->Ask == MCEventAsk::Time)
            {
                const auto same =
                    std::ranges::find_if(_events,
                                         [&](const MCMissionEvent& event)
                                         {
                                             return event.When.front() == *deed.when &&
                                                    event.Do.front().Act == deed.does.front().Act &&
                                                    event.Do.size() + deed.does.size() <= MCEventLimit::Actions;
                                         });

                if (same != _events.end())
                {
                    std::pair<size_t, size_t>& place = _placeOf[same->Name];
                    place = {(std::min)(place.first, _statement), (std::max)(place.second, _statement)};

                    for (const MCEventAction& act : deed.does)
                    {
                        std::vector<std::string>& units = same->Do.back().Units;

                        if (act.Act == same->Do.back().Act && act.IsSilent == same->Do.back().IsSilent &&
                            !act.Units.empty() && units.size() + act.Units.size() <= MCEventLimit::Things)
                        {
                            units.insert(units.end(), act.Units.begin(), act.Units.end());
                        }
                        else
                        {
                            same->Do.push_back(act);
                        }
                    }

                    return true;
                }
            }

            if (deed.does.size() > MCEventLimit::Actions || _map.events.size() + _events.size() >= MCEventLimit::Events)
            {
                return false;
            }

            _events.push_back({.Name = nameFor(deed.does.front().Act), .When = {*deed.when}, .Do = deed.does});
            _placeOf[_events.back().Name] = {_statement, _statement};
            return true;
        }

        std::string nameFor(MCEventAct act) const
        {
            const std::string_view kind = act == MCEventAct::Reveal       ? "Look-out"
                                          : act == MCEventAct::Wake       ? "Wake-up"
                                          : act == MCEventAct::TrainSpeed ? "Train"
                                                                          : "Arrival";
            const auto isTaken = [](const std::vector<MCMissionEvent>& events, const std::string& name)
            { return std::ranges::contains(events, name, &MCMissionEvent::Name); };

            for (int32_t number = 1;; number++)
            {
                if (std::string name = std::format("{} {}", kind, number);
                    !isTaken(_map.events, name) && !isTaken(_events, name))
                {
                    return name;
                }
            }
        }

        EditorMap& _map;
        const ScriptOutline& _script;
        const std::set<size_t>& _lines;
        const ScriptedThings& _things;
        std::vector<MCMissionEvent> _events;
        std::set<size_t> _taken;
        /// <summary>The first line of the statement now read, and of the one that each event is for, by its name.</summary>
        size_t _statement = 0;
        std::map<std::string, std::pair<size_t, size_t>> _placeOf;
        /// <summary>The statements that have a word.</summary>
        std::map<std::string, std::vector<const ScriptStatement*>> _naming;
        std::vector<Touch> _touches;
        std::vector<SpeedSet> _speeds;
        /// <summary>The buildings that the script's start lets be captured.</summary>
        std::set<const EditorObject*> _capturable;
    };
}

std::optional<int32_t> unitNumberOf(std::string_view text)
{
    if (const std::optional<int32_t> number = wholeNumberOf(text); number.has_value())
    {
        return number;
    }

    const auto partId = [](const Force& force, std::optional<int32_t> group,
                           const std::string& slot) -> std::optional<int32_t>
    {
        const std::optional<int32_t> place = wholeNumberOf(slot);
        const bool isOne = group.has_value() && *group >= 0 && *group < MCUnitGroups && place.has_value() &&
                           *place >= 0 && *place < MCUnitGroupSize;
        return isOne ? std::optional(MCUnitPartId(force.commander, *group, *place)) : std::nullopt;
    };

    // The commander himself in place of his force.
    if (const auto parts = partsOf(text, "getvehicleid(?,?,?)"); parts.has_value())
    {
        const std::optional<int32_t> commander = wholeNumberOf(parts->front());
        const auto force = std::ranges::find(FORCES, commander.value_or(-1), &Force::commander);
        return force != FORCES.end() ? partId(*force, wholeNumberOf((*parts)[1]), parts->back()) : std::nullopt;
    }

    if (const auto parts = partsOf(text, "getvehicleid(@,?,?)"); parts.has_value())
    {
        const MCOptionalRef<const Force> force = forceNamed(parts->front());
        return force.has_value() ? partId(*force, wholeNumberOf((*parts)[1]), parts->back()) : std::nullopt;
    }

    auto parts = partsOf(text, "vehicleid(@,?,0)");
    int32_t more = 0;

    if (!parts.has_value())
    {
        parts = partsOf(text, "vehicleid(@+?,?,0)");
        more = parts.has_value() ? wholeNumberOf((*parts)[1]).value_or(-1) : 0;
    }

    if (!parts.has_value() || more < 0)
    {
        return std::nullopt;
    }

    const std::string_view group = parts->front();

    for (const Force& force : FORCES)
    {
        if (group.starts_with(force.group))
        {
            const std::optional<int32_t> first = wholeNumberOf(group.substr(force.group.size()));
            return partId(force, first.has_value() ? std::optional(*first + more) : std::nullopt, parts->back());
        }
    }

    return std::nullopt;
}

std::optional<MCEventThing> eventPlaceAt(const EditorMap& map, double x, double y)
{
    // Past any ground's.
    constexpr double Furthest = 1'000'000.0;

    if (!(std::abs(x) <= Furthest) || !(std::abs(y) <= Furthest))
    {
        return std::nullopt;
    }

    const auto wholeX = static_cast<int32_t>(std::lround(x));
    const auto wholeY = static_cast<int32_t>(std::lround(y));
    MCMapCell cell;
    map.worldToCell(wholeX, wholeY, &cell.Col, &cell.Row);

    if (!map.isCellInGrid(cell.Col, cell.Row))
    {
        return std::nullopt;
    }

    int32_t middleX = 0;
    int32_t middleY = 0;
    map.cellToWorld(cell.Col, cell.Row, &middleX, &middleY);
    const MCEventThing thing{.Name = {}, .Cell = cell, .ShiftX = wholeX - middleX, .ShiftY = wholeY - middleY};
    const bool isNear = std::abs(thing.ShiftX) <= MCEventLimit::Shift && std::abs(thing.ShiftY) <= MCEventLimit::Shift;
    return isNear ? std::optional(thing) : std::nullopt;
}

bool isPastEveryCorner(const EditorMap& map, double radius, double x, double y)
{
    // Of the last cell's middle, its own corner is a little further.
    constexpr double Rest = 10.0;
    const int32_t cols = map.maxRow * MAP_CELLS_PER_TILE;
    const int32_t rows = map.maxCol * MAP_CELLS_PER_TILE;
    const std::array<MCMapCell, 4> corners = {
        {{.Col = 0, .Row = 0}, {.Col = cols, .Row = 0}, {.Col = 0, .Row = rows}, {.Col = cols, .Row = rows}}};
    return std::ranges::all_of(corners,
                               [&](const MCMapCell& corner)
                               {
                                   int32_t cornerX = 0;
                                   int32_t cornerY = 0;
                                   map.cellToWorld(corner.Col, corner.Row, &cornerX, &cornerY);
                                   return std::hypot(cornerX - x, cornerY - y) * METERS + Rest < radius;
                               });
}

ScriptAsEvents readScriptEvents(EditorMap& map, const ScriptOutline& script, const std::set<size_t>& lines,
                                const ScriptedThings& things)
{
    return ScriptEventReader(map, script, lines, things).read();
}
