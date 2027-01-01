#include "stdafx.h"
#include "ScriptRules.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <iterator>
#include <numeric>
#include <ranges>
#include <string_view>
#include <utility>

#include "network/MCMapUnits.h"

using namespace ScriptConditions;

namespace
{
    using Kind = ScriptValue::Kind;

    /// <summary>Whether <paramref name="act"/> is the voice for an objective that is decided, or another in its place.</summary>
    bool isVoiceForObjective(const MCEventAction& act)
    {
        constexpr int32_t LastOfThose = 2;
        return act.Act == MCEventAct::Voice && (act.Number <= LastOfThose || act.Number == OTHER_VOICE);
    }

    /// <summary>What ends the reading: something that no event has words for.</summary>
    struct NoWords
    {
        std::string what;
    };

    [[noreturn]] void fail(std::string what)
    {
        throw NoWords{std::move(what)};
    }

    [[noreturn]] void fail(const ScriptValue& value)
    {
        fail(textOf(value));
    }

    /// <summary>A variable of the script's own that has to be kept from pass to pass after all: the reading starts again.</summary>
    struct NeedsKeeping
    {
        std::string name;
    };

    constexpr std::string_view STARTED = "carriedpartstarted";
    constexpr std::string_view REAL = "real";
    /// <summary>The game's own name for "real[3]".</summary>
    constexpr std::string_view POSITION_TYPE = "position";
    constexpr std::string_view UNKNOWN = "?";
    /// <summary>What the reading calls some values: a number that chance gave, how many of the player's units of a type are
    /// lost, how many units the player has, and each of them.</summary>
    constexpr std::string_view DRAW = "draw of";
    /// <summary>A number of chance's that a variable has: whoever asks for it again gets the same.</summary>
    constexpr std::string_view DRAWN_BEFORE = "random before";
    constexpr std::string_view TYPE_LOST = "lost of the type";
    constexpr std::string_view PLAYERS_COUNT = "the player's units";
    constexpr std::string_view ANY_OF_PLAYER = "a unit of the player's";
    /// <summary>What a script calls the side of a building that is no more, "HQAlignment = -2;".</summary>
    constexpr double NO_SIDE = -2.0;
    constexpr double INNER_SPHERE = 1.0;
    constexpr int32_t PERCENT = 100;
    /// <summary>What a timer that notes the time starts at, in seconds, until it is known what is asked of it.</summary>
    constexpr int32_t CLOCK = 100'000;
    constexpr int32_t MOST_TURNS = 500;
    /// <summary>Of all the loops of a script: the longest of 1998's are of a few dozen turns.</summary>
    constexpr int32_t MOST_TURNS_IN_ALL = 20'000;
    /// <summary>What is read of a script, those of its loops in each turn, and how much one check may come to.</summary>
    constexpr int32_t MOST_STEPS = 100'000;
    constexpr size_t MOST_RULES = 1000;
    constexpr size_t MOST_ASKS = 2000;
    /// <summary>What all of its rules do, together.</summary>
    constexpr size_t MOST_ACTS = 10'000;
    /// <summary>
    /// How many rules are looked at for what the checks of one statement are at its start: each that adds to a counter asks
    /// twice what was so before it.
    /// </summary>
    constexpr int32_t MOST_LOOKS = 1'000'000;
    constexpr size_t MOST_VARIABLES = 2000;
    /// <summary>How often a script is read again for one more variable to keep.</summary>
    constexpr size_t MOST_KEPT = 200;
    /// <summary>How many values one is made of, with all that its variables have.</summary>
    constexpr size_t MOST_VALUES = 2000;
    /// <summary>In how many ways "so many of these" can come true: each is a condition.</summary>
    constexpr double MOST_WAYS = 1000.0;
    /// <summary>A loop's numbers are smaller, as the numbers of all things on a map are.</summary>
    constexpr double MOST_NUMBER = 1'000'000.0;
    /// <summary>What an event has for more than any number that a script counts to.</summary>
    constexpr int32_t NO_NUMBER = 9999;
    /// <summary>The most that one number of a script's is compared with another by: each is a condition.</summary>
    constexpr int32_t MOST_COMPARED = 100;

    /// <summary>
    /// The game's functions that only say something: a value with any other in it isn't read, as that does something too,
    /// "made = objectCreate(520);".
    /// </summary>
    constexpr auto SAYING = std::to_array<std::string_view>({"alliedlance",
                                                             "checkobjectivestatus",
                                                             "checktimer",
                                                             "clanstar",
                                                             "distancetoobject",
                                                             "distancetoposition",
                                                             "getobjectdamage",
                                                             "getstrikes",
                                                             "getterrainobjectpartid",
                                                             "gettimeleft",
                                                             "getunitmates",
                                                             "getvehicleid",
                                                             "inarea",
                                                             "inhotspot",
                                                             "isalive",
                                                             "iscaptured",
                                                             "isdead",
                                                             "isdeadorfled",
                                                             "isgateopen",
                                                             "iswithinarea",
                                                             "numalive",
                                                             "numcapturedeadorfled",
                                                             "numdead",
                                                             "numdeadorfled",
                                                             "numinactive",
                                                             "numvehicletype",
                                                             "numwithdrawn",
                                                             "objectcommander",
                                                             "objectside",
                                                             "objecttypeid",
                                                             "objpos",
                                                             "playerlance",
                                                             "random",
                                                             "round",
                                                             "trunc",
                                                             "vehicleid"});

    /// <summary>How many things the game's functions that are read here are given: one given fewer isn't read.</summary>
    constexpr auto GIVEN = std::to_array<std::pair<std::string_view, size_t>>({
        {"addstrikes", 3},
        {"callstrikeex", 7},
        {"checkobjectivestatus", 1},
        {"checktimer", 1},
        {"distancetoobject", 2},
        {"distancetoposition", 2},
        {"getobjectdamage", 1},
        {"getobjectposition", 2},
        {"getstrikes", 2},
        {"getunitmates", 2},
        {"inarea", 4},
        {"inhotspot", 4},
        {"isalive", 1},
        {"iscaptured", 1},
        {"isdead", 1},
        {"isdeadorfled", 1},
        {"isgateopen", 1},
        {"iswithinarea", 3},
        {"lockgateclosed", 1},
        {"lockgateopen", 1},
        {"numalive", 1},
        {"numcapturedeadorfled", 1},
        {"numdead", 1},
        {"numdeadorfled", 1},
        {"numinactive", 1},
        {"numvehicletype", 1},
        {"numwithdrawn", 1},
        {"objectchangesides", 2},
        {"objectcommander", 1},
        {"objectcreate", 1},
        {"objectside", 1},
        {"objecttypeid", 1},
        {"objpos", 1},
        {"playbetty", 1},
        {"playsoundeffect", 1},
        {"random", 1},
        {"releasegatelock", 1},
        {"removemechbay", 1},
        {"removevehiclebay", 1},
        {"round", 1},
        {"setanimation", 3},
        {"setbuildingname", 2},
        {"setcaptureable", 2},
        {"setobjectactive", 2},
        {"setobjectdamage", 2},
        {"setobjectivepos", 3},
        {"setobjectivestatus", 2},
        {"setobjectivetimer", 2},
        {"setpotentialcontact", 2},
        {"setrevealed", 3},
        {"setsalvage", 3},
        {"setsalvagestatus", 2},
        {"settimer", 2},
        {"settrainspeed", 2},
        {"trunc", 1},
    });

    ScriptValue nameOf(std::string word)
    {
        return {.kind = Kind::Name, .word = std::move(word)};
    }

    ScriptValue truth(bool isTrue)
    {
        return nameOf(isTrue ? "true" : "false");
    }

    /// <summary>Whether <paramref name="value"/> is a number that the game's own hold.</summary>
    bool isNumber(const ScriptValue& value)
    {
        constexpr double Most = 2'000'000'000.0;
        return value.kind == Kind::Number && std::abs(value.number) <= Most;
    }

    /// <summary>Whether <paramref name="value"/> is what a function says that is so: TRUE, or 1.</summary>
    bool isYes(const ScriptValue& value)
    {
        return value.isName("true") || (isNumber(value) && value.number == 1.0);
    }

    std::optional<bool> truthOf(const ScriptValue& value)
    {
        return value.isName("true")    ? std::optional(true)
               : value.isName("false") ? std::optional(false)
               : isNumber(value)       ? std::optional(value.number != 0.0)
                                       : std::nullopt;
    }

    /// <summary>Whether <paramref name="value"/> or anything in it is so.</summary>
    template <typename Test> bool anyIn(const ScriptValue& value, const Test& test)
    {
        return test(value) ||
               std::ranges::any_of(value.of, [&test](const ScriptValue& one) { return anyIn(one, test); });
    }

    /// <summary>Does <paramref name="each"/> with every value that <paramref name="steps"/> have, those in them too.</summary>
    template <typename Each> void eachValue(const std::vector<ScriptStep>& steps, const Each& each)
    {
        for (const ScriptStep& step : steps)
        {
            each(step.target);
            each(step.value);
            each(step.last);
            eachValue(step.then, each);
            eachValue(step.otherwise, each);
        }
    }

    /// <summary>A number that a counter can have; any other isn't read.</summary>
    int32_t wholeOf(const ScriptValue& value, double number)
    {
        if (std::trunc(number) != number || std::abs(number) > MOST_NUMBER)
        {
            fail(value);
        }

        return static_cast<int32_t>(number);
    }

    /// <summary>What sets the value of the name or place that a condition or a rule asks, in the start or a pass.</summary>
    struct Rule
    {
        struct Asked
        {
            MCEventCondition ask;
            /// <summary>How many rules came before it was asked.</summary>
            size_t after = 0;
        };

        std::vector<Asked> when;
        std::vector<MCEventAction> does;
        size_t line = 0;
    };

    class RuleReader
    {
    public:
        RuleReader(const std::vector<ScriptFunction>& functions, const ScriptWorld& world,
                   const std::set<std::string>& kept)
            : _world(world), _keptOnes(kept)
        {
            for (const ScriptFunction& function : functions)
            {
                for (const ScriptVariable& variable : function.variables)
                {
                    std::string name = variable.said;
                    std::ranges::transform(name, name.begin(), [](unsigned char letter)
                                           { return static_cast<char>(std::tolower(letter)); });
                    _variables.insert_or_assign(name, variable);
                }
            }
        }

        /// <summary><paramref name="what"/> with the line being read, where that has begun.</summary>
        std::string at(const std::string& what) const
        {
            return _line == 0 ? what : std::format("line {}: {}", _line, what);
        }

        ScriptRules read(const std::vector<ScriptStep>& steps, const std::vector<ScriptStep>& ending)
        {
            if (_variables.size() > MOST_VARIABLES)
            {
                fail("too much");
            }

            checkCalls(steps);
            checkCalls(ending);
            findClocks(steps);
            splitStart(steps);
            clearUnkept();
            findAlignments(steps);

            for (const std::vector<ScriptStep>* const part : {&_startSteps, &_passSteps})
            {
                findSet(*part, part == &_startSteps ? _setInStart : _setInPasses);
            }

            std::set<std::string> assigned;
            findEarly(_passSteps, assigned, _early);
            findPrizes(steps);
            readStart();
            findGiven(_passSteps);
            findLosses(_passSteps);
            readEnding(ending);
            readPasses();

            if (_asksOfPrizes && _hasUnsurePrizes)
            {
                fail("how many are lost of the units that may be captured by then");
            }

            checkDecisions();

            return std::move(_read);
        }

    private:
        /// <summary>
        /// Checks that no objective that is decided gets another end, which an event leaves: but where the player has nobody
        /// left, and the mission is lost.
        /// </summary>
        void checkDecisions() const
        {
            for (const ScriptRule& rule : _read.passes)
            {
                for (const MCEventAction& act : rule.does)
                {
                    const auto isOther = [&act](const MCEventAction& one)
                    { return one.Act == act.Act && one.Number == act.Number && one.IsFirst != act.IsFirst; };
                    const auto decidesOther = [&isOther](const ScriptRule& one)
                    { return std::ranges::any_of(one.does, isOther); };
                    const bool isDecidedOtherwise = std::ranges::any_of(_read.passes, decidesOther) ||
                                                    std::ranges::any_of(_read.start, decidesOther);

                    if (act.Act != MCEventAct::Objective || !isDecidedOtherwise || isOfLost(rule))
                    {
                        continue;
                    }

                    Conditions decided = setWith(isOther);
                    decided.push_back({.Ask = MCEventAsk::Objective, .Number = act.Number, .IsDone = !act.IsFirst});

                    if (!isNever(withKnown(allOf(rule.when), decided)))
                    {
                        fail(std::format("objective {} gets another end", act.Number));
                    }
                }
            }
        }

        /// <summary>Whether <paramref name="rule"/> waits until the player has nobody left, and so has lost the mission.</summary>
        static bool isOfLost(const ScriptRule& rule)
        {
            return std::ranges::any_of(
                rule.when, [](const MCEventCondition& ask)
                { return ask.Ask == MCEventAsk::UnitsLost && ask.Force == MCEventForce::First && ask.Number == 0; });
        }

        /// <summary>
        /// The switches that every rule with an action that <paramref name="is"/> says so of sets too, but one of a mission
        /// that is lost, and that nothing sets back: "Decided = TRUE;" beside the objective's end.
        /// </summary>
        template <typename Is> Conditions setWith(const Is& is) const
        {
            const auto isIn = [](const ScriptRule& rule, const auto& that)
            { return std::ranges::any_of(rule.does, that); };
            Conditions set;

            if (std::ranges::any_of(_read.start, [&](const ScriptRule& rule) { return isIn(rule, is); }))
            {
                return set;
            }

            for (const ScriptRule& rule : _read.passes)
            {
                if (!isIn(rule, is) || isOfLost(rule))
                {
                    continue;
                }

                for (const MCEventAction& act : rule.does)
                {
                    const auto sets = [&act](const MCEventAction& one) { return one == act; };
                    const auto setsBack = [&act](const MCEventAction& one)
                    { return one.Act == act.Act && one.Named == act.Named && one.IsFirst != act.IsFirst; };
                    const auto isWithout = [&](const ScriptRule& one)
                    { return isIn(one, setsBack) || (isIn(one, is) && !isOfLost(one) && !isIn(one, sets)); };

                    if (act.Act == MCEventAct::Switch && std::ranges::none_of(_read.passes, isWithout) &&
                        !_world.unitsSet.contains(lowerOf(act.Named)))
                    {
                        set.push_back({.Ask = MCEventAsk::Switch, .IsDone = act.IsFirst, .Event = act.Named});
                    }
                }
            }

            return set;
        }

        // What is a variable of which kind.

        /// <summary>The first check, "if (NOT CarriedPartStarted) then", is the start.</summary>
        void splitStart(const std::vector<ScriptStep>& steps)
        {
            for (const ScriptStep& step : steps)
            {
                const bool isStart = step.kind == ScriptStep::Kind::Check && step.value.kind == Kind::Not &&
                                     step.value.of.front().isName(STARTED);
                std::vector<ScriptStep>& part = isStart ? _startSteps : _passSteps;

                if (isStart)
                {
                    part.insert(part.end(), step.then.begin(), step.then.end());
                }
                else
                {
                    part.push_back(step);
                }
            }

            std::erase_if(_startSteps, [](const ScriptStep& step) { return step.target.isName(STARTED); });
        }

        /// <summary>
        /// Has each pass start with nothing in the variables that a pass asks for and doesn't keep ("boolean near;", not
        /// "static boolean near;"), as the game does. A list like that isn't read.
        /// </summary>
        void clearUnkept()
        {
            std::set<std::string> assigned;
            std::set<std::string> asked;
            findEarly(_passSteps, assigned, asked);
            std::vector<ScriptStep> clears;

            for (const std::string& name : asked)
            {
                const auto variable = _variables.find(name);

                if (variable == _variables.end() || variable->second.isKept || isGames(name))
                {
                    continue;
                }

                if (variable->second.isList)
                {
                    fail(variable->second.said);
                }

                clears.push_back({.kind = ScriptStep::Kind::Set,
                                  .target = ScriptValue{.kind = Kind::Name, .word = name, .of = {}},
                                  .value = isTruth(name) ? ScriptValue{.kind = Kind::Name, .word = "false", .of = {}}
                                                         : ScriptValue::ofNumber(0.0),
                                  .last = {},
                                  .then = {},
                                  .otherwise = {}});
            }

            _passSteps.insert(_passSteps.begin(), clears.begin(), clears.end());
        }

        /// <summary>Finds the variables that note the time, "started = gametime;".</summary>
        void findClocks(const std::vector<ScriptStep>& steps)
        {
            for (const ScriptStep& step : steps)
            {
                if (step.kind == ScriptStep::Kind::Set && step.target.kind == Kind::Name &&
                    step.value.isName("gametime"))
                {
                    _clocks.insert(step.target.word);
                }

                findClocks(step.then);
                findClocks(step.otherwise);
            }
        }

        bool isClock(const ScriptValue& value) const
        {
            return value.kind == Kind::Name && _clocks.contains(value.word) && isKept(value.word);
        }

        /// <summary>Whether a unit's script gives the variable a value too.</summary>
        bool isUnitsToo(const std::string& name) const
        {
            const auto variable = _variables.find(name);
            return variable != _variables.end() && variable->second.isEveryones && _world.unitsSet.contains(name);
        }

        std::string clockTimer(const std::string& name) const { return std::format("{}, since", saidOf(name)); }

        /// <summary>
        /// Finds the variables that say whose a building was, "HQAlignment": 1998's script does what a capture brings once,
        /// when "objectSide(HQ) &lt;&gt; HQAlignment", and never once it is -2, for one in ruins.
        /// </summary>
        void findAlignments(const std::vector<ScriptStep>& steps)
        {
            const auto take = [this](const ScriptValue& value)
            {
                anyIn(value,
                      [this](const ScriptValue& one)
                      {
                          constexpr std::string_view Called = "alignment";

                          if (one.isTwo("<>") && one.of[0].isCall("objectside") && one.of[1].kind == Kind::Name)
                          {
                              _alignments.insert(one.of[1].word);
                          }

                          if (one.kind == Kind::Name && one.word.ends_with(Called) && _variables.contains(one.word))
                          {
                              _alignments.insert(one.word);
                          }

                          return false;
                      });
            };

            eachValue(steps, take);
        }

        /// <summary>
        /// Finds those of <see cref="_alignments"/> that a pass gives the enemy's side: of a building that was the player's.
        /// </summary>
        void findLosses(const std::vector<ScriptStep>& steps)
        {
            for (const ScriptStep& step : steps)
            {
                if (step.kind == ScriptStep::Kind::Set && step.target.kind == Kind::Name &&
                    _alignments.contains(step.target.word))
                {
                    const ScriptValue value = reduced(step.value);

                    if (isNumber(value) && value.number == -INNER_SPHERE)
                    {
                        _losses.insert(step.target.word);
                    }
                }

                findLosses(step.then);
                findLosses(step.otherwise);
            }
        }

        /// <summary>Finds the units that the script lets be captured, "setCaptureable(getVehicleID(CLAN_FORCE,1,0),TRUE)".</summary>
        void findPrizes(const std::vector<ScriptStep>& steps)
        {
            for (const ScriptStep& step : steps)
            {
                if (step.kind == ScriptStep::Kind::Call && step.target.isCall("setcaptureable") &&
                    step.target.of.size() == 2 && step.target.of[1].isName("true") &&
                    step.target.of.front().kind != Kind::Name)
                {
                    const ScriptValue part = reduced(step.target.of.front());
                    const bool isUnit =
                        isNumber(part) && part.number >= MCFirstUnitPartId && part.number < MCFirstStructurePartId;
                    const std::optional<std::string> unit =
                        isUnit ? _world.unit(static_cast<int32_t>(part.number)) : std::nullopt;

                    if (unit.has_value())
                    {
                        _prizes.emplace(*unit, (static_cast<int32_t>(part.number) - MCFirstUnitPartId) /
                                                   MCUnitPartIdsPerCommander);
                    }
                }

                findPrizes(step.then);
                findPrizes(step.otherwise);
            }
        }

        static void findSet(const std::vector<ScriptStep>& steps, std::set<std::string>& names)
        {
            for (const ScriptStep& step : steps)
            {
                if (step.kind == ScriptStep::Kind::Set || step.kind == ScriptStep::Kind::Count)
                {
                    names.insert(step.target.word);
                }

                if (step.kind == ScriptStep::Kind::Call && step.target.isCall("getobjectposition"))
                {
                    names.insert(step.target.of.back().word);
                }

                // "n = getUnitMates(PLAYER_FORCE, list)" fills the list.
                if (step.value.isCall("getunitmates"))
                {
                    names.insert(step.value.of.back().word);
                }

                findSet(step.then, names);
                findSet(step.otherwise, names);
            }
        }

        /// <summary>
        /// The number that <paramref name="value"/> is before a pass is gone through; none for "turrets[i]" of a loop.
        /// </summary>
        std::optional<double> numberBefore(const ScriptValue& value)
        {
            try
            {
                const ScriptValue whole = reduced(value);
                return isNumber(whole) ? std::optional(whole.number) : std::nullopt;
            }
            catch (const NoWords&)
            {
                return std::nullopt;
            }
        }

        /// <summary>Finds what the script gives to another side, by its number, "objectChangeSides(HQ, NEUTRAL)".</summary>
        void findGiven(const std::vector<ScriptStep>& steps)
        {
            for (const ScriptStep& step : steps)
            {
                if (step.kind == ScriptStep::Kind::Call && step.target.isCall("objectchangesides") &&
                    step.target.of.size() == 2)
                {
                    const std::optional<double> part = numberBefore(step.target.of[0]);

                    if (part.has_value() && numberBefore(step.target.of[1]) != INNER_SPHERE)
                    {
                        _given.insert(*part);
                    }

                    _isGivenAny = _isGivenAny || !part.has_value();
                }

                findGiven(step.then);
                findGiven(step.otherwise);
            }
        }

        /// <summary>
        /// What of a list a script sets or asks, "list[3]", where it says which with a number; all of it, "list", for others.
        /// </summary>
        static std::string partOf(const ScriptValue& place)
        {
            return place.kind == Kind::Place && std::ranges::all_of(place.of, isNumber) ? keyOf(place) : place.word;
        }

        /// <summary>Finds the variables that a pass asks for before it sets them: they keep what they have.</summary>
        static void findEarly(const std::vector<ScriptStep>& steps, std::set<std::string>& assigned,
                              std::set<std::string>& early)
        {
            const auto ask = [&](const ScriptValue& value)
            {
                anyIn(value,
                      [&](const ScriptValue& one)
                      {
                          // "distanceToPosition(520, place)" asks for all of a list, "list[i]" for any of it.
                          const std::string part = partOf(one);
                          const auto next = assigned.lower_bound(one.word + "[");
                          const bool isAnyIn =
                              part == one.word && next != assigned.end() && next->starts_with(one.word + "[");

                          if ((one.kind == Kind::Name || one.kind == Kind::Place) && !assigned.contains(one.word) &&
                              !assigned.contains(part) && !isAnyIn)
                          {
                              early.insert(one.word);
                          }

                          return false;
                      });
            };

            for (const ScriptStep& step : steps)
            {
                ask(step.value);
                ask(step.last);

                // "getObjectPosition(HQ, aPoint)" fills the second.
                const bool isFilled = step.kind == ScriptStep::Kind::Call && step.target.isCall("getobjectposition");
                std::ranges::for_each(step.target.of | std::views::take(isFilled ? 1 : step.target.of.size()), ask);

                if (step.kind == ScriptStep::Kind::Set || step.kind == ScriptStep::Kind::Count)
                {
                    assigned.insert(partOf(step.target));
                }

                if (step.kind == ScriptStep::Kind::Call && step.target.isCall("getobjectposition"))
                {
                    assigned.insert(step.target.of.back().word);
                }

                if (step.then.empty() && step.otherwise.empty())
                {
                    continue;
                }

                std::set<std::string> then = assigned;
                std::set<std::string> otherwise = assigned;
                findEarly(step.then, then, early);
                findEarly(step.otherwise, otherwise, early);

                // A loop may have no turn, but for one with numbers that say so.
                if (step.kind == ScriptStep::Kind::Count && isNumber(step.value) && isNumber(step.last) &&
                    step.value.number <= step.last.number)
                {
                    assigned = std::move(then);
                    continue;
                }

                std::set<std::string> both;
                std::ranges::set_intersection(then, otherwise, std::inserter(both, both.end()));
                assigned = std::move(both);
            }
        }

        bool isGames(const std::string& name) const
        {
            constexpr std::array<std::string_view, 11> Names = {
                "generalalarm",    "generalalarmcounter", "exittimerset", "playerforcedead", "clanforcedead",
                "alliedforcedead", "playgasound",         "playpasound",  "victorylevel",    "gametime",
                "perimeterbreach"};
            return std::ranges::contains(Names, std::string_view(name)) || objectiveDecided(name).has_value();
        }

        /// <summary>The objective of "objective_2_decided", by its number from 0.</summary>
        std::optional<int32_t> objectiveDecided(const std::string& name) const
        {
            constexpr std::string_view First = "objective_";
            constexpr std::string_view Last = "_decided";

            if (!name.starts_with(First) || !name.ends_with(Last))
            {
                return std::nullopt;
            }

            return wholeNumberOf(std::string_view(name).substr(First.size(), name.size() - First.size() - Last.size()));
        }

        /// <summary>Whether a pass goes by what the variable had before: an event keeps it as a switch or a counter.</summary>
        bool isKept(const std::string& name) const
        {
            return !isGames(name) && !_alignments.contains(name) && _setInPasses.contains(name) &&
                   (_early.contains(name) || _keptOnes.contains(name) || _world.unitsWords.contains(name));
        }

        /// <summary>What an event calls the variable: the script's own word for it.</summary>
        std::string saidOf(const std::string& name) const
        {
            const auto variable = _variables.find(name);
            return variable != _variables.end() ? variable->second.said : name;
        }

        bool isTruth(const std::string& name) const
        {
            const auto variable = _variables.find(name);
            return variable == _variables.end() || variable->second.type == "boolean";
        }

        static std::string takenName(const std::string& alignment) { return std::format("{}, taken", alignment); }
        static std::string goneName(const std::string& alignment) { return std::format("{}, gone", alignment); }

        // Values.

        ScriptValue reduced(const ScriptValue& value) const
        {
            switch (value.kind)
            {
                case Kind::Number:
                case Kind::Text:
                    return value;
                case Kind::Name:
                {
                    if (value.word == "true" || value.word == "false" || isGames(value.word))
                    {
                        return value;
                    }

                    return variableNow(value, value.word);
                }
                case Kind::Place:
                {
                    ScriptValue place = value;
                    std::ranges::transform(value.of, place.of.begin(),
                                           [this](const ScriptValue& at) { return reduced(at); });

                    // One of the list of all of the player's units.
                    if (place.of.size() == 1 && place.of.front().isCall(ANY_OF_PLAYER) && value.word == _mates)
                    {
                        return place.of.front();
                    }

                    return variableNow(place, keyOf(place));
                }
                case Kind::Not:
                case Kind::Minus:
                {
                    ScriptValue of = reduced(value.of.front());

                    if (value.kind == Kind::Minus)
                    {
                        return isNumber(of) ? ScriptValue::ofNumber(-of.number, of.isReal)
                                            : ScriptValue{.kind = Kind::Minus, .of = {std::move(of)}};
                    }

                    const std::optional<bool> isTrue = truthOf(of);
                    return isTrue.has_value() ? truth(!*isTrue) : ScriptValue{.kind = Kind::Not, .of = {std::move(of)}};
                }
                case Kind::Call:
                    return called(value);
                case Kind::Two:
                    return two(value.word, reduced(value.of[0]), reduced(value.of[1]));
            }

            return value;
        }

        /// <summary>What <paramref name="place"/> is known by, "list[3]" and "list[2][1]", however the script writes it.</summary>
        static std::string keyOf(const ScriptValue& place)
        {
            std::string key = place.word;

            for (const ScriptValue& at : place.of)
            {
                if (!isNumber(at))
                {
                    fail(place);
                }

                key += std::format("[{}]", at.number);
            }

            return key;
        }

        /// <summary>Whether <paramref name="value"/> is of the mission as it goes on, not a number that stays.</summary>
        static bool isPassing(const ScriptValue& value)
        {
            constexpr std::array<std::string_view, 13> Lasting = {
                "alliedlance",  "clanstar",     "getterrainobjectpartid",
                "getunitmates", "getvehicleid", "numvehicletype",
                "objecttypeid", "objpos",       "playerlance",
                "random",       "round",        "trunc",
                "vehicleid"};
            const bool isSaying = value.kind == Kind::Call &&
                                  std::ranges::contains(SAYING, std::string_view(value.word)) &&
                                  !std::ranges::contains(Lasting, std::string_view(value.word));
            // A unit goes on from where it was.
            const bool isUnits =
                value.isCall(POSITION) && isNumber(value.of.front()) &&
                (value.of.front().number < MCFirstStructurePartId || value.of.front().number >= MCFirstTrainPartId);
            return isSaying || isUnits || value.isName("gametime") || value.isName("generalalarm") ||
                   value.isName("generalalarmcounter");
        }

        /// <summary>What a variable has here: what this pass gave it, what it always has, or itself.</summary>
        ScriptValue variableNow(const ScriptValue& value, const std::string& key) const
        {
            if (const auto now = _now.find(key); now != _now.end())
            {
                if (now->second.word.starts_with(UNKNOWN))
                {
                    if (!_keptOnes.contains(value.word))
                    {
                        throw NeedsKeeping{value.word};
                    }

                    fail(value);
                }

                return now->second;
            }

            // What a unit's script gives it isn't known here.
            if (!_setInPasses.contains(value.word) && !isUnitsToo(value.word))
            {
                if (const auto started = _started.find(key); started != _started.end())
                {
                    // What it saw as the mission began can be another now: "wasStanding = isAlive(HQ)".
                    if (anyIn(started->second, isPassing))
                    {
                        fail(value);
                    }

                    return started->second;
                }

                if (std::optional<ScriptValue> number = _world.constant(value.word); number.has_value())
                {
                    return std::move(*number);
                }
            }

            return value;
        }

        ScriptValue called(const ScriptValue& value) const
        {
            ScriptValue call = value;
            std::ranges::transform(value.of, call.of.begin(), [this](const ScriptValue& one) { return reduced(one); });
            const auto numbers = [&call](size_t count)
            {
                return call.of.size() == count &&
                       std::ranges::all_of(call.of, [](const ScriptValue& one)
                                           { return isNumber(one) && std::abs(one.number) <= MOST_NUMBER; });
            };

            const auto at = [&call](size_t place) { return static_cast<int32_t>(call.of[place].number); };

            if (call.word == "getvehicleid" && numbers(3))
            {
                // By a force's number, or its commander's.
                return ScriptValue::ofNumber(
                    MCUnitPartId(at(0) >= FIRST_FORCE ? at(0) - FIRST_FORCE : at(0), at(1), at(2)));
            }

            // A building by its map block and tile there, the first of them.
            if (call.word == "getterrainobjectpartid" && numbers(2))
            {
                return ScriptValue::ofNumber(MCStructurePartId(at(0), at(1), 0));
            }

            if (call.word == "vehicleid" && numbers(3))
            {
                const std::optional<std::pair<int32_t, int32_t>> group = groupOf(at(0));

                // The last number says whether the first of a group is 0 or 1.
                if (group.has_value())
                {
                    return ScriptValue::ofNumber(
                        MCUnitPartId(group->first, group->second, at(1) - (at(2) != 0 ? 1 : 0)));
                }
            }

            constexpr std::array<std::pair<std::string_view, int32_t>, 3> Groups = {
                {{"playerlance", 1}, {"clanstar", 165}, {"alliedlance", 329}}};

            if (const auto group = std::ranges::find(Groups, call.word, &std::pair<std::string_view, int32_t>::first);
                group != Groups.end() && numbers(1))
            {
                return ScriptValue::ofNumber(group->second + at(0));
            }

            // What chance gave is a whole number.
            if ((call.word == "round" || call.word == "trunc") && call.of.size() == 1 &&
                (call.of.front().isCall(DRAW) || call.of.front().isCall("random")))
            {
                return call.of.front();
            }

            if ((call.word == "round" || call.word == "trunc") && numbers(1))
            {
                return ScriptValue::ofNumber(call.word == "round" ? std::round(call.of[0].number)
                                                                  : std::trunc(call.of[0].number));
            }

            return call;
        }

        static ScriptValue two(const std::string& sign, ScriptValue first, ScriptValue second)
        {
            // "nextsecond >= nextsecond"
            constexpr std::array<std::string_view, 6> Compares = {"==", "<=", ">=", "<>", "<", ">"};
            constexpr ptrdiff_t WhereSame = 3;
            const auto compare = std::ranges::find(Compares, std::string_view(sign));

            if (compare != Compares.end() && !isNumber(first) && first == second &&
                !anyIn(first, [](const ScriptValue& one) { return one.isCall("random"); }))
            {
                return truth(compare - Compares.begin() < WhereSame);
            }

            // "gettimeleft/gettimeleft*300"
            if (sign == "/" && first == second && (first.isName("gettimeleft") || first.isCall("gettimeleft")))
            {
                return ScriptValue::ofNumber(1.0, true);
            }

            if (sign == "and" || sign == "or")
            {
                const std::optional<bool> one = truthOf(first);
                const std::optional<bool> other = truthOf(second);
                const bool settles = sign == "or";

                if ((one.has_value() && *one == settles) || (other.has_value() && *other == settles))
                {
                    return truth(settles);
                }

                if (one.has_value())
                {
                    return second;
                }

                if (other.has_value())
                {
                    return first;
                }
            }

            const std::optional<bool> one = truthOf(first);
            const std::optional<bool> other = truthOf(second);

            if ((sign == "==" || sign == "<>") && !isNumber(first) && !isNumber(second) &&
                (one.has_value() || other.has_value()))
            {
                const bool isSame = sign == "==";

                if (one.has_value() && other.has_value())
                {
                    return truth((*one == *other) == isSame);
                }

                ScriptValue asked = one.has_value() ? std::move(second) : std::move(first);
                const bool isAsIs = (one.has_value() ? *one : *other) == isSame;
                return isAsIs ? asked : ScriptValue{.kind = Kind::Not, .of = {std::move(asked)}};
            }

            if (isNumber(first) && isNumber(second))
            {
                const double a = first.number;
                const double b = second.number;

                if (const std::optional<bool> isSo = sign == "=="   ? std::optional(a == b)
                                                     : sign == "<>" ? std::optional(a != b)
                                                     : sign == "<"  ? std::optional(a < b)
                                                     : sign == ">"  ? std::optional(a > b)
                                                     : sign == "<=" ? std::optional(a <= b)
                                                     : sign == ">=" ? std::optional(a >= b)
                                                                    : std::nullopt;
                    isSo.has_value())
                {
                    return truth(*isSo);
                }

                // Two without a point are divided whole, and a number by none is 0.
                const bool isReal = first.isReal || second.isReal;
                const double part = b == 0.0 ? 0.0 : a / b;
                const double left = b == 0.0 ? 0.0 : std::fmod(a, b);

                if (const std::optional<double> number = sign == "+"                ? std::optional(a + b)
                                                         : sign == "-"              ? std::optional(a - b)
                                                         : sign == "*"              ? std::optional(a * b)
                                                         : sign == "/" && isReal    ? std::optional(part)
                                                         : sign == "/"              ? std::optional(std::trunc(part))
                                                         : sign == "div" && !isReal ? std::optional(std::trunc(part))
                                                         : sign == "mod" && !isReal ? std::optional(left)
                                                                                    : std::nullopt;
                    number.has_value())
                {
                    // The game's have as many digits as a float.
                    return ScriptValue::ofNumber(isReal ? static_cast<double>(static_cast<float>(*number)) : *number,
                                                 isReal);
                }
            }

            return {.kind = Kind::Two, .word = sign, .of = {std::move(first), std::move(second)}};
        }

        // Who and what a number stands for (cconst.abi).

        static constexpr int32_t FIRST_FORCE = 500;
        static constexpr int32_t FORCES = 3;

        /// <summary>The commander and the group of "CLAN_STAR3", 168; none for another number.</summary>
        static std::optional<std::pair<int32_t, int32_t>> groupOf(int32_t number)
        {
            constexpr std::array<int32_t, 3> Firsts = {1, 165, 329};

            for (size_t i = Firsts.size(); i > 0; i--)
            {
                if (const int32_t group = number - Firsts[i - 1]; group >= 0)
                {
                    return group < MCUnitGroups ? std::optional(std::pair(static_cast<int32_t>(i) - 1, group))
                                                : std::nullopt;
                }
            }

            return std::nullopt;
        }

        struct Who
        {
            std::optional<int32_t> force;
            std::vector<std::string> units;
            std::optional<MCEventThing> thing;
            /// <summary>Whether it is one unit by its own number: the game then doesn't count one that withdrew.</summary>
            bool isOne = false;
            /// <summary>Whether it is one that the player brings, or may: who it is, the mission can't say.</summary>
            bool isPlayers = false;

            bool isNobody() const { return !force.has_value() && units.empty() && !thing.has_value() && !isPlayers; }
        };

        /// <summary>Whether <paramref name="value"/> is all of the player's units.</summary>
        static bool isPlayers(const ScriptValue& value) { return isNumber(value) && value.number == FIRST_FORCE; }

        /// <summary>Whether <paramref name="value"/> is a car of one of the map's trains.</summary>
        bool isCar(const ScriptValue& value) const
        {
            return isNumber(value) && value.number >= MCFirstTrainPartId &&
                   _world.trains.contains((static_cast<int32_t>(value.number) - MCFirstTrainPartId) / MCTrainPartIds +
                                          1);
        }

        /// <summary>That so many of <paramref name="cars"/>, of one train, are destroyed; 0 for all.</summary>
        MCEventCondition carsLost(const std::vector<ScriptValue>& cars, int32_t many) const
        {
            MCEventCondition lost{.Ask = MCEventAsk::Destroyed, .Number = many, .Train = trainOf(cars.front())};

            for (const ScriptValue& car : cars)
            {
                if (trainOf(car) != lost.Train)
                {
                    fail(car);
                }

                lost.Cars.push_back((static_cast<int32_t>(car.number) - MCFirstTrainPartId) % MCTrainPartIds + 1);
            }

            return lost;
        }

        Who whoOf(const ScriptValue& value) const
        {
            if (!isNumber(value))
            {
                fail(value);
            }

            const auto number = static_cast<int32_t>(value.number);

            if (number >= FIRST_FORCE && number < FIRST_FORCE + FORCES)
            {
                return {.force = number - FIRST_FORCE};
            }

            if (number >= MCFirstStructurePartId)
            {
                if (isCar(value))
                {
                    fail(value);
                }

                return {.thing = _world.thing(number)};
            }

            Who who;

            if (number >= MCFirstUnitPartId)
            {
                who.isOne = true;

                if (std::optional<std::string> name = _world.unit(number); name.has_value())
                {
                    who.units.push_back(std::move(*name));
                }
                else if (number < MCUnitPartId(0, MCPlayersUnitGroup + 1, 0))
                {
                    who.isPlayers = true;
                }

                return who;
            }

            const std::optional<std::pair<int32_t, int32_t>> group = groupOf(number);

            // The player's lances are the player's own.
            if (!group.has_value() || group->first == 0)
            {
                fail(value);
            }

            for (int32_t slot = 0; slot < MCUnitGroupSize; slot++)
            {
                if (std::optional<std::string> name = _world.unit(MCUnitPartId(group->first, group->second, slot));
                    name.has_value())
                {
                    who.units.push_back(std::move(*name));
                }
            }

            return who;
        }

        // Conditions.

        MCEventCondition conditionOf(const ScriptValue& value) const
        {
            if (const std::optional<bool> isTrue = truthOf(value); isTrue.has_value())
            {
                return *isTrue ? always() : never();
            }

            switch (value.kind)
            {
                case Kind::Not:
                    return notOf(conditionOf(value.of.front()));
                case Kind::Name:
                    return conditionOfName(value);
                case Kind::Place:
                    return conditionOfSwitch(value, keyOf(value));
                case Kind::Call:
                    return conditionOfCall(value);
                case Kind::Two:
                {
                    if (value.word == "and")
                    {
                        return conditionOfAll(value);
                    }

                    if (value.word == "or")
                    {
                        return anyOf({conditionOf(value.of[0]), conditionOf(value.of[1])});
                    }

                    return conditionOfCompare(value);
                }
                default:
                    fail(value);
            }
        }

        MCEventCondition conditionOfName(const ScriptValue& value) const
        {
            if (value.word == "generalalarm")
            {
                return {.Ask = MCEventAsk::Alarm};
            }

            // A mission that is ending has its objectives decided.
            if (value.word == "exittimerset")
            {
                return never();
            }

            constexpr std::array<std::string_view, FORCES> Dead = {"playerforcedead", "clanforcedead",
                                                                   "alliedforcedead"};

            if (const auto force = std::ranges::find(Dead, value.word); force != Dead.end())
            {
                return {.Ask = MCEventAsk::UnitsLost,
                        .Force = static_cast<int32_t>(force - Dead.begin()),
                        .Loss = MCUnitLoss::DestroyedOrWithdrawn};
            }

            if (const std::optional<int32_t> objective = objectiveDecided(value.word); objective.has_value())
            {
                return anyOf({objectiveIs(*objective, true), objectiveIs(*objective, false)});
            }

            return conditionOfSwitch(value, value.word);
        }

        MCEventCondition conditionOfSwitch(const ScriptValue& value, const std::string& key) const
        {
            const std::string& name = value.word;

            if (isGames(name) || (!isKept(name) && !_world.unitsWords.contains(name)) || !isTruth(name))
            {
                fail(value);
            }

            return {.Ask = MCEventAsk::Switch, .Event = saidOf(name) + key.substr(name.size())};
        }

        static MCEventCondition objectiveIs(int32_t objective, bool isDone)
        {
            return {.Ask = MCEventAsk::Objective, .Number = objective + 1, .IsDone = isDone};
        }

        MCEventCondition objectiveStatus(int32_t objective, int32_t status) const
        {
            // INCOMPLETE, SUCCESS and FAILED.
            constexpr int32_t Incomplete = 0;
            constexpr int32_t Success = 1;
            constexpr int32_t Failed = 2;

            if (objective < 0 || static_cast<size_t>(objective) >= _world.objectives.size() || status < Incomplete ||
                status > Failed)
            {
                fail(std::format("objective {}", objective));
            }

            return status == Incomplete
                       ? allOf({notOf(objectiveIs(objective, true)), notOf(objectiveIs(objective, false))})
                       : objectiveIs(objective, status == Success);
        }

        /// <summary>Those that "and" joins in <paramref name="value"/>.</summary>
        static void joined(const ScriptValue& value, std::vector<const ScriptValue*>& all)
        {
            if (value.isTwo("and"))
            {
                joined(value.of[0], all);
                joined(value.of[1], all);
            }
            else
            {
                all.push_back(&value);
            }
        }

        /// <summary>
        /// All of some conditions. What a captured building's side is says no more than its capture does: the player takes
        /// it, and what a capture brings comes once (<see cref="findAlignments"/>).
        /// </summary>
        MCEventCondition conditionOfAll(const ScriptValue& value) const
        {
            std::vector<const ScriptValue*> all;
            joined(value, all);
            const auto has = [&all](const std::string& call, const ScriptValue& of)
            {
                return std::ranges::any_of(all,
                                           [&](const ScriptValue* one)
                                           {
                                               const bool isTold = one->isTwo("==") && isYes(one->of[1]);
                                               const ScriptValue& asked = isTold ? one->of[0] : *one;
                                               return asked.isCall(call) && asked.of.front() == of;
                                           });
            };

            Conditions asks;

            // "(isCaptured(HQ) == 1) AND (objectSide(HQ) <> HQAlignment)", of a building that the enemy takes from the player,
            // and that the script gives back to the enemy each time the player has it again.
            const auto isLoss = [&](const ScriptValue& one)
            {
                return one.isTwo("<>") && one.of[0].isCall("objectside") && one.of[1].kind == Kind::Name &&
                       _losses.contains(one.of[1].word) && has("iscaptured", one.of[0].of.front());
            };

            const auto asksOfLoss = [&](const ScriptValue& one)
            {
                const ScriptValue& asked = one.isTwo("==") && isYes(one.of[1]) ? one.of[0] : one;
                return asked.isCall("iscaptured") &&
                       std::ranges::any_of(all, [&](const ScriptValue* const other)
                                           { return isLoss(*other) && other->of[0].of.front() == asked.of.front(); });
            };

            for (const ScriptValue* const one : all)
            {
                if (asksOfLoss(*one))
                {
                    continue;
                }

                if (isLoss(*one))
                {
                    const std::string& name = one->of[1].word;
                    const Who who = whoOf(one->of[0].of.front());
                    const auto first = _firstSides.find(name);

                    if (!who.thing.has_value() || first == _firstSides.end() || !isNumber(first->second) ||
                        first->second.number != INNER_SPHERE)
                    {
                        fail(*one);
                    }

                    const auto taken = [&](bool isBefore, int32_t by)
                    {
                        return allOf({{.Ask = MCEventAsk::Switch, .IsDone = isBefore, .Event = takenName(name)},
                                      {.Ask = MCEventAsk::Captured, .Things = {*who.thing}, .Force = by}});
                    };

                    asks.push_back({.Ask = MCEventAsk::Switch, .IsDone = false, .Event = goneName(name)});
                    asks.push_back(anyOf({taken(false, MCEventForce::Second), taken(true, MCEventForce::First)}));
                    continue;
                }

                if ((one->isTwo("<>") || one->isTwo("==")) && one->of[0].isCall("objectside") &&
                    has("iscaptured", one->of[0].of.front()))
                {
                    const ScriptValue& side = one->of[1];
                    const bool isNot = one->word == "<>";

                    // A vehicle that is taken stays of the side it was of.
                    if (isUnit(one->of[0].of.front()))
                    {
                        fail(*one);
                    }

                    if (side.kind == Kind::Name && _alignments.contains(side.word) && isNot)
                    {
                        // One in ruins isn't taken, which a few scripts forget.
                        asks.push_back({.Ask = MCEventAsk::Switch, .IsDone = false, .Event = takenName(side.word)});
                        asks.push_back({.Ask = MCEventAsk::Switch, .IsDone = false, .Event = goneName(side.word)});
                        continue;
                    }

                    if (isNumber(side) && (side.number == INNER_SPHERE) != isNot)
                    {
                        // It is the player's as long as nothing else gives it to another.
                        if (_isGivenAny || _given.contains(one->of[0].of.front().number))
                        {
                            fail(*one);
                        }

                        continue;
                    }
                }

                if (one->isTwo("<>") && one->of[0].kind == Kind::Name && _alignments.contains(one->of[0].word) &&
                    isNumber(one->of[1]) && one->of[1].number == NO_SIDE)
                {
                    asks.push_back({.Ask = MCEventAsk::Switch, .IsDone = false, .Event = goneName(one->of[0].word)});
                    continue;
                }

                asks.push_back(conditionOf(*one));
            }

            return allOf(asks);
        }

        /// <summary>
        /// What "sign number" comes to for a whole number of which <paramref name="atLeast"/> says when it is so much or
        /// more.
        /// </summary>
        template <typename AtLeast>
        static MCEventCondition compared(const std::string& sign, double number, const AtLeast& atLeast)
        {
            const auto whole = static_cast<int32_t>(std::floor(number));
            const auto above = static_cast<int32_t>(std::ceil(number));

            if (sign == ">=")
            {
                return atLeast(above);
            }

            if (sign == ">")
            {
                return atLeast(whole + 1);
            }

            if (sign == "<")
            {
                return notOf(atLeast(above));
            }

            if (sign == "<=")
            {
                return notOf(atLeast(whole + 1));
            }

            const MCEventCondition same = whole == above ? allOf({atLeast(whole), notOf(atLeast(whole + 1))}) : never();
            return sign == "==" ? same : notOf(same);
        }

        /// <summary>
        /// The same for time that runs out, which is never less than none: a moment more or less makes no difference, but for
        /// one alone, "== 5.0".
        /// </summary>
        template <typename AtMost> static MCEventCondition comparedLeft(const ScriptValue& value, const AtMost& atMost)
        {
            const std::string& sign = value.word;
            const double number = value.of[1].number;
            const bool isEqual = sign == "==" || sign == "<>";

            if (isEqual ? number != 0.0 : number < 0.0)
            {
                fail(value);
            }

            if (number == 0.0 && (sign == "<" || sign == ">="))
            {
                return sign == "<" ? never() : always();
            }

            // Of a part of a second, the whole ones: a timer of one second has more than half a one left as it starts.
            const MCEventCondition most = atMost(static_cast<int32_t>(std::floor(number)));
            return sign == "<" || sign == "<=" || sign == "==" ? most : notOf(most);
        }

        static std::string turned(const std::string& sign)
        {
            return sign == "<" ? ">" : sign == ">" ? "<" : sign == "<=" ? ">=" : sign == ">=" ? "<=" : sign;
        }

        MCEventCondition conditionOfCompare(const ScriptValue& value) const
        {
            constexpr std::array<std::string_view, 6> Signs = {"==", "<>", "<", "<=", ">", ">="};

            // "a - b" says nothing that is so or not.
            if (!std::ranges::contains(Signs, std::string_view(value.word)) ||
                (isNumber(value.of[0]) && isNumber(value.of[1])))
            {
                fail(value);
            }

            if (isNumber(value.of[0]))
            {
                return conditionOfCompare(
                    {.kind = Kind::Two, .word = turned(value.word), .of = {value.of[1], value.of[0]}});
            }

            const ScriptValue& of = value.of[0];

            if (const std::optional<MCEventCondition> strength = conditionOfStrength(value); strength.has_value())
            {
                return *strength;
            }

            // "NextSecond" is the second after this one, all of it.
            if (isTick(value))
            {
                return always();
            }

            if (const std::optional<MCEventCondition> counts = conditionOfCounts(value); counts.has_value())
            {
                return *counts;
            }

            // "gametime > started + 30" and the like.
            if (!isNumber(value.of[1]))
            {
                fail(value);
            }

            if (const std::optional<MCEventCondition> clock = conditionOfClock(value); clock.has_value())
            {
                return *clock;
            }

            // It is a second more than the time.
            if (of.isName("nextsecond"))
            {
                return conditionOfCompare(
                    {.kind = Kind::Two,
                     .word = value.word,
                     .of = {nameOf("gametime"), ScriptValue::ofNumber(value.of[1].number - 1.0)}});
            }

            if (of.isName("numobjectlistalive"))
            {
                const auto size = static_cast<double>(objectList(value).size());

                if (const auto said = _started.find("objectlistsize"); said->second.number != size)
                {
                    fail(value);
                }

                return conditionOfCompare(
                    {.kind = Kind::Two,
                     .word = turned(value.word),
                     .of = {nameOf("numobjectlistdead"), ScriptValue::ofNumber(size - value.of[1].number)}});
            }

            // "7 - lost < 4", "lost - 2 < 5"
            if (of.isTwo("-") && isNumber(of.of[0]))
            {
                return conditionOfCompare(
                    {.kind = Kind::Two,
                     .word = turned(value.word),
                     .of = {of.of[1], ScriptValue::ofNumber(of.of[0].number - value.of[1].number)}});
            }

            if ((of.isTwo("-") || of.isTwo("+")) && isNumber(of.of[1]))
            {
                const double more = of.word == "-" ? of.of[1].number : -of.of[1].number;
                return conditionOfCompare({.kind = Kind::Two,
                                           .word = value.word,
                                           .of = {of.of[0], ScriptValue::ofNumber(value.of[1].number + more)}});
            }

            const std::string& sign = value.word;
            const double number = value.of[1].number;

            if (of.isName("gametime"))
            {
                // One moment alone, which the clock may well pass over.
                if (sign == "==" || sign == "<>")
                {
                    fail(value);
                }

                return compared(sign == ">"    ? ">="
                                : sign == "<=" ? "<"
                                               : sign,
                                std::round(number),
                                [](int32_t seconds)
                                {
                                    return seconds <= 0 ? always()
                                                        : MCEventCondition{.Ask = MCEventAsk::Time, .Seconds = seconds};
                                });
            }

            if (of.isName("gettimeleft") || of.isCall("gettimeleft"))
            {
                // One without a limit has less than no time left, which is not none.
                if (!_world.hasTimeLimit && (number != 0.0 || (sign != "==" && sign != "<>")))
                {
                    fail(value);
                }

                return comparedLeft(value,
                                    [&](int32_t seconds)
                                    {
                                        return _world.hasTimeLimit
                                                   ? MCEventCondition{.Ask = MCEventAsk::TimeLeft, .Seconds = seconds}
                                                   : never();
                                    });
            }

            if (of.isName("generalalarmcounter"))
            {
                // It is -1 until the second after the alarm goes off, which an event only knows as gone off.
                if (number < 0.0 || (number == 0.0 && (sign == "<" || sign == ">=")))
                {
                    fail(value);
                }

                return compared(sign, number,
                                [](int32_t seconds)
                                {
                                    return seconds < 0 ? always()
                                                       : MCEventCondition{.Ask = MCEventAsk::Alarm, .Seconds = seconds};
                                });
            }

            if (of.isName("numobjectlistdead") || of.isName("numobjectlistcaptured"))
            {
                const std::vector<MCEventThing> list = objectList(value);
                const bool isDead = of.isName("numobjectlistdead");
                return compared(sign, number,
                                [&](int32_t many)
                                {
                                    if (many <= 0 || static_cast<size_t>(many) > list.size())
                                    {
                                        return many <= 0 ? always() : never();
                                    }

                                    if (isDead)
                                    {
                                        const bool isAll = static_cast<size_t>(many) == list.size();
                                        return MCEventCondition{
                                            .Ask = MCEventAsk::Destroyed, .Things = list, .Number = isAll ? 0 : many};
                                    }

                                    Conditions taken;
                                    std::ranges::transform(
                                        list, std::back_inserter(taken), [](const MCEventThing& one)
                                        { return MCEventCondition{.Ask = MCEventAsk::Captured, .Things = {one}}; });
                                    return someOf(taken, many);
                                });
            }

            if (of.isName("victorylevel"))
            {
                return compared(sign, number, [this](int32_t many) { return objectivesWon(many); });
            }

            if (of.kind == Kind::Name && _alignments.contains(of.word) && number == NO_SIDE &&
                (sign == "<>" || sign == "=="))
            {
                return {.Ask = MCEventAsk::Switch, .IsDone = sign == "==", .Event = goneName(of.word)};
            }

            // The player has it, and it stands: one that was the player's from the start, for as long as nobody took it.
            if (of.kind == Kind::Name && _alignments.contains(of.word) && number == INNER_SPHERE &&
                (sign == "<>" || sign == "=="))
            {
                const auto first = _firstSides.find(of.word);
                const bool isSaid = first == _firstSides.end() || isNumber(first->second);
                const bool isFirstPlayers =
                    isSaid && first != _firstSides.end() && first->second.number == INNER_SPHERE;

                // One that a pass gives to the enemy may be the enemy's from the start, and one that is the player's from
                // the start, which no pass gives to the enemy, has no switch that says so. "objectSide(HQ)" may be either.
                if (!isSaid || _losses.contains(of.word) != isFirstPlayers)
                {
                    fail(value);
                }

                const MCEventCondition held = allOf(
                    {{.Ask = MCEventAsk::Switch, .IsDone = !_losses.contains(of.word), .Event = takenName(of.word)},
                     {.Ask = MCEventAsk::Switch, .IsDone = false, .Event = goneName(of.word)}});
                return sign == "==" ? held : notOf(held);
            }

            if ((of.kind == Kind::Name || of.kind == Kind::Place) && !isGames(of.word))
            {
                if (!isKept(of.word) && !_world.unitsWords.contains(of.word))
                {
                    fail(value);
                }

                const std::string name = saidOf(of.word) + keyOf(of).substr(of.word.size());

                if (std::floor(number) != number)
                {
                    fail(value);
                }

                if (sign == "==" || sign == "<>")
                {
                    MCEventCondition same = {.Ask = MCEventAsk::Counter,
                                             .Number = static_cast<int32_t>(number),
                                             .Compare = MCEventCompare::Exactly,
                                             .Event = name};
                    return sign == "==" ? same : notOf(same);
                }

                return compared(
                    sign, number, [&name](int32_t many)
                    { return MCEventCondition{.Ask = MCEventAsk::Counter, .Number = many, .Event = name}; });
            }

            if (of.kind == Kind::Call)
            {
                return conditionOfCallCompare(value, of, sign, number);
            }

            fail(value);
        }

        /// <summary>
        /// "nextsecond == gametime + 1": whether the script's clock has just gone on by a second (ScriptCarry.cpp).
        /// </summary>
        static bool isTick(const ScriptValue& value)
        {
            return value.isTwo("==") && value.of[0].isName("nextsecond") && value.of[1].isTwo("+") &&
                   value.of[1].of[0].isName("gametime") && isNumber(value.of[1].of[1]) &&
                   value.of[1].of[1].number == 1.0;
        }

        /// <summary>
        /// What is asked of a variable that notes the time: whether it does, "started &lt;&gt; -1.0", or for how long,
        /// "gametime - started &gt; 45.0"; none for another comparison. A timer that starts with it counts down from
        /// <see cref="CLOCK"/>, which is cut to the longest that anything asks for (<see cref="shortenClocks"/>).
        /// </summary>
        std::optional<MCEventCondition> conditionOfClock(const ScriptValue& value) const
        {
            const ScriptValue& of = value.of[0];
            const double number = value.of[1].number;
            const auto isOn = [this](const ScriptValue& clock, bool is)
            { return MCEventCondition{.Ask = MCEventAsk::Switch, .IsDone = is, .Event = saidOf(clock.word)}; };

            if (isClock(of))
            {
                const bool isUnset = value.word == "==" && number < 0.0;
                const bool isSet = (value.word == "<>" || value.word == ">") && number < 0.0;

                if (!isUnset && !isSet)
                {
                    fail(value);
                }

                return isOn(of, isSet);
            }

            if (!of.isTwo("-") || !of.of[0].isName("gametime") || !isClock(of.of[1]))
            {
                return std::nullopt;
            }

            const std::string timer = clockTimer(of.of[1].word);
            const auto seconds = static_cast<int32_t>(std::lround(number));
            const MCEventCondition passed{.Ask = MCEventAsk::Timer, .Seconds = CLOCK - seconds, .Event = timer};
            const bool isMore = value.word == ">" || value.word == ">=";

            if (seconds < 0 || seconds >= CLOCK || (!isMore && value.word != "<" && value.word != "<="))
            {
                fail(value);
            }

            return allOf({isOn(of.of[1], true), isMore ? passed : notOf(passed)});
        }

        /// <summary>A value without the number that is added to it or taken from it, and that number.</summary>
        static std::pair<ScriptValue, double> withoutNumber(const ScriptValue& value)
        {
            const bool isTaken = value.isTwo("-");
            return (isTaken || value.isTwo("+")) && isNumber(value.of[1])
                       ? std::pair(value.of[0], isTaken ? -value.of[1].number : value.of[1].number)
                       : std::pair(value, 0.0);
        }

        /// <summary>The most that a counter of units, or a variable that only ever loses, can have; none for others.</summary>
        std::optional<int32_t> mostOf(const ScriptValue& value) const
        {
            constexpr std::array<std::string_view, 5> Counts = {"numalive", "numdead", "numdeadorfled", "numwithdrawn",
                                                                "iscaptured"};
            // Three lances.
            constexpr int32_t PlayersOwn = 12;

            if (value.kind == Kind::Call && std::ranges::contains(Counts, std::string_view(value.word)))
            {
                const Who who = whoOf(value.of.front());

                if (who.thing.has_value() || who.isPlayers)
                {
                    return 1;
                }

                return !who.force.has_value() ? static_cast<int32_t>(who.units.size())
                                              : _world.strength[static_cast<size_t>(*who.force)] +
                                                    (who.force == MCEventForce::First ? PlayersOwn : 0);
            }

            if (value.kind != Kind::Name || isGames(value.word) || !isKept(value.word) || isTruth(value.word))
            {
                return std::nullopt;
            }

            const auto first = _started.find(value.word);
            double most = first != _started.end() && isNumber(first->second) ? first->second.number : 0.0;
            bool isKnown = true;
            const auto look = [&](const auto& self, const std::vector<ScriptStep>& steps) -> void
            {
                for (const ScriptStep& step : steps)
                {
                    if (step.kind == ScriptStep::Kind::Set && step.target == value)
                    {
                        const auto [of, more] = withoutNumber(step.value);
                        isKnown = isKnown && (isNumber(step.value) || (of == value && more <= 0.0));
                        most = isNumber(step.value) ? (std::max)(most, step.value.number) : most;
                    }

                    self(self, step.then);
                    self(self, step.otherwise);
                }
            };

            look(look, _passSteps);
            return isKnown ? std::optional(static_cast<int32_t>(most)) : std::nullopt;
        }

        /// <summary>
        /// Whether a counter never has less than none: it starts with no less, and what a check takes from it, that does once.
        /// A count of units never has.
        /// </summary>
        bool isNeverLess(const ScriptValue& value) const
        {
            if (value.kind != Kind::Name)
            {
                return true;
            }

            const auto first = _started.find(value.word);
            double least = first != _started.end() && isNumber(first->second) ? first->second.number : 0.0;
            double taken = 0.0;
            bool isKnown = true;
            const auto look = [&](const auto& self, const std::vector<ScriptStep>& steps, bool isOnce) -> void
            {
                for (const ScriptStep& step : steps)
                {
                    if (step.kind == ScriptStep::Kind::Set && step.target == value)
                    {
                        const auto [of, more] = withoutNumber(step.value);
                        isKnown = isKnown && (isNumber(step.value) || (of == value && (more >= 0.0 || isOnce)));
                        least = isNumber(step.value) ? (std::min)(least, step.value.number) : least;
                        taken += !isNumber(step.value) && more < 0.0 ? -more : 0.0;
                    }

                    const bool isCheck = step.kind == ScriptStep::Kind::Check;
                    self(self, step.then, isCheck && (isOnce || isDoneOnce(step)));
                    self(self, step.otherwise, isCheck && isOnce);
                }
            };

            look(look, _passSteps, false);
            return isKnown && least - taken >= 0.0;
        }

        /// <summary>
        /// Whether <paramref name="check"/> has its end: "if (not done) then ... done = TRUE;", also where that is in the check
        /// within it that does the rest.
        /// </summary>
        bool isDoneOnce(const ScriptStep& check) const
        {
            std::vector<const ScriptValue*> asks;
            joined(check.value, asks);
            const std::vector<ScriptStep>& inner = check.then.size() == 1 &&
                                                           check.then.front().kind == ScriptStep::Kind::Check &&
                                                           check.then.front().otherwise.empty()
                                                       ? check.then.front().then
                                                       : check.then;
            return std::ranges::any_of(asks,
                                       [&](const ScriptValue* ask)
                                       {
                                           const auto endsIt = [ask](const ScriptStep& step)
                                           {
                                               return step.kind == ScriptStep::Kind::Set && step.value.isName("true") &&
                                                      step.target == ask->of.front();
                                           };

                                           return ask->kind == Kind::Not && ask->of.front().kind == Kind::Name &&
                                                  isOnlyEverSet(_passSteps, ask->of.front()) &&
                                                  std::ranges::any_of(inner, endsIt);
                                       });
        }

        /// <summary>Whether all that <paramref name="steps"/> give the switch <paramref name="name"/> is TRUE.</summary>
        static bool isOnlyEverSet(const std::vector<ScriptStep>& steps, const ScriptValue& name)
        {
            return std::ranges::all_of(steps,
                                       [&name](const ScriptStep& step)
                                       {
                                           const bool isGiven =
                                               step.kind == ScriptStep::Kind::Set && step.target.word == name.word;
                                           return (!isGiven || step.value.isName("true")) &&
                                                  isOnlyEverSet(step.then, name) && isOnlyEverSet(step.otherwise, name);
                                       });
        }

        /// <summary>The units of <paramref name="force"/> that aren't in <paramref name="group"/>.</summary>
        Who restOf(int32_t force, const Who& group) const
        {
            Who rest;

            for (int32_t i = 0; i < MCUnitGroups * MCUnitGroupSize; i++)
            {
                if (std::optional<std::string> name =
                        _world.unit(MCUnitPartId(force, i / MCUnitGroupSize, i % MCUnitGroupSize));
                    name.has_value() && !std::ranges::contains(group.units, *name))
                {
                    rest.units.push_back(std::move(*name));
                }
            }

            return rest;
        }

        /// <summary>
        /// "strikes &gt; towers + 2", "numAlive(clan_force) - 2 &lt; numAlive(player_force)": one number that the game counts
        /// against another, for each that the smaller can be; none for another comparison.
        /// </summary>
        std::optional<MCEventCondition> conditionOfCounts(const ScriptValue& value) const
        {
            const auto [first, less] = withoutNumber(value.of[0]);
            const auto [second, more] = withoutNumber(value.of[1]);
            const auto isCount = [this](const ScriptValue& one)
            {
                return (one.kind == Kind::Call && one.word.starts_with("num")) ||
                       (one.kind == Kind::Name && !isGames(one.word) && isKept(one.word) && !isTruth(one.word) &&
                        !isClock(one));
            };

            if (!isCount(first) || !isCount(second))
            {
                return std::nullopt;
            }

            const double apart = more - less;

            if (std::trunc(apart) != apart || std::abs(apart) > MOST_COMPARED)
            {
                fail(value);
            }

            const auto by = static_cast<int32_t>(apart);

            // Of a force without one of its groups, the rest.
            if (first.isCall("numalive") && second.isCall("numalive"))
            {
                const Who all = whoOf(first.of.front());
                const Who some = whoOf(second.of.front());
                const std::optional<std::pair<int32_t, int32_t>> group =
                    groupOf(static_cast<int32_t>(second.of.front().number));

                if (all.force.has_value() && all.force != MCEventForce::First && group.has_value() &&
                    group->first == all.force)
                {
                    const Who rest = restOf(*all.force, some);
                    return compared(value.word, by, [&](int32_t many) { return alive(rest, many); });
                }
            }

            const std::string& sign = value.word;

            if (sign == ">" || sign == ">=")
            {
                return fewer(value, second, first, sign == ">" ? -by : 1 - by);
            }

            if (sign == "<" || sign == "<=")
            {
                return fewer(value, first, second, sign == "<" ? by : by + 1);
            }

            const MCEventCondition same =
                allOf({notOf(fewer(value, first, second, by)), fewer(value, first, second, by + 1)});
            return sign == "==" ? same : notOf(same);
        }

        /// <summary>That <paramref name="less"/> is less than <paramref name="more"/> and <paramref name="by"/>.</summary>
        MCEventCondition fewer(const ScriptValue& value, const ScriptValue& less, const ScriptValue& more,
                               int32_t by) const
        {
            const std::optional<int32_t> mostLess = mostOf(less);
            const std::optional<int32_t> mostMore = mostOf(more);
            constexpr int32_t None = MOST_COMPARED + 1;
            const int32_t last =
                (std::min)({None, mostMore.value_or(None), mostLess.has_value() ? *mostLess - by + 1 : None});

            if (last >= None || !isNeverLess(less) || !isNeverLess(more))
            {
                fail(value);
            }

            const auto atLeast = [this](const ScriptValue& count, int32_t many)
            {
                return many <= 0 ? always()
                                 : conditionOfCompare(
                                       {.kind = Kind::Two, .word = ">=", .of = {count, ScriptValue::ofNumber(many)}});
            };

            Conditions ways;

            // At none, all of it may be so already.
            for (int32_t many = 0; many <= (std::max)(last, 0); many++)
            {
                ways.push_back(allOf({atLeast(more, many), notOf(atLeast(less, many + by))}));
            }

            return anyOf(ways);
        }

        /// <summary>
        /// "numAlive(clan_force) &lt;= numInactive(clan_force)": none of them is awake; none for another comparison.
        /// </summary>
        std::optional<MCEventCondition> conditionOfStrength(const ScriptValue& value) const
        {
            const ScriptValue& first = value.of[0];
            const ScriptValue& second = value.of[1];

            if (first.isCall("numalive") && second.isCall("numinactive") && first.of == second.of &&
                (value.word == "<=" || value.word == "=="))
            {
                const Who who = whoOf(first.of.front());

                // One by its own number is never counted as asleep.
                if (who.isOne || who.thing.has_value())
                {
                    return notOf(alive(who, 1));
                }

                return who.isNobody()
                           ? always()
                           : MCEventCondition{
                                 .Ask = MCEventAsk::UnitsLeft, .Force = who.force, .Units = who.units, .IsAwake = true};
            }

            return std::nullopt;
        }

        /// <summary>That <paramref name="who"/> has so many units or more that are neither destroyed nor gone.</summary>
        MCEventCondition alive(const Who& who, int32_t many) const
        {
            if (many <= 0)
            {
                return always();
            }

            // One that withdrew counts by its own number.
            if (who.isOne || who.thing.has_value())
            {
                return many > 1 || who.isNobody() ? never() : notOf(countLost(who, MCUnitLoss::Destroyed, 1));
            }

            const int32_t all = who.force.has_value() ? _world.strength[static_cast<size_t>(*who.force)]
                                                      : static_cast<int32_t>(who.units.size());
            const bool isPlayers = who.force == MCEventForce::First;

            // Those of the player are what they bring; those yet to come in are alive to the script.
            if (isPlayers && _world.hasArrivals[static_cast<size_t>(MCEventForce::First)])
            {
                fail("how many of the player's units are alive while some have yet to come in");
            }

            if (isPlayers || (who.force.has_value() && !_world.hasArrivals[static_cast<size_t>(*who.force)]))
            {
                return notOf(
                    {.Ask = MCEventAsk::UnitsLeft, .Force = who.force, .Units = who.units, .Number = many - 1});
            }

            return many > all ? never() : notOf(countLost(who, MCUnitLoss::DestroyedOrWithdrawn, all - many + 1));
        }

        /// <summary>The units of a type that the mission gives the player, as "NumVehicleType" counts them.</summary>
        Who joiningOf(const ScriptValue& type) const
        {
            Who who;

            if (!isNumber(type))
            {
                fail(type);
            }

            for (const int32_t number : _world.joining(static_cast<int32_t>(type.number)))
            {
                if (std::optional<std::string> name = _world.unit(number); name.has_value())
                {
                    who.units.push_back(std::move(*name));
                }
            }

            return who;
        }

        /// <summary>The buildings that the script keeps in its "ObjectList".</summary>
        std::vector<MCEventThing> objectList(const ScriptValue& why) const
        {
            const auto size = _started.find("objectlistsize");
            std::vector<MCEventThing> list;

            if (size == _started.end() || !isNumber(size->second) || size->second.number > MCEventLimit::Things)
            {
                fail(why);
            }

            for (int32_t i = 0; i < static_cast<int32_t>(size->second.number); i++)
            {
                const auto one = _started.find(std::format("objectlist[{}]", i));

                if (one == _started.end())
                {
                    fail(why);
                }

                if (std::optional<MCEventThing> thing = whoOf(one->second).thing; thing.has_value())
                {
                    list.push_back(std::move(*thing));
                }
            }

            return list;
        }

        /// <summary>That so many of the objectives that count are won.</summary>
        MCEventCondition objectivesWon(int32_t many) const
        {
            Conditions won;

            for (size_t i = 0; i < _world.objectives.size(); i++)
            {
                if (_world.objectives[i].counts)
                {
                    won.push_back(objectiveIs(static_cast<int32_t>(i), true));
                }
            }

            return someOf(won, many);
        }

        /// <summary>That <paramref name="many"/> of <paramref name="asks"/> are so.</summary>
        static MCEventCondition someOf(const Conditions& asks, int32_t many)
        {
            const auto count = static_cast<int32_t>(asks.size());
            double ways = 1.0;

            for (int32_t i = 1; i <= (std::min)(many, count - many); i++)
            {
                ways = ways * (count - i + 1) / i;
            }

            if (ways > MOST_WAYS)
            {
                fail(std::format("{} of {}", many, count));
            }

            return someOf(asks, 0, many);
        }

        /// <summary>That <paramref name="many"/> of <paramref name="asks"/> from <paramref name="first"/> on are so.</summary>
        static MCEventCondition someOf(const Conditions& asks, size_t first, int32_t many)
        {
            if (many <= 0)
            {
                return always();
            }

            if (static_cast<size_t>(many) > asks.size() - first)
            {
                return never();
            }

            if (static_cast<size_t>(many) == asks.size() - first)
            {
                return allOf(Conditions(asks.begin() + static_cast<std::ptrdiff_t>(first), asks.end()));
            }

            return anyOf({allOf({asks[first], someOf(asks, first + 1, many - 1)}), someOf(asks, first + 1, many)});
        }

        /// <summary>So many of a force's or some units lost, or a building destroyed.</summary>
        static MCEventCondition lostOf(const Who& who, MCUnitLoss loss, int32_t number)
        {
            if (who.thing.has_value())
            {
                return {.Ask = MCEventAsk::Destroyed, .Things = {*who.thing}};
            }

            return {
                .Ask = MCEventAsk::UnitsLost, .Force = who.force, .Units = who.units, .Number = number, .Loss = loss};
        }

        /// <summary>
        /// Those of <paramref name="who"/> lost, <paramref name="many"/> or more, as the game counts them: of nobody, none.
        /// </summary>
        static MCEventCondition countLost(const Who& who, MCUnitLoss loss, int32_t many)
        {
            if (many <= 0)
            {
                return always();
            }

            // One by its own number is never counted as withdrawn, and a building only as destroyed.
            if ((who.isOne || who.thing.has_value()) && loss != MCUnitLoss::Captured)
            {
                return many > 1 || loss == MCUnitLoss::Withdrawn || who.isNobody() ? never()
                       : who.isPlayers ? throw NoWords{"how many are lost of a unit that the player brings"}
                                       : lostOf(who, MCUnitLoss::Destroyed, 0);
            }

            if (who.isNobody() || (!who.force.has_value() && std::ssize(who.units) < many))
            {
                return never();
            }

            return lostOf(who, loss, who.units.size() > 1 || who.force.has_value() ? many : 0);
        }

        MCEventCondition conditionOfCallCompare(const ScriptValue& value, const ScriptValue& call,
                                                const std::string& sign, double number) const
        {
            const std::string& name = call.word;

            if (name == "checkobjectivestatus")
            {
                if (!isNumber(call.of.front()) || (sign != "==" && sign != "<>"))
                {
                    fail(value);
                }

                const MCEventCondition is =
                    objectiveStatus(static_cast<int32_t>(call.of.front().number), static_cast<int32_t>(number));
                return sign == "==" ? is : notOf(is);
            }

            if (name == "checktimer")
            {
                const std::string timer = timerName(call.of.front());
                return comparedLeft(
                    value, [&timer](int32_t seconds)
                    { return MCEventCondition{.Ask = MCEventAsk::Timer, .Seconds = seconds, .Event = timer}; });
            }

            if (name == "random")
            {
                const double of = isNumber(call.of.front()) ? call.of.front().number : 0.0;

                if (of <= 0.0)
                {
                    fail(value);
                }

                const auto chanceOf = [&](double ways)
                {
                    const auto percent = static_cast<int32_t>(std::lround(ways / of * PERCENT));

                    // Next to never, and all but always.
                    if ((percent == 0 && ways > 0.0) || (percent == PERCENT && ways < of))
                    {
                        fail(value);
                    }

                    return percent <= 0         ? never()
                           : percent >= PERCENT ? always()
                                                : MCEventCondition{.Ask = MCEventAsk::Chance, .Number = percent};
                };

                // One of its numbers is a chance of its own, not two that are drawn apart.
                if (sign == "==" || sign == "<>")
                {
                    const bool isOne = std::trunc(number) == number && number >= 0.0 && number < of;
                    const MCEventCondition is = chanceOf(isOne ? 1.0 : 0.0);
                    return sign == "==" ? is : notOf(is);
                }

                return compared(sign, number, [&](int32_t atLeast) { return chanceOf(of - atLeast); });
            }

            if (name == "iscaptured")
            {
                const Who who = whoOf(call.of.front());
                return compared(sign, number,
                                [&who](int32_t many)
                                {
                                    if (!who.thing.has_value())
                                    {
                                        return countLost(who, MCUnitLoss::Captured, many);
                                    }

                                    return many <= 0 ? always()
                                           : many > 1
                                               ? never()
                                               : MCEventCondition{.Ask = MCEventAsk::Captured, .Things = {*who.thing}};
                                });
            }

            if (name == "getobjectdamage")
            {
                const Who who = whoOf(call.of.front());

                // The game doesn't say a gate's as that of others.
                if (who.thing.has_value() && _world.isGate(static_cast<int32_t>(call.of.front().number)))
                {
                    fail(value);
                }

                // The game says none of a unit, whatever it has.
                if (!who.thing.has_value() && !who.isNobody())
                {
                    return conditionOf(two(sign, ScriptValue::ofNumber(0.0), ScriptValue::ofNumber(number)));
                }

                return compared(sign, number,
                                [&who](int32_t many)
                                {
                                    if (many <= 0)
                                    {
                                        return always();
                                    }

                                    if (!who.thing.has_value() || many > PERCENT)
                                    {
                                        return never();
                                    }

                                    return many == PERCENT ? lostOf(who, MCUnitLoss::Destroyed, 0)
                                                           : MCEventCondition{.Ask = MCEventAsk::Damaged,
                                                                              .Things = {*who.thing},
                                                                              .Number = many};
                                });
            }

            constexpr std::array<std::pair<std::string_view, MCUnitLoss>, 3> Losses = {
                {{"numdead", MCUnitLoss::Destroyed},
                 {"numdeadorfled", MCUnitLoss::DestroyedOrWithdrawn},
                 {"numwithdrawn", MCUnitLoss::Withdrawn}}};

            if (const auto loss = std::ranges::find(Losses, name, &std::pair<std::string_view, MCUnitLoss>::first);
                loss != Losses.end())
            {
                const Who who = whoOf(call.of.front());
                return compared(sign, number, [&](int32_t many) { return countLost(who, loss->second, many); });
            }

            if (name == "numalive")
            {
                const Who who = whoOf(call.of.front());
                return compared(sign, number, [&](int32_t many) { return alive(who, many); });
            }

            // Of those that could be captured at some time, each by its own number.
            if (name == "numcapturedeadorfled")
            {
                _asksOfPrizes = true;

                Who who = whoOf(call.of.front());
                const std::optional<int32_t> force = std::exchange(who.force, std::nullopt);

                if (force.has_value())
                {
                    who.units.clear();
                    std::ranges::transform(_prizes, std::back_inserter(who.units),
                                           &std::pair<const std::string, int32_t>::first);
                }

                std::erase_if(who.units,
                              [&](const std::string& unit)
                              {
                                  const auto prize = _prizes.find(unit);
                                  return prize == _prizes.end() || (force.has_value() && prize->second != *force);
                              });

                return compared(sign, number,
                                [&](int32_t many) { return countLost(who, MCUnitLoss::Destroyed, many); });
            }

            // "x = NumVehicleType(APC_TYPE, PLAYER_FORCE, y)"
            if (name == TYPE_LOST)
            {
                const Who who = joiningOf(call.of.front());
                return compared(sign, number,
                                [&](int32_t many) { return countLost(who, MCUnitLoss::Destroyed, many); });
            }

            if (name == DRAW)
            {
                return conditionOfDraw(call, sign, number);
            }

            if (name == POSITION)
            {
                return conditionOfTrain(value, call, sign, number);
            }

            // A player's strikes are given as long as there is room, which the event looks at: nothing else goes by it
            // (check).
            constexpr double MostStrikes = 5.0;

            if (name == "getstrikes" && sign == "<" && number == MostStrikes)
            {
                return always();
            }

            if (name == "distancetoposition" || name == "distancetoobject")
            {
                return conditionOfDistance(value, call, sign, number);
            }

            // What isn't there is on no side.
            if (name == "objectside" && whoOf(call.of.front()).isNobody() && (sign == "==" || sign == "<>"))
            {
                return (number == 0.0) == (sign == "==") ? always() : never();
            }

            fail(value);
        }

        /// <summary>
        /// How far a unit, a group or a side is from something. It is -1, less than any, where one of the two isn't there, and
        /// more than any from a side or a group of which nobody is awake.
        /// </summary>
        MCEventCondition conditionOfDistance(const ScriptValue& value, const ScriptValue& call, const std::string& sign,
                                             double number) const
        {
            constexpr double NotThere = -1.0;
            const bool isToObject = call.isCall("distancetoobject");
            const bool isNear = sign == "<" || sign == "<=";

            if (!isNear && sign != ">" && sign != ">=")
            {
                fail(value);
            }

            // From the player's units to one of them, or to one that isn't there.
            if (isToObject && isPlayers(call.of[0]) && whoOf(call.of[1]).isPlayers && number > 0.0)
            {
                return isNear ? always() : never();
            }

            const ScriptValue& who = call.of[0];
            const Spot spot = isToObject ? placeOfPart(call.of[1]) : placeOfArray(call.of[1]);
            const bool isNoBuilding = isNumber(who) && who.number >= MCFirstStructurePartId &&
                                      who.number < MCFirstTrainPartId &&
                                      !_world.thing(static_cast<int32_t>(who.number)).has_value() &&
                                      !_world.marker(static_cast<int32_t>(who.number)).has_value();
            const bool isNobodys =
                isNoBuilding || (isNumber(who) && who.number < MCFirstStructurePartId && whoOf(who).isNobody());
            const bool isToNone = spot.part.has_value() && !thingAt(spot, value).has_value();

            if (isNobodys && !isToNone && !isNoBuilding && !whoOf(who).isOne)
            {
                return isNear ? never() : always();
            }

            if (isNobodys || isToNone)
            {
                return conditionOf(two(sign, ScriptValue::ofNumber(NotThere), ScriptValue::ofNumber(number)));
            }

            // "< 0" and "<= -1": both are there.
            if ((number == 0.0 && (sign == "<" || sign == ">=")) ||
                (number == NotThere && (sign == "<=" || sign == ">")))
            {
                return isNear ? never() : always();
            }

            // One of the player's units is far where not all of them are near.
            if (number <= 0.0 || (!isNear && who.isCall(ANY_OF_PLAYER)))
            {
                fail(value);
            }

            // How far away a unit is, the game knows in any state; of a group, the nearest of those that are in and awake.
            if (isNumber(who) && who.number < MCFirstUnitPartId && !whoOf(who).force.has_value() &&
                !isGroupFromStart(who))
            {
                fail(value);
            }

            MCEventCondition close = nearTo(value, who, spot, number, 1);

            // An event has a train near a place while it runs, not its wreck.
            if (close.Train > 0)
            {
                fail(value);
            }

            close.IsAnyState = close.Ask == MCEventAsk::Near;

            return isNear ? close : notOf(close);
        }

        /// <summary>Whether all the units of the group <paramref name="group"/> are in and awake from the start on.</summary>
        bool isGroupFromStart(const ScriptValue& group) const
        {
            const std::optional<std::pair<int32_t, int32_t>> of = groupOf(static_cast<int32_t>(group.number));

            for (int32_t slot = 0; of.has_value() && slot < MCUnitGroupSize; slot++)
            {
                const int32_t unit = MCUnitPartId(of->first, of->second, slot);

                if (_world.unit(unit).has_value() && (!_world.isThere(unit) || _world.isAsleep(unit)))
                {
                    return false;
                }
            }

            return of.has_value();
        }

        static bool isUnit(const ScriptValue& who)
        {
            return isNumber(who) && who.number >= MCFirstUnitPartId && who.number < MCFirstStructurePartId;
        }

        /// <summary>What chance gave, against <paramref name="number"/>: the counter that has it.</summary>
        MCEventCondition conditionOfDraw(const ScriptValue& draw, const std::string& sign, double number) const
        {
            const std::string& name = draw.of[0].word;
            const auto many = static_cast<int32_t>(draw.of[1].number);
            return compared(sign, number,
                            [&](int32_t atLeast)
                            {
                                return atLeast <= 0      ? always()
                                       : atLeast >= many ? never()
                                                         : MCEventCondition{.Ask = MCEventAsk::Counter,
                                                                            .Number = atLeast,
                                                                            .Event = name};
                            });
        }

        /// <summary>
        /// Whether a train is past a line across its track: near where the track crosses it, as an event asks it. It is so as
        /// the train comes by; of a wreck that lies there an event wouldn't say so later, which no script asks.
        /// </summary>
        MCEventCondition conditionOfTrain(const ScriptValue& value, const ScriptValue& of, const std::string& sign,
                                          double line) const
        {
            // A place a little past the line, near which a train is that has just crossed it: nearer to it where the railroad
            // ends soon.
            constexpr std::array<double, 3> Past = {150.0, 100.0, 50.0};
            constexpr double Meters = 0.2;
            const bool isUp = sign == "<" || sign == "<=";
            const bool isDown = sign == ">" || sign == ">=";

            // Only a line across the map's height: the y.
            if (of.of[1].number != 1.0 || (!isUp && !isDown))
            {
                fail(value);
            }

            for (const double past : Past)
            {
                const double y = line + (isUp ? -past : past);

                if (const std::optional<double> x = _world.railAcross(y); x.has_value())
                {
                    return trainNear(value, trainOfEngine(of.of[0]), {.x = *x, .y = y}, past * Meters);
                }
            }

            fail(value);
        }

        MCEventCondition conditionOfCall(const ScriptValue& call) const
        {
            const std::string& name = call.word;

            if (name == "isgateopen")
            {
                // A wall never stands open, whatever a script calls it.
                const Who who = whoOf(call.of.front());
                return who.thing.has_value() && !who.thing->Cell.has_value()
                           ? MCEventCondition{.Ask = MCEventAsk::Gate, .Things = {*who.thing}}
                           : never();
            }

            if (name == "isdead" || name == "isdeadorfled" || name == "isalive")
            {
                if (isCar(call.of.front()))
                {
                    const MCEventCondition lost = carsLost({call.of.front()}, 0);
                    return name == "isalive" ? notOf(lost) : lost;
                }

                const Who who = whoOf(call.of.front());
                const bool isAlive = name == "isalive";

                if (who.isPlayers)
                {
                    fail(call);
                }

                // What isn't there is dead.
                if (who.isNobody())
                {
                    return isAlive ? never() : always();
                }

                const MCEventCondition lost = lostOf(
                    who, name == "isdead" || who.isOne ? MCUnitLoss::Destroyed : MCUnitLoss::DestroyedOrWithdrawn, 0);
                return isAlive ? notOf(lost) : lost;
            }

            if (name == "inhotspot" && call.of.size() == 4 && isNumber(call.of[1]) && isNumber(call.of[2]) &&
                isNumber(call.of[3]))
            {
                return nearTo(call, call.of[0], {.x = call.of[1].number, .y = call.of[2].number}, call.of[3].number, 1);
            }

            if (name == "iswithinarea" && call.of.size() == 3 && isNumber(call.of[2]))
            {
                return allNearTo(call, call.of[0], placeOfArray(call.of[1]), call.of[2].number);
            }

            if (name == "inarea" && call.of.size() == 4 && isNumber(call.of[2]) && isNumber(call.of[3]))
            {
                constexpr double All = -1.0;
                const double many = call.of[3].number;

                // The game asks one only whether it is there, however many are wanted; for none, it is so.
                if (isNumber(call.of[0]) && call.of[0].number >= MCFirstUnitPartId && many >= 0.0)
                {
                    return std::trunc(many) == 0.0
                               ? always()
                               : nearTo(call, call.of[0], placeOfArray(call.of[1]), call.of[2].number, 1);
                }

                if (many == All)
                {
                    return allNearTo(call, call.of[0], placeOfArray(call.of[1]), call.of[2].number);
                }

                if (many < 1.0 || many > MCEventLimit::Units || std::trunc(many) != many)
                {
                    fail(call);
                }

                return nearTo(call, call.of[0], placeOfArray(call.of[1]), call.of[2].number,
                              static_cast<int32_t>(many));
            }

            fail(call);
        }

        // Places.

        struct Spot
        {
            std::optional<double> x;
            std::optional<double> y;
            /// <summary>The part whose place it is, whatever that is by then.</summary>
            std::optional<int32_t> part;
        };

        static Spot placeOfPart(const ScriptValue& part)
        {
            if (!isNumber(part))
            {
                fail(part);
            }

            return {.part = static_cast<int32_t>(part.number)};
        }

        /// <summary>What a list of three has, "aPoint": two numbers, or a part's place.</summary>
        Spot placeOfArray(const ScriptValue& list) const
        {
            // "ObjectPosition[ObjPos(HQ)]"
            if (list.kind == Kind::Place && list.word == "objectposition" && list.of.front().isCall("objpos"))
            {
                const Spot spot = placeOfPart(reduced(list.of.front().of.front()));

                // The game says the map's middle for what isn't there.
                if (!isCar(ScriptValue::ofNumber(*spot.part)) && !thingAt(spot, list).has_value())
                {
                    fail(list);
                }

                return spot;
            }

            if (list.kind != Kind::Name)
            {
                fail(list);
            }

            const auto at = [&](int32_t way)
            { return reduced({.kind = Kind::Place, .word = list.word, .of = {ScriptValue::ofNumber(way)}}); };
            return placeOf(at(0), at(1));
        }

        static constexpr std::string_view POSITION = "position of";

        static Spot placeOf(const ScriptValue& x, const ScriptValue& y)
        {
            if (isNumber(x) && isNumber(y))
            {
                return {.x = x.number, .y = y.number};
            }

            if (x.isCall(POSITION) && y.isCall(POSITION) && x.of[0] == y.of[0] && x.of[1].number == 0.0 &&
                y.of[1].number == 1.0)
            {
                return placeOfPart(x.of[0]);
            }

            fail(x);
        }

        /// <summary>A spot as an event has it: a building, a unit, a cell; none where nothing is.</summary>
        std::optional<MCEventThing> thingAt(const Spot& spot, const ScriptValue& why) const
        {
            const ScriptValue part = ScriptValue::ofNumber(spot.part.value_or(0));

            // It is somewhere, but an event has no name for it.
            if (spot.part.has_value() &&
                (isCar(part) ||
                 (*spot.part >= MCFirstUnitPartId && *spot.part < MCFirstStructurePartId && whoOf(part).isPlayers)))
            {
                fail(why);
            }

            if (!spot.part.has_value())
            {
                const std::optional<MCEventThing> place = _world.place(*spot.x, *spot.y);

                if (!place.has_value())
                {
                    fail(why);
                }

                return place;
            }

            if (*spot.part >= MCFirstStructurePartId)
            {
                const std::optional<MCEventThing> thing = _world.thing(*spot.part);
                return thing.has_value() ? thing : _world.marker(*spot.part);
            }

            const std::optional<std::string> unit = _world.unit(*spot.part);
            return unit.has_value() ? std::optional(MCEventThing{.Name = *unit}) : std::nullopt;
        }

        /// <summary>
        /// That all of <paramref name="who"/> are near: those that are in, awake and in working order, and one that isn't
        /// destroyed is of them at all.
        /// </summary>
        MCEventCondition allNearTo(const ScriptValue& value, const ScriptValue& who, const Spot& spot,
                                   double within) const
        {
            const Who them = whoOf(who);

            if (them.isNobody() || them.isOne)
            {
                return nearTo(value, who, spot, within, 1);
            }

            // An event has a side's as the game does, but that one must be there.
            if (them.force.has_value())
            {
                const auto force = static_cast<size_t>(*them.force);

                if (force != MCEventForce::First && (_world.hasArrivals[force] || _world.hasSleepers[force]))
                {
                    fail(value);
                }

                return nearTo(value, who, spot, within, 0);
            }

            if (!isNumber(who) || !isGroupFromStart(who))
            {
                fail(value);
            }

            Conditions each;

            for (const std::string& unit : them.units)
            {
                MCEventCondition close = nearTo(value, who, spot, within, 1);
                close.Units = {unit};
                each.push_back(anyOf({close, lostOf({.units = {unit}}, MCUnitLoss::DestroyedOrWithdrawn, 0)}));
            }

            each.push_back(notOf(lostOf(them, MCUnitLoss::Destroyed, 0)));
            return allOf(each);
        }

        /// <summary>That <paramref name="many"/> of <paramref name="who"/> or more are near, or all of them for 0.</summary>
        MCEventCondition nearTo(const ScriptValue& value, const ScriptValue& who, const Spot& spot, double within,
                                int32_t many) const
        {
            // A train by any of its cars: its engine counts.
            if (isNumber(who) && who.number >= MCFirstTrainPartId)
            {
                return trainNear(value, trainOfEngine(who), spot, within);
            }

            // Any of the player's units: one that is asleep, as those yet to join them, is near nothing.
            const Who them = who.isCall(ANY_OF_PLAYER) ? Who{.force = MCEventForce::First} : whoOf(who);

            if (them.isNobody() || within < 0.0)
            {
                return never();
            }

            if (them.thing.has_value() || them.isPlayers)
            {
                fail(value);
            }

            // One of the player's units is always there.
            const bool isAlwaysThere = them.force == MCEventForce::First && many <= 1;

            if (isAlwaysThere && !spot.part.has_value() && _world.isPastEveryCorner(*spot.x, *spot.y, within))
            {
                return always();
            }

            const std::optional<MCEventThing> place = thingAt(spot, value);

            if (!place.has_value())
            {
                return never();
            }

            // As far as from one end of the map to the other: twice from its middle.
            const bool isWholeMap = _world.isPastEveryCorner(0.0, 0.0, within / 2.0);

            if (isAlwaysThere && isWholeMap)
            {
                return always();
            }

            const auto meters = isWholeMap ? (std::min)(MCEventLimit::Within, static_cast<int32_t>(within))
                                           : static_cast<int32_t>(std::lround(within));

            if (meters < 1 || meters > MCEventLimit::Within ||
                (isWholeMap && !_world.isPastEveryCorner(0.0, 0.0, meters / 2.0)))
            {
                fail(value);
            }

            return {.Ask = MCEventAsk::Near,
                    .Things = {*place},
                    .Force = them.force,
                    .Units = them.units,
                    .Within = meters,
                    .Number = many};
        }

        /// <summary>The number of the train that has the car <paramref name="car"/>.</summary>
        int32_t trainOf(const ScriptValue& car) const
        {
            const int32_t train =
                isNumber(car) ? (static_cast<int32_t>(car.number) - MCFirstTrainPartId) / MCTrainPartIds + 1 : 0;

            if (!isNumber(car) || car.number < MCFirstTrainPartId || !_world.trains.contains(train))
            {
                fail(car);
            }

            return train;
        }

        /// <summary>The train whose engine is <paramref name="car"/>: where another car is, no event knows.</summary>
        int32_t trainOfEngine(const ScriptValue& car) const
        {
            const int32_t train = trainOf(car);

            if (static_cast<int32_t>(car.number) != MCFirstTrainPartId + (train - 1) * MCTrainPartIds)
            {
                fail(car);
            }

            return train;
        }

        MCEventCondition trainNear(const ScriptValue& value, int32_t train, const Spot& spot, double within) const
        {
            const std::optional<MCEventThing> place = thingAt(spot, value);
            const auto meters = static_cast<int32_t>(std::lround(within));

            if (!place.has_value() || meters < 1 || meters > MCEventLimit::Within)
            {
                fail(value);
            }

            return {.Ask = MCEventAsk::Near, .Things = {*place}, .Within = meters, .Number = 1, .Train = train};
        }

        std::string timerName(const ScriptValue& timer) const
        {
            // TIMER1 is 7, and TIMER8 the last: the game starts no other.
            constexpr int32_t First = 7;
            constexpr int32_t Many = 8;

            if (!isNumber(timer))
            {
                fail(timer);
            }

            const int32_t number = static_cast<int32_t>(timer.number) - First + 1;

            if (number < 1 || number > Many)
            {
                fail(timer);
            }

            std::string name = std::format("Timer {}", number);
            _timers.insert(name);
            return name;
        }

        // What the script does.

        /// <summary>Finds what the units' own scripts have from this one: what the mission's events must have too.</summary>
        void readShared()
        {
            for (const auto& [name, variable] : _variables)
            {
                if (!variable.isEveryones || isGames(name) || !_world.unitsWords.contains(name))
                {
                    continue;
                }

                if (variable.isList)
                {
                    fail(variable.said);
                }

                const auto value = _started.find(name);
                const bool isSet = value != _started.end() && isNumber(value->second);
                const int32_t number = isSet ? wholeOf(value->second, value->second.number) : 0;

                if (number >= MCFirstUnitPartId && !_setInPasses.contains(name))
                {
                    const std::optional<MCEventThing> thing =
                        number >= MCFirstStructurePartId ? _world.thing(number) : std::nullopt;

                    if ((thing.has_value() && !thing->Name.empty()) || _world.unit(number).has_value())
                    {
                        // Two for one: it can only have one of them.
                        if (const auto [own, isNew] = _read.names.emplace(number, variable.said);
                            !isNew && lowerOf(own->second) != lowerOf(variable.said))
                        {
                            fail(variable.said);
                        }

                        continue;
                    }
                }

                const std::optional<bool> isTrue = value != _started.end() ? truthOf(value->second) : std::nullopt;
                _read.initial.emplace(variable.said, isSet ? number : isTrue.value_or(false) ? 1 : 0);

                if (variable.type != "boolean")
                {
                    _read.counters.insert(variable.said);
                }
            }
        }

        void readStart()
        {
            _isStart = true;
            run(_startSteps, {});
            checkUsualMusic();
            _started = std::move(_now);
            _now.clear();
            _read.start = ordered(std::move(_rules));
            _rules.clear();
            _isStart = false;

            for (const auto& [name, value] : _started)
            {
                const std::string key = name.substr(0, name.find('['));

                if (!_setInPasses.contains(key) || _alignments.contains(key))
                {
                    continue;
                }

                const std::optional<bool> isTrue = truthOf(value);

                if (_clocks.contains(key))
                {
                    continue;
                }

                // What it starts with is known, or chance gives it.
                if (!isTrue.has_value() && isKept(key) && !value.isCall(DRAW))
                {
                    fail(saidOf(key));
                }

                if (isTrue.has_value() && (isNumber(value) ? value.number : *isTrue ? 1.0 : 0.0) != 0.0)
                {
                    _read.initial.emplace(saidOf(key) + name.substr(key.size()),
                                          isNumber(value) ? wholeOf(value, value.number) : 1);
                }
            }

            // One that notes the time has none yet, or it counts from the start.
            for (const std::string& clock : _clocks)
            {
                const auto first = _started.find(clock);

                if (isKept(clock) &&
                    (first == _started.end() || !isNumber(first->second) || first->second.number >= 0.0))
                {
                    fail(saidOf(clock));
                }
            }

            readShared();
        }

        void readPasses()
        {
            for (const ScriptStep& step : _passSteps)
            {
                run({step}, {});
                checkUsualMusic();
                std::vector<ScriptRule> read = ordered(std::move(_rules));
                _rules.clear();
                _read.passes.insert(_read.passes.end(), std::make_move_iterator(read.begin()),
                                    std::make_move_iterator(read.end()));

                if (_read.passes.size() > MOST_RULES)
                {
                    fail("too much");
                }
            }

            for (const std::string& timer : _timers)
            {
                _read.initial.emplace(timer, 0);
            }

            shortenClocks();
        }

        void run(const std::vector<ScriptStep>& steps, const std::vector<Rule::Asked>& when)
        {
            for (size_t place = 0; place < steps.size(); place++)
            {
                const ScriptStep& step = steps[place];
                _line = step.line;

                if (++_steps > MOST_STEPS || _rules.size() > MOST_RULES)
                {
                    fail("too much");
                }

                // "dead = 0; for x = 1 to 10 do if (isdead(x)) then dead = dead + 1; ..."
                if (place + 1 < steps.size() && countsAgain(step, steps[place + 1], when))
                {
                    place++;
                    continue;
                }

                switch (step.kind)
                {
                    case ScriptStep::Kind::Check:
                        check(step, when);
                        break;
                    case ScriptStep::Kind::Set:
                        set(step, when);
                        break;
                    case ScriptStep::Kind::Call:
                    {
                        call(step, when);
                        addMusic(step, when);
                        break;
                    }
                    case ScriptStep::Kind::Count:
                        count(step, when);
                        break;
                    case ScriptStep::Kind::Repeat:
                        repeat(step, when);
                        break;
                    case ScriptStep::Kind::Return:
                        fail("return");
                }
            }
        }

        /// <summary>
        /// The gate of "if (isGateOpen(gate)) then lockGateOpen(gate); else lockGateClosed(gate); endif;": it stays as it is.
        /// </summary>
        std::optional<ScriptValue> gateHeld(const ScriptStep& step) const
        {
            const auto only = [](const std::vector<ScriptStep>& steps, std::string_view call)
            {
                return steps.size() == 1 && steps.front().kind == ScriptStep::Kind::Call &&
                               steps.front().target.isCall(call)
                           ? std::optional(steps.front().target.of.front())
                           : std::nullopt;
            };

            const bool isNot = step.value.kind == Kind::Not;
            const ScriptValue& asked = isNot ? step.value.of.front() : step.value;
            const ScriptValue& call = asked.isTwo("==") && isYes(asked.of[1]) ? asked.of.front() : asked;
            const std::optional<ScriptValue> open = only(isNot ? step.otherwise : step.then, "lockgateopen");
            const std::optional<ScriptValue> closed = only(isNot ? step.then : step.otherwise, "lockgateclosed");
            return call.isCall("isgateopen") && open.has_value() && closed.has_value() && *open == call.of.front() &&
                           *closed == *open
                       ? open
                       : std::nullopt;
        }

        void check(const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            if (const std::optional<ScriptValue> gate = gateHeld(step); gate.has_value())
            {
                if (const Who who = whoOf(reduced(*gate)); who.thing.has_value() && !who.thing->Cell.has_value())
                {
                    add({.Act = MCEventAct::Gate, .Things = {*who.thing}, .Gate = MCGateState::AsItIs}, when,
                        step.line);
                }

                return;
            }

            // "if (a) then x; else if (b) then x; endif; endif;" is "if ((a) or (b)) then x; endif;".
            if (step.otherwise.size() == 1 && step.otherwise.front().kind == ScriptStep::Kind::Check &&
                isSameSteps(step.then, step.otherwise.front().then))
            {
                ScriptStep both = step;
                both.value = {.kind = Kind::Two, .word = "or", .of = {step.value, step.otherwise.front().value}};
                both.otherwise = step.otherwise.front().otherwise;
                check(both, when);
                return;
            }

            const ScriptValue asked = isEvenSecond(step.value) ? two("==", drawn("Chance", PARITY, when, step.line),
                                                                     ScriptValue::ofNumber(0.0))
                                                               : drawnIn(reduced(step.value), step, when);

            if (sizeOf(asked) > MOST_VALUES || countOf(asked, "random") > 1)
            {
                fail(countOf(asked, "random") > 1 ? "random twice in one check" : "too much");
            }

            if (const std::optional<bool> isTrue = truthOf(asked); isTrue.has_value())
            {
                run(*isTrue ? step.then : step.otherwise, when);
                return;
            }

            // What only plays music, or prints, needs no words, but for music that goes by what is asked: an event has music
            // of its own, or the game's, unless the mission is won.
            if (isSilent(step.then) && isSilent(step.otherwise))
            {
                if (isUnlessWon(asked) && !hasOwnMusic(step.otherwise))
                {
                    _isUnlessWon = true;
                    run(step.then, when);
                    _isUnlessWon = false;
                }
                else if (hasMusic(step.then) || hasMusic(step.otherwise))
                {
                    const bool isOfVictory =
                        asked.kind == Kind::Two && asked.of[0].isName("victorylevel") && isNumber(asked.of[1]);

                    if (hasOwnMusic(step.then) || hasOwnMusic(step.otherwise) || !isOfVictory)
                    {
                        fail("music that goes by a check");
                    }

                    _usualMusic.push_back(when);
                }

                return;
            }

            // An event that gives strikes looks at the room for them itself, and at nothing else.
            if (countOf(asked, "getstrikes") > 0 && (!onlyGivesStrikes(step.then, asked) || !step.otherwise.empty()))
            {
                fail(asked);
            }

            const bool isEachSecond = anyIn(asked, isTick);

            if (isEachSecond && !step.otherwise.empty())
            {
                fail(asked);
            }

            // Of two things that one unit is asked, one may be so of one unit and the other of another.
            const int32_t ofAny = asksOfAny(asked);

            if (ofAny > 0 && _asksOfAny + ofAny > 1)
            {
                fail("for each of the player's units");
            }

            const MCEventCondition ask = conditionOf(asked);
            const size_t after = _rules.size();
            const std::map<std::string, ScriptValue> before = _now;
            _asksOfAny += ofAny;

            const auto branch = [&](const std::vector<ScriptStep>& steps, MCEventCondition so)
            {
                if (isNever(so) || steps.empty())
                {
                    return;
                }

                std::vector<Rule::Asked> more = when;

                // Each is drawn for itself.
                if (hasChance(so) && std::ranges::any_of(when, hasChance, &Rule::Asked::ask))
                {
                    fail("random in a check of random");
                }

                for (MCEventCondition& one : partsOfAll(so))
                {
                    more.push_back({.ask = std::move(one), .after = after});
                }

                run(steps, more);
            };

            _asksForRoom = countOf(asked, "getstrikes") > 0;
            branch(step.then, ask);
            _asksForRoom = false;
            _asksOfAny -= ofAny;

            if (isEachSecond)
            {
                checkEachSecond(after, step.then);
            }

            std::map<std::string, ScriptValue> then = std::exchange(_now, before);
            branch(step.otherwise, notOf(ask));

            // What the two leave a variable with is known only when it is the same.
            for (const auto& [name, value] : then)
            {
                const auto other = _now.find(name);

                if (other == _now.end() || other->second != value)
                {
                    then[name] = nameOf(std::string(UNKNOWN) + name);
                }
            }

            for (const auto& [name, value] : _now)
            {
                if (!then.contains(name))
                {
                    then.emplace(name, nameOf(std::string(UNKNOWN) + name));
                }
            }

            _now = std::move(then);
        }

        /// <summary>
        /// How many things <paramref name="value"/> asks of one of the player's units, each of which goes for any of them: more
        /// than one where it asks what isn't so of it.
        /// </summary>
        static int32_t asksOfAny(const ScriptValue& value)
        {
            constexpr int32_t TooMany = 2;
            int32_t asks = value.isCall(ANY_OF_PLAYER) ? 1 : 0;

            for (const ScriptValue& one : value.of)
            {
                const int32_t its = asksOfAny(one);
                asks = value.kind == Kind::Not && its > 0 ? TooMany
                       : value.isTwo("or")                ? (std::max)(asks, its)
                                                          : (std::min)(asks + its, TooMany);
            }

            return asks;
        }

        /// <summary>"VictoryLevel < 2" of a mission with two primary objectives: an event's own music asks it too.</summary>
        bool isUnlessWon(const ScriptValue& asked) const
        {
            const auto primaries = std::ranges::count(_world.objectives, true, &ScriptWorld::Objective::isPrimary);
            return asked.isTwo("<") && asked.of[0].isName("victorylevel") && isNumber(asked.of[1]) &&
                   asked.of[1].number == static_cast<double>(primaries);
        }

        /// <summary>How many calls of <paramref name="name"/> there are in <paramref name="value"/>.</summary>
        static size_t countOf(const ScriptValue& value, std::string_view name)
        {
            size_t count = value.isCall(name) ? 1 : 0;
            std::ranges::for_each(value.of, [&](const ScriptValue& one) { count += countOf(one, name); });
            return count;
        }

        /// <summary>
        /// Whether <paramref name="steps"/> only give strikes, once, of the kind and to the side that <paramref name="asked"/>
        /// has.
        /// </summary>
        bool onlyGivesStrikes(const std::vector<ScriptStep>& steps, const ScriptValue& asked) const
        {
            return steps.size() == 1 &&
                   std::ranges::all_of(steps,
                                       [&](const ScriptStep& step)
                                       {
                                           const bool isGiven = step.kind == ScriptStep::Kind::Call &&
                                                                step.target.isCall("addstrikes") &&
                                                                step.target.of.size() > 1;
                                           return isGiven &&
                                                  !anyIn(asked,
                                                         [&](const ScriptValue& one)
                                                         {
                                                             return one.isCall("getstrikes") &&
                                                                    (one.of.size() != 2 ||
                                                                     one.of[0] != reduced(step.target.of[0]) ||
                                                                     one.of[1] != reduced(step.target.of[1]));
                                                         });
                                       });
        }

        static constexpr double PARITY = 2.0;

        /// <summary>
        /// "(timereal/2) == (trunc(timereal/2))", with "timereal = round(gametime);": an even second, as good as chance. Of a
        /// whole number it would always be so.
        /// </summary>
        bool isEvenSecond(const ScriptValue& value) const
        {
            if (!value.isTwo("==") || !value.of[1].isCall("trunc") || value.of[1].of.size() != 1 ||
                value.of[1].of.front() != value.of[0] || !value.of[0].isTwo("/") ||
                value.of[0].of[0].kind != Kind::Name || !isNumber(value.of[0].of[1]) ||
                value.of[0].of[1].number != PARITY)
            {
                return false;
            }

            const auto variable = _variables.find(value.of[0].of[0].word);
            const ScriptValue time = reduced(value.of[0].of[0]);
            return variable != _variables.end() && variable->second.type == REAL && time.isCall("round") &&
                   time.of.size() == 1 && time.of.front().isName("gametime");
        }

        /// <summary>
        /// Whether what the rules from <paramref name="first"/> on do in one pass of each second comes to the same in every
        /// pass: not where one counts or speaks, unless it only does it once. It isn't read where not.
        /// </summary>
        void checkEachSecond(size_t first, const std::vector<ScriptStep>& steps) const
        {
            // What it sets there and something else sets back is so for a part of each second.
            std::set<std::string> names;
            findSet(steps, names);

            for (const std::string& name : names)
            {
                if (isKept(name) && timesSet(_passSteps, name) > timesSet(steps, name))
                {
                    fail("what it does each second");
                }
            }

            const auto isSteady = [](const MCEventAction& act)
            {
                constexpr std::array<MCEventAct, 8> Each = {
                    MCEventAct::Voice,      MCEventAct::Say,     MCEventAct::Sound,   MCEventAct::Strike,
                    MCEventAct::Earthquake, MCEventAct::Support, MCEventAct::Salvage, MCEventAct::Timer};
                const bool isCounted = act.Act == MCEventAct::Counter && act.Change != MCCounterChange::Set;
                return !isCounted && !std::ranges::contains(Each, act.Act);
            };

            for (size_t at = first; at < _rules.size(); at++)
            {
                const Rule& rule = _rules[at];
                const MCEventCondition asks = allOf(asksOf(rule));
                const auto endsIt = [&](const Rule& other)
                {
                    return std::ranges::all_of(asksOf(other), [&rule](const MCEventCondition& ask)
                                               { return has(asksOf(rule), ask); }) &&
                           isNever(afterRule(other, asks));
                };

                if (!std::ranges::all_of(rule.does, isSteady) &&
                    std::none_of(_rules.begin() + static_cast<std::ptrdiff_t>(first), _rules.end(), endsIt))
                {
                    fail("what it does each second");
                }
            }
        }

        /// <summary>In how many places <paramref name="steps"/> give the variable <paramref name="name"/> a value.</summary>
        static size_t timesSet(const std::vector<ScriptStep>& steps, const std::string& name)
        {
            size_t times = 0;

            for (const ScriptStep& step : steps)
            {
                times += step.kind == ScriptStep::Kind::Set && step.target.word == name ? 1 : 0;
                times += timesSet(step.then, name) + timesSet(step.otherwise, name);
            }

            return times;
        }

        static bool isSameSteps(const std::vector<ScriptStep>& some, const std::vector<ScriptStep>& others)
        {
            return std::ranges::equal(some, others,
                                      [](const ScriptStep& a, const ScriptStep& b)
                                      {
                                          return a.kind == b.kind && a.target == b.target && a.value == b.value &&
                                                 a.last == b.last && isSameSteps(a.then, b.then) &&
                                                 isSameSteps(a.otherwise, b.otherwise);
                                      });
        }

        /// <summary>
        /// Reads "dead = 0; for x = 1 to 10 do if (isDead(x)) then dead = dead + 1; endif; endfor;" of a train's cars: the
        /// counter gets how many are gone, as each goes.
        /// </summary>
        /// <returns>Whether <paramref name="step"/> and <paramref name="next"/> are that.</returns>
        bool countsAgain(const ScriptStep& step, const ScriptStep& next, const std::vector<Rule::Asked>& when)
        {
            if (step.kind != ScriptStep::Kind::Set || !isNumber(step.value) || step.value.number != 0.0 ||
                !isKept(step.target.word) || next.kind != ScriptStep::Kind::Count || next.then.size() != 1)
            {
                return false;
            }

            const ScriptStep& one = next.then.front();
            const bool isCounted = one.kind == ScriptStep::Kind::Check && one.otherwise.empty() &&
                                   one.then.size() == 1 && one.value.isCall("isdead") &&
                                   one.value.of.front() == next.target;
            const ScriptValue more{.kind = Kind::Two, .word = "+", .of = {step.target, ScriptValue::ofNumber(1.0)}};

            if (!isCounted || one.then.front().kind != ScriptStep::Kind::Set ||
                one.then.front().target != step.target || one.then.front().value != more)
            {
                return false;
            }

            const ScriptValue first = reduced(next.value);
            const ScriptValue last = reduced(next.last);

            if (!isCar(first) || !isCar(last) || last.number < first.number || last.number - first.number > MOST_TURNS)
            {
                return false;
            }

            std::vector<ScriptValue> cars;

            for (double car = first.number; car <= last.number; car += 1.0)
            {
                cars.push_back(ScriptValue::ofNumber(car));
            }

            const auto count = static_cast<int32_t>(cars.size());

            for (int32_t many = 1; many <= count; many++)
            {
                std::vector<Rule::Asked> asked = when;
                asked.push_back({.ask = carsLost(cars, many == count ? 0 : many), .after = _rules.size()});
                add({.Act = MCEventAct::Counter,
                     .Named = saidOf(step.target.word),
                     .Number = many,
                     .Change = MCCounterChange::Set},
                    asked, step.line);
            }

            return true;
        }

        /// <summary>
        /// <paramref name="value"/> with a counter for each number that chance gives it, where the script goes one way or
        /// the other by it: both must go by one number.
        /// </summary>
        ScriptValue drawnIn(ScriptValue value, const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            // One draw is for all that a check of it does: what is asked further in makes events of its own of that.
            const auto isMore = [](const ScriptStep& one)
            { return one.kind != ScriptStep::Kind::Call && one.kind != ScriptStep::Kind::Set; };

            if (value.isCall("random") && isNumber(value.of.front()) &&
                (!step.otherwise.empty() || std::ranges::any_of(step.then, isMore)))
            {
                return drawn("Chance", value.of.front().number, when, step.line);
            }

            for (ScriptValue& one : value.of)
            {
                one = drawnIn(std::move(one), step, when);
            }

            return value;
        }

        /// <summary>A counter that chance gives a number from 0 to one less than <paramref name="many"/>.</summary>
        ScriptValue drawn(const std::string& said, double many, const std::vector<Rule::Asked>& when, size_t line)
        {
            std::string name = said;

            for (int32_t number = 2; !_draws.insert(name).second; number++)
            {
                name = std::format("{} {}", said, number);
            }

            const auto of = static_cast<int32_t>(many);

            if (of < 1)
            {
                fail(std::format("random({})", many));
            }

            // Of its own, before all that goes by it.
            _rules.push_back({.when = when,
                              .does = {{.Act = MCEventAct::Counter,
                                        .Named = name,
                                        .Number = of - 1,
                                        .Change = MCCounterChange::ByChance}},
                              .line = line});
            return {.kind = Kind::Call,
                    .word = std::string(DRAW),
                    .of = {{.kind = Kind::Text, .word = name}, ScriptValue::ofNumber(of)}};
        }

        /// <summary>
        /// What a variable is given, where chance has a part in it: "trunc(random(35)) mod 3" is one of three, as good as
        /// evenly.
        /// </summary>
        ScriptValue drawnFor(const ScriptValue& value, const std::string& name, const std::vector<Rule::Asked>& when,
                             size_t line)
        {
            if (value.isCall("random") && value.of.size() == 1 && isNumber(value.of.front()))
            {
                return drawn(name, value.of.front().number, when, line);
            }

            if (value.isTwo("mod") && value.of[0].isCall(DRAW) && isNumber(value.of[1]))
            {
                return drawn(name, value.of[1].number, when, line);
            }

            return value;
        }

        /// <summary>
        /// The number of the music that <paramref name="step"/> plays, unless it is one that the game plays as an objective is
        /// decided or at the end; none for another step.
        /// </summary>
        std::optional<int32_t> ownMusicOf(const ScriptStep& step) const
        {
            constexpr double FirstUsual = 8.0;
            constexpr double LastUsual = 11.0;

            if (step.kind != ScriptStep::Kind::Call || !step.target.isCall("playdigitalmusic") ||
                step.target.of.empty())
            {
                return std::nullopt;
            }

            const ScriptValue music = reduced(step.target.of.front());

            if (!isNumber(music) || music.number < 1.0 || music.number > MCEventLimit::Music)
            {
                fail(step.target);
            }

            return music.number >= FirstUsual && music.number <= LastUsual
                       ? std::nullopt
                       : std::optional(static_cast<int32_t>(music.number));
        }

        bool hasOwnMusic(const std::vector<ScriptStep>& steps) const
        {
            return std::ranges::any_of(
                steps, [this](const ScriptStep& step)
                { return ownMusicOf(step).has_value() || hasOwnMusic(step.then) || hasOwnMusic(step.otherwise); });
        }

        static bool isAsAsked(const Rule& rule, const std::vector<Rule::Asked>& when)
        {
            return std::ranges::equal(rule.when, when, [](const Rule::Asked& a, const Rule::Asked& b)
                                      { return a.after == b.after && a.ask == b.ask; });
        }

        /// <summary>
        /// Checks that the game's own music for an objective, or for the end, goes with one that is decided then: a save's
        /// script plays it with that alone.
        /// </summary>
        void checkUsualMusic()
        {
            for (const std::vector<Rule::Asked>& when : _usualMusic)
            {
                const auto isPlayed = [&when](const Rule& rule)
                {
                    return isAsAsked(rule, when) &&
                           std::ranges::any_of(
                               rule.does, [](const MCEventAction& act)
                               { return act.Act == MCEventAct::Objective || act.Act == MCEventAct::End; });
                };

                if (std::ranges::none_of(_rules, isPlayed))
                {
                    fail("music by itself");
                }
            }

            _usualMusic.clear();
        }

        static bool hasMusic(const std::vector<ScriptStep>& steps)
        {
            return std::ranges::any_of(steps,
                                       [](const ScriptStep& step)
                                       {
                                           return (step.kind == ScriptStep::Kind::Call &&
                                                   step.target.isCall("playdigitalmusic")) ||
                                                  hasMusic(step.then) || hasMusic(step.otherwise);
                                       });
        }

        /// <summary>
        /// Gives the one objective that is decided when <paramref name="when"/> is so the music that <paramref name="step"/>
        /// plays then. Other music isn't read.
        /// </summary>
        void addMusic(const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            const std::optional<int32_t> music = ownMusicOf(step);

            if (!music.has_value())
            {
                if (step.target.isCall("playdigitalmusic"))
                {
                    _usualMusic.push_back(when);
                }

                return;
            }

            const auto isAsHere = [&when](const Rule& rule) { return isAsAsked(rule, when); };

            std::vector<MCEventAction*> decided;

            for (Rule& rule : _rules)
            {
                for (MCEventAction& act : rule.does)
                {
                    if (act.Act == MCEventAct::Objective && isAsHere(rule))
                    {
                        decided.push_back(&act);
                    }
                }
            }

            // A script says some twice.
            const auto isSame = [&decided](const MCEventAction* act)
            { return act->Number == decided.front()->Number && act->IsFirst == decided.front()->IsFirst; };

            if (decided.empty() || !std::ranges::all_of(decided, isSame))
            {
                fail(step.target);
            }

            if (decided.front()->IsFirst && !_isUnlessWon)
            {
                fail("music as the mission is won");
            }

            for (MCEventAction* const act : decided)
            {
                act->Music = *music;
                act->IsSilent = false;
            }
        }

        bool isSilent(const std::vector<ScriptStep>& steps) const
        {
            return std::ranges::all_of(steps,
                                       [this](const ScriptStep& step)
                                       {
                                           const bool isQuiet =
                                               step.kind == ScriptStep::Kind::Call &&
                                               (step.target.isCall("playdigitalmusic") || step.target.isCall("print"));
                                           return isQuiet || (step.kind == ScriptStep::Kind::Check &&
                                                              isSilent(step.then) && isSilent(step.otherwise));
                                       });
        }

        bool isExitTimer(const ScriptValue& timer) const
        {
            constexpr double Exit = 14.0;
            const ScriptValue which = reduced(timer);
            return isNumber(which) && which.number == Exit;
        }

        /// <summary>Counts one more turn of all the script's loops, those in others too.</summary>
        void countTurn()
        {
            if (++_turns > MOST_TURNS_IN_ALL)
            {
                fail("loops without an end");
            }
        }

        /// <summary>Whether a call in <paramref name="steps"/> is given all that the game's function takes, or it isn't read.</summary>
        static void checkCalls(const std::vector<ScriptStep>& steps)
        {
            for (const ScriptStep& step : steps)
            {
                checkCalls(step.target);
                checkSays(step.value);
                checkSays(step.last);
                std::ranges::for_each(step.target.of, [](const ScriptValue& one) { checkSays(one); });
                checkCalls(step.then);
                checkCalls(step.otherwise);
            }
        }

        /// <summary>Whether the calls in <paramref name="value"/> only say something, or it isn't read.</summary>
        static void checkSays(const ScriptValue& value)
        {
            checkCalls(value);

            if (anyIn(value, [](const ScriptValue& one)
                      { return one.kind == Kind::Call && !std::ranges::contains(SAYING, std::string_view(one.word)); }))
            {
                fail(value);
            }
        }

        static void checkCalls(const ScriptValue& value)
        {
            const auto call =
                std::ranges::find(GIVEN, std::string_view(value.word), &std::pair<std::string_view, size_t>::first);

            if (value.kind == Kind::Call && call != GIVEN.end() && value.of.size() < call->second)
            {
                fail(value);
            }

            std::ranges::for_each(value.of, [](const ScriptValue& one) { checkCalls(one); });
        }

        /// <summary>
        /// Whether <paramref name="steps"/>, done for each of the player's units, are the same done once for any of them: not
        /// where each counts, or where they do something else for one of which it isn't so.
        /// </summary>
        void checkForAny(const std::vector<ScriptStep>& steps) const
        {
            for (const ScriptStep& step : steps)
            {
                const bool isCounted =
                    step.kind == ScriptStep::Kind::Set &&
                    anyIn(step.value, [&step](const ScriptValue& one) { return one == step.target; });

                if (isCounted || !step.otherwise.empty())
                {
                    fail("for each of the player's units");
                }

                checkForAny(step.then);
            }
        }

        void count(const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            const ScriptValue first = reduced(step.value);
            const ScriptValue last = reduced(step.last);

            // "for z = 0 to (numforce - 2) do", all of the player's units but the last, the one that the mission gives them:
            // what is asked of each is so when it is of any.
            if (anyIn(last, [](const ScriptValue& one) { return one.isCall(PLAYERS_COUNT); }))
            {
                constexpr double ButTheLast = 2.0;

                if (!isNumber(first) || first.number != 0.0 || !last.isTwo("-") || !last.of[0].isCall(PLAYERS_COUNT) ||
                    !isNumber(last.of[1]) || last.of[1].number != ButTheLast || !_world.hasOneJoining)
                {
                    fail("for");
                }

                checkForAny(step.then);
                _now.insert_or_assign(step.target.word,
                                      ScriptValue{.kind = Kind::Call, .word = std::string(ANY_OF_PLAYER), .of = {}});
                run(step.then, when);

                // What is left of the loop is of its last unit, whichever that is.
                for (auto& [name, value] : _now)
                {
                    if (asksOfAny(value) > 0)
                    {
                        value = nameOf(std::string(UNKNOWN) + name);
                    }
                }

                return;
            }

            const auto isTurn = [](const ScriptValue& value)
            {
                return isNumber(value) && std::abs(value.number) < MOST_NUMBER &&
                       std::trunc(value.number) == value.number;
            };

            if (!isTurn(first) || !isTurn(last) || last.number - first.number > MOST_TURNS)
            {
                fail("for");
            }

            const auto end = static_cast<int32_t>(last.number);

            // It keeps the number of its last turn, or what it had where there is none.
            for (auto turn = static_cast<int32_t>(first.number); turn <= end; turn++)
            {
                countTurn();
                _now.insert_or_assign(step.target.word, ScriptValue::ofNumber(turn));
                run(step.then, when);
            }
        }

        /// <summary>
        /// "while ((i &lt; numforce) and (raven == 0)) do if (objecttypeID(teamlist[i]) == RAVEN_TYPE) then raven = teamlist[i];":
        /// the variable that gets the player's unit of a type, which the mission gives them.
        /// </summary>
        bool findsUnit(const ScriptStep& step)
        {
            const auto isNone = [this](const ScriptValue& value)
            {
                const ScriptValue now = reduced(value);
                return isNumber(now) && now.number == 0.0;
            };

            if (step.then.size() != 2 || !step.value.isTwo("and") || !step.value.of[0].isTwo("<") ||
                !step.value.of[1].isTwo("==") || !isNone(step.value.of[1].of[1]))
            {
                return false;
            }

            const ScriptValue& at = step.value.of[0].of[0];
            const ScriptValue& found = step.value.of[1].of[0];
            const ScriptStep& look = step.then[0];
            const ScriptStep& next = step.then[1];
            const ScriptValue one{.kind = Kind::Place, .word = _mates, .of = {at}};
            const bool isLook = look.kind == ScriptStep::Kind::Check && look.otherwise.empty() &&
                                look.value.isTwo("==") && look.value.of[0].isCall("objecttypeid") &&
                                look.value.of[0].of.front() == one && look.then.size() == 1 &&
                                look.then.front().kind == ScriptStep::Kind::Set && look.then.front().target == found &&
                                look.then.front().value == one;
            const bool isNext = next.kind == ScriptStep::Kind::Set && next.target == at && next.value.isTwo("+") &&
                                next.value.of[0] == at && isNumber(next.value.of[1]) && next.value.of[1].number == 1.0;

            if (!isLook || !isNext || at.kind != Kind::Name || found.kind != Kind::Name || !isNone(at) ||
                !isNone(found) || !reduced(step.value.of[0].of[1]).isCall(PLAYERS_COUNT))
            {
                return false;
            }

            const ScriptValue type = reduced(look.value.of[1]);

            if (!isNumber(type))
            {
                fail(type);
            }

            const std::vector<int32_t> units = _world.joining(static_cast<int32_t>(type.number));
            _now.insert_or_assign(found.word, ScriptValue::ofNumber(units.empty() ? 0 : units.front()));
            _now.insert_or_assign(at.word, nameOf(std::string(UNKNOWN) + at.word));
            return true;
        }

        void repeat(const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            if (findsUnit(step))
            {
                return;
            }

            for (int32_t turn = 0; turn < MOST_TURNS; turn++)
            {
                countTurn();
                const std::optional<bool> isTrue = truthOf(reduced(step.value));

                if (!isTrue.has_value())
                {
                    fail("while");
                }

                if (!*isTrue)
                {
                    return;
                }

                run(step.then, when);
            }

            fail("while");
        }

        /// <summary>The rule that <paramref name="act"/> is for: the last, when it has the same conditions.</summary>
        void add(MCEventAction act, const std::vector<Rule::Asked>& when, size_t line)
        {
            const auto isSame = [](const Rule::Asked& a, const Rule::Asked& b)
            { return a.after == b.after && a.ask == b.ask; };

            if (_rules.empty() || !std::ranges::equal(_rules.back().when, when, isSame))
            {
                _rules.push_back({.when = when, .line = line});
            }

            if (++_acts > MOST_ACTS)
            {
                fail("too much");
            }

            forget(act);
            addAct(_rules.back().does, std::move(act));
        }

        /// <summary>
        /// Has what the variables have of the mission's before <paramref name="act"/> changes it be known no longer: "was =
        /// isAlive(HQ);" is as it was, not as it is after.
        /// </summary>
        void forget(const MCEventAction& act)
        {
            const std::set<std::string> changed = statesSetBy(act);

            if (changed.empty())
            {
                return;
            }

            for (auto& [name, value] : _now)
            {
                if (anyIn(value,
                          [&](const ScriptValue& one)
                          {
                              return std::ranges::any_of(statesOf(one), [&changed](const std::string& state)
                                                         { return changed.contains(state); });
                          }))
                {
                    value = nameOf(std::string(UNKNOWN) + name);
                }
            }
        }

        /// <summary>What of the mission a script asks for by <paramref name="value"/> alone, not by what is in it.</summary>
        std::set<std::string> statesOf(const ScriptValue& value) const
        {
            constexpr std::array<std::string_view, 6> Awake = {"distancetoobject", "distancetoposition", "inarea",
                                                               "inhotspot",        "iswithinarea",       "numinactive"};
            constexpr std::array<std::string_view, 5> Standing = {"isdead", "isdeadorfled", "isalive",
                                                                  "getobjectdamage", "iscaptured"};
            std::set<std::string> states;

            if (value.isName("generalalarm") || value.isName("generalalarmcounter"))
            {
                states.emplace(ALARM_STATE);
            }

            if (value.kind == Kind::Name)
            {
                if (const std::optional<int32_t> objective = objectiveDecided(value.word); objective.has_value())
                {
                    states.insert(objectiveName(*objective + 1));
                }

                for (size_t i = 0; value.word == "victorylevel" && i < _world.objectives.size(); i++)
                {
                    states.insert(objectiveName(static_cast<int32_t>(i) + 1));
                }

                return states;
            }

            if (value.kind != Kind::Call)
            {
                return states;
            }

            if (std::ranges::contains(Awake, std::string_view(value.word)))
            {
                states.emplace(AWAKE_STATE);
            }

            const bool isGate = value.word == "isgateopen";
            const bool isHeld = value.word == "iscaptured" || value.word == "objectside";

            if (value.of.empty() || !isNumber(value.of.front()))
            {
                return states;
            }

            const auto number = static_cast<int32_t>(value.of.front().number);

            if (value.word == "checktimer")
            {
                states.insert(timerName(value.of.front()));
            }
            else if (value.word == "checkobjectivestatus")
            {
                states.insert(objectiveName(number + 1));
            }
            else if (isGate || isHeld || std::ranges::contains(Standing, std::string_view(value.word)))
            {
                if (const std::optional<MCEventThing> thing =
                        number >= MCFirstStructurePartId ? _world.thing(number) : std::nullopt;
                    thing.has_value())
                {
                    states.insert(standingOf(*thing));
                    states.insert(isGate ? gateOf(*thing) : isHeld ? holderOf(*thing) : standingOf(*thing));
                }
            }

            return states;
        }

        /// <summary>Adds <paramref name="act"/>, or what it is done to, to the one before that does the same.</summary>
        static void addAct(std::vector<MCEventAction>& does, MCEventAction act)
        {
            if (!does.empty())
            {
                MCEventAction& last = does.back();
                MCEventAction same = act;
                same.Things = last.Things;
                same.Units = last.Units;

                if (isForMany(act.Act) && same == last && (!act.Things.empty() || !act.Units.empty()) &&
                    last.Things.size() + act.Things.size() <= MCEventLimit::Things &&
                    last.Units.size() + act.Units.size() <= MCEventLimit::Things)
                {
                    const auto isNew = [](const auto& list)
                    { return [&list](const auto& one) { return !std::ranges::contains(list, one); }; };
                    std::vector<MCEventThing> things;
                    std::ranges::copy_if(act.Things, std::back_inserter(things), isNew(last.Things));
                    last.Things.insert(last.Things.end(), things.begin(), things.end());
                    std::vector<std::string> units;
                    std::ranges::copy_if(act.Units, std::back_inserter(units), isNew(last.Units));
                    last.Units.insert(last.Units.end(), units.begin(), units.end());
                    return;
                }
            }

            does.push_back(std::move(act));
        }

        void set(const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            const std::string& name = step.target.word;

            // "x = NumVehicleType(APC_TYPE, PLAYER_FORCE, y)": x is how many, and y how many of them are lost.
            if (step.value.isCall("numvehicletype") && step.value.of.size() == 3)
            {
                const ScriptValue type = reduced(step.value.of[0]);
                const ScriptValue force = reduced(step.value.of[1]);

                if (!isNumber(type) || !isNumber(force) || force.number != FIRST_FORCE)
                {
                    fail(step.value);
                }

                _now.insert_or_assign(name, ScriptValue::ofNumber(static_cast<double>(joiningOf(type).units.size())));
                _now.insert_or_assign(step.value.of[2].word,
                                      ScriptValue{.kind = Kind::Call, .word = std::string(TYPE_LOST), .of = {type}});
                return;
            }

            if (step.value.isCall("getunitmates"))
            {
                if (const ScriptValue force = reduced(step.value.of[0]);
                    !isNumber(force) || force.number != FIRST_FORCE)
                {
                    fail(step.value);
                }

                _mates = step.value.of[1].word;
                std::erase_if(_now, [this](const auto& one) { return one.first.starts_with(_mates + "["); });
                _now.insert_or_assign(name,
                                      ScriptValue{.kind = Kind::Call, .word = std::string(PLAYERS_COUNT), .of = {}});
                return;
            }

            // "delay = gametime - delay;" goes to and fro: the time of the mission, then next to none.
            if (step.value.isTwo("-") && step.value.of[0].isName("gametime") && step.value.of[1].isName(name) &&
                isKept(name))
            {
                add({.Act = MCEventAct::Counter,
                     .Named = saidOf(name),
                     .Number = NO_NUMBER,
                     .Change = MCCounterChange::Set},
                    when, step.line);
                return;
            }

            ScriptValue value = reduced(step.value);

            if (sizeOf(value) > MOST_VALUES)
            {
                fail("too much");
            }

            if (isNumber(value))
            {
                const auto variable = _variables.find(name);
                const bool isReal = variable != _variables.end() &&
                                    (variable->second.type == REAL || variable->second.type == POSITION_TYPE);

                if (variable != _variables.end() && value.isReal && !isReal)
                {
                    fail(step.target);
                }

                value.isReal = isReal;
            }

            if (isGames(name))
            {
                setGames(step, value, when);
                return;
            }

            if (!_isStart && isClock(step.target))
            {
                setClock(step, value, when);
                return;
            }

            if (_alignments.contains(name))
            {
                if (_isStart)
                {
                    _firstSides.insert_or_assign(name, value);
                    return;
                }

                const bool isGone = isNumber(value) && value.number == NO_SIDE;

                const double taken = _losses.contains(name) ? -INNER_SPHERE : INNER_SPHERE;

                // It is the player's then, or the enemy's: by the building's side, or in so many words.
                if (!isGone && !(isNumber(value) && value.number == taken) &&
                    (_losses.contains(name) || !value.isCall("objectside")))
                {
                    fail(std::format("{} = {}", name, textOf(value)));
                }

                add({.Act = MCEventAct::Switch, .Named = isGone ? goneName(name) : takenName(name)}, when, step.line);
                return;
            }

            ScriptValue place = step.target;
            std::ranges::transform(step.target.of, place.of.begin(),
                                   [this](const ScriptValue& at) { return reduced(at); });
            const std::string key = keyOf(place);

            const bool hasKept = anyIn(
                value, [this](const ScriptValue& one)
                { return (one.kind == Kind::Name || one.kind == Kind::Place) && isKept(one.word) && !isClock(one); });

            if (_isStart || !isKept(name))
            {
                if (hasKept && !_isStart && !isKept(name))
                {
                    throw NeedsKeeping{name};
                }

                _now.insert_or_assign(key, drawnBefore(drawnFor(value, saidOf(name), when, step.line)));
                return;
            }

            const std::string said = saidOf(name) + key.substr(name.size());

            if (isTruth(name))
            {
                // On and off would each draw for itself, and the others are read where a check has them.
                if (countOf(value, "random") > 0 || countOf(value, "getstrikes") > 0 || anyIn(value, isTick))
                {
                    fail(value);
                }

                const MCEventCondition so = conditionOf(value);
                const size_t after = _rules.size();

                for (const bool isOn : {true, false})
                {
                    std::vector<Rule::Asked> more = when;
                    const MCEventCondition is = isOn ? so : notOf(so);

                    if (isNever(is))
                    {
                        continue;
                    }

                    for (MCEventCondition& one : partsOfAll(is))
                    {
                        more.push_back({.ask = std::move(one), .after = after});
                    }

                    add({.Act = MCEventAct::Switch, .Named = said, .IsFirst = isOn}, more, step.line);
                }

                return;
            }

            if (isNumber(value))
            {
                add({.Act = MCEventAct::Counter,
                     .Named = said,
                     .Number = wholeOf(value, value.number),
                     .Change = MCCounterChange::Set},
                    when, step.line);
                return;
            }

            // "count = count + 1"
            if (value.kind == Kind::Two && (value.word == "+" || value.word == "-") &&
                (value.of[0].kind == Kind::Name || value.of[0].kind == Kind::Place) && keyOf(value.of[0]) == key &&
                isNumber(value.of[1]))
            {
                const double more = value.word == "+" ? value.of[1].number : -value.of[1].number;
                add({.Act = MCEventAct::Counter, .Named = said, .Number = wholeOf(value, more)}, when, step.line);
                return;
            }

            fail(std::format("{} = {}", textOf(step.target), textOf(value)));
        }

        /// <summary><paramref name="value"/> as a variable has it: chance has given the numbers in it.</summary>
        static ScriptValue drawnBefore(ScriptValue value)
        {
            value.word = value.isCall("random") ? std::string(DRAWN_BEFORE) : value.word;

            for (ScriptValue& one : value.of)
            {
                one = drawnBefore(std::move(one));
            }

            return value;
        }

        /// <summary>Has a variable note the time, or no longer: a switch says whether it does, and a timer since when.</summary>
        void setClock(const ScriptStep& step, const ScriptValue& value, const std::vector<Rule::Asked>& when)
        {
            const std::string said = saidOf(step.target.word);

            if (value.isName("gametime"))
            {
                add({.Act = MCEventAct::Switch, .Named = said}, when, step.line);
                add({.Act = MCEventAct::Timer, .Seconds = CLOCK, .Named = clockTimer(step.target.word)}, when,
                    step.line);
                return;
            }

            if (!isNumber(value) || value.number >= 0.0)
            {
                fail(value);
            }

            add({.Act = MCEventAct::Switch, .Named = said, .IsFirst = false}, when, step.line);
        }

        /// <summary>Cuts each such timer to the longest time that anything asks for.</summary>
        void shortenClocks()
        {
            for (const std::string& clock : _clocks)
            {
                const std::string timer = clockTimer(clock);
                _read.clocks.insert(timer);
                int32_t least = CLOCK;
                const auto each = [&timer](const auto& self, Conditions& asks, const auto& what) -> void
                {
                    for (MCEventCondition& ask : asks)
                    {
                        if (ask.Ask == MCEventAsk::Timer && ask.Event == timer)
                        {
                            what(ask);
                        }

                        self(self, ask.Among, what);
                    }
                };

                for (ScriptRule& rule : _read.passes)
                {
                    each(each, rule.when, [&least](MCEventCondition& ask) { least = (std::min)(least, ask.Seconds); });
                }

                for (ScriptRule& rule : _read.passes)
                {
                    each(each, rule.when, [least](MCEventCondition& ask) { ask.Seconds -= least; });

                    for (MCEventAction& act : rule.does)
                    {
                        act.Seconds -= act.Act == MCEventAct::Timer && act.Named == timer ? least : 0;
                    }
                }
            }
        }

        /// <summary>Sets what every mission's script has: the alarm, and what goes with an objective.</summary>
        void setGames(const ScriptStep& step, const ScriptValue& value, const std::vector<Rule::Asked>& when)
        {
            const std::string& name = step.target.word;
            const std::optional<bool> isTrue = truthOf(value);

            if (name == "generalalarm" && isTrue == true)
            {
                add({.Act = MCEventAct::Alarm, .IsSilent = true}, when, step.line);
                return;
            }

            if (name == "playgasound" && isTrue.has_value())
            {
                add({.Act = MCEventAct::Alarm, .IsFirst = *isTrue}, when, step.line);
                return;
            }

            if (name == "playerforcedead" && isTrue == true)
            {
                add({.Act = MCEventAct::End, .Ending = MCEventEnding::Lost}, when, step.line);
                return;
            }

            if (objectiveDecided(name).has_value() || name == "exittimerset" || name == "victorylevel")
            {
                return;
            }

            fail(std::format("{} = {}", name, textOf(value)));
        }

        void call(const ScriptStep& step, const std::vector<Rule::Asked>& when)
        {
            const ScriptValue& call = step.target;

            // "aPoint" is what it fills.
            if (call.isCall("getobjectposition") && call.of.size() == 2)
            {
                const ScriptValue part = reduced(call.of[0]);

                if (sizeOf(part) > MOST_VALUES)
                {
                    fail("too much");
                }

                // Of what isn't there, the place stays what it was; of a group, the game has none.
                if (isNumber(part) && !isCar(part) && !thingAt(placeOfPart(part), part).has_value())
                {
                    if (part.number < MCFirstUnitPartId)
                    {
                        fail(call);
                    }

                    return;
                }

                for (int32_t way = 0; way < 3; way++)
                {
                    _now.insert_or_assign(std::format("{}[{}]", call.of[1].word, way),
                                          ScriptValue{.kind = Kind::Call,
                                                      .word = std::string(POSITION),
                                                      .of = {part, ScriptValue::ofNumber(way)}});
                }

                return;
            }

            if (call.kind != Kind::Call)
            {
                fail(call);
            }

            ScriptValue with = call;
            const bool hasPoint = call.isCall("setrevealed");
            std::ranges::transform(call.of, with.of.begin(), [&](const ScriptValue& one)
                                   { return hasPoint && &one == &call.of.back() ? one : reduced(one); });

            // A name that the building has from the start.
            if (with.isCall("setbuildingname") && isFromStart(when) && with.of.size() == 2)
            {
                _read.labels.insert_or_assign(static_cast<int32_t>(numberAt(with, 0)),
                                              static_cast<int32_t>(numberAt(with, 1)));
                return;
            }

            std::vector<MCEventAction> acts = actsOf(with);

            // Which units may be captured by then, a check says, or a call that no longer lets one be.
            if (with.isCall("setcaptureable") && isUnit(with.of.front()))
            {
                const std::optional<std::string> unit = _world.unit(static_cast<int32_t>(with.of.front().number));
                _hasUnsurePrizes = _hasUnsurePrizes || !unit.has_value() || !_prizes.contains(*unit) ||
                                   !truthAt(with, 1) || !(_isStart ? when.empty() : isFromStart(when));
            }

            // How the mission ends, where the script says it in its own way.
            if (_wins.has_value() && acts.size() == 1 && acts.front().Act == MCEventAct::End)
            {
                const size_t after = _rules.size();

                // The script looks as the time to the end is over: what it looks at has to be decided by now.
                if (!isDecidedIn(*_wins, when))
                {
                    fail("what it does at the end of a pass");
                }

                for (const bool isWon : {true, false})
                {
                    std::vector<Rule::Asked> more = when;
                    more.push_back({.ask = isWon ? *_wins : notOf(*_wins), .after = after});
                    add({.Act = MCEventAct::End, .Ending = isWon ? MCEventEnding::Won : MCEventEnding::Lost}, more,
                        step.line);
                }

                return;
            }

            // What was captured gives its parts to the player as the event puts them in it.
            if (with.isCall("setsalvagestatus"))
            {
                if (_rules.empty())
                {
                    fail(with);
                }

                const auto isIn = [&](const MCEventAction& act)
                { return act.Act == MCEventAct::Salvage && act.Things == std::vector{prizeOf(with)}; };
                const std::vector<MCEventAction>& last = _rules.back().does;

                if (!truthAt(with, 1) || std::ranges::none_of(last, isIn))
                {
                    fail(with);
                }
            }

            for (MCEventAction& act : acts)
            {
                add(std::move(act), when, step.line);
            }
        }

        /// <summary>Whether all of <paramref name="when"/> is so in the first pass, by what the switches have then.</summary>
        bool isFromStart(const std::vector<Rule::Asked>& when) const
        {
            return std::ranges::all_of(when,
                                       [this](const Rule::Asked& asked)
                                       {
                                           const auto first = _read.initial.find(asked.ask.Event);
                                           const bool isOn = first != _read.initial.end() && first->second != 0;
                                           return asked.ask.Ask == MCEventAsk::Switch && asked.ask.IsDone == isOn;
                                       });
        }

        /// <summary>
        /// When a mission that ends is won, by what "ScenarioResult" gets in <paramref name="steps"/>; none where it gets
        /// nothing.
        /// </summary>
        std::optional<MCEventCondition> winsIn(const std::vector<ScriptStep>& steps) const
        {
            // PLAYER_WIN_SMALL and PLAYER_WIN_BIG are more: the game looks no further.
            constexpr double Draw = 3.0;
            std::optional<MCEventCondition> wins;

            for (const ScriptStep& step : steps)
            {
                if (step.kind == ScriptStep::Kind::Set && step.target.isName("scenarioresult"))
                {
                    const ScriptValue result = reduced(step.value);

                    if (!isNumber(result))
                    {
                        fail(result);
                    }

                    wins = result.number > Draw ? always() : never();
                    continue;
                }

                if (isSilent({step}) && step.kind == ScriptStep::Kind::Call)
                {
                    continue;
                }

                if (step.kind != ScriptStep::Kind::Check)
                {
                    fail("what it does at the end of a pass");
                }

                const std::optional<MCEventCondition> then = winsIn(step.then);
                const std::optional<MCEventCondition> otherwise = winsIn(step.otherwise);

                if (then.has_value() && otherwise.has_value() && *then == *otherwise)
                {
                    wins = then;
                }
                else if (then.has_value() && otherwise.has_value())
                {
                    const MCEventCondition ask = conditionOf(reduced(step.value));
                    wins = anyOf({allOf({ask, *then}), allOf({notOf(ask), *otherwise})});
                }
                else if (then.has_value() || otherwise.has_value())
                {
                    fail("a mission that ends without a result");
                }
            }

            return wins;
        }

        /// <summary>
        /// Reads the part after all else, "if ((ExitTimerSet) AND (CheckTimer(EXIT_TIMER) == 0.0)) then ...", which says
        /// whether the mission is won.
        /// </summary>
        void readEnding(const std::vector<ScriptStep>& ending)
        {
            if (ending.empty())
            {
                return;
            }

            const auto isExit = [this](const ScriptValue& value)
            {
                const bool isOver = value.isTwo("and") && value.of[1].isTwo("==") &&
                                    value.of[1].of[0].isCall("checktimer") && value.of[1].of[1].number == 0.0;
                return isOver && value.of[0].isName("exittimerset") && isExitTimer(value.of[1].of[0].of.front());
            };

            if (ending.size() != 1 || ending.front().kind != ScriptStep::Kind::Check || !isExit(ending.front().value) ||
                !ending.front().otherwise.empty())
            {
                fail("what it does at the end of a pass");
            }

            _wins = winsIn(ending.front().then);

            // The script asks as the mission is over, and an event as it ends it: what the objectives are is so by then.
            if (!_wins.has_value() || !goesByObjectives(*_wins))
            {
                fail("what it does at the end of a pass");
            }
        }

        /// <summary>
        /// Whether each objective that <paramref name="ask"/> asks for is decided when <paramref name="when"/> is so: that says
        /// so, or a rule before has decided it then.
        /// </summary>
        bool isDecidedIn(const MCEventCondition& ask, const std::vector<Rule::Asked>& when) const
        {
            if (!ask.Among.empty())
            {
                return std::ranges::all_of(ask.Among,
                                           [&](const MCEventCondition& one) { return isDecidedIn(one, when); });
            }

            if (ask.Ask != MCEventAsk::Objective)
            {
                return true;
            }

            Conditions known;
            std::ranges::transform(when, std::back_inserter(known), &Rule::Asked::ask);
            const Conditions undecided = {notOf({.Ask = MCEventAsk::Objective, .Number = ask.Number, .IsDone = true}),
                                          notOf({.Ask = MCEventAsk::Objective, .Number = ask.Number, .IsDone = false})};

            // "if (undecided) then fail it; endif;", just before.
            const auto decides = [&](const Rule& rule)
            {
                return std::ranges::any_of(rule.does, [&ask](const MCEventAction& act)
                                           { return act.Act == MCEventAct::Objective && act.Number == ask.Number; }) &&
                       std::ranges::all_of(
                           rule.when, [&](const Rule::Asked& one)
                           { return has(known, one.ask) || isNever(withKnown(notOf(one.ask), undecided)); });
            };

            return isNever(withKnown(allOf(known), undecided)) || std::ranges::any_of(_rules, decides);
        }

        static bool goesByObjectives(const MCEventCondition& ask)
        {
            return ask.Among.empty() ? ask.Ask == MCEventAsk::Objective || isAlways(ask) || isNever(ask)
                                     : std::ranges::all_of(ask.Among, goesByObjectives);
        }

        double numberAt(const ScriptValue& call, size_t place) const
        {
            if (place >= call.of.size() || !isNumber(call.of[place]))
            {
                fail(call);
            }

            return call.of[place].number;
        }

        bool truthAt(const ScriptValue& call, size_t place) const
        {
            const std::optional<bool> isTrue = place < call.of.size() ? truthOf(call.of[place]) : std::nullopt;

            if (!isTrue.has_value())
            {
                fail(call);
            }

            return *isTrue;
        }

        /// <summary>What <paramref name="call"/> does; nothing, to what isn't there.</summary>
        std::vector<MCEventAction> actsOf(const ScriptValue& call)
        {
            const std::string& name = call.word;

            // A save's script plays the music and ends the mission itself.
            if (name == "print" || name == "playdigitalmusic" || name == "setsalvagestatus")
            {
                return {};
            }

            if (name == "callstrikeex")
            {
                return strike(call);
            }

            if (name == "setsalvage")
            {
                const std::optional<std::string> part = _world.part(static_cast<int32_t>(numberAt(call, 1)));
                const auto count = static_cast<int32_t>(numberAt(call, 2));

                if (!part.has_value() || count < 1 || count > MCEventLimit::Salvage)
                {
                    fail(call);
                }

                return {{.Act = MCEventAct::Salvage,
                         .Things = {prizeOf(call)},
                         .Parts = {{.Name = *part, .Count = count}}}};
            }

            if (name == "setobjectivestatus")
            {
                constexpr double Success = 1.0;
                constexpr double Failed = 2.0;
                const double status = numberAt(call, 1);

                if (status != Success && status != Failed)
                {
                    fail(call);
                }

                // Until its voice is found (ScriptTranslator.cpp).
                return {{.Act = MCEventAct::Objective,
                         .Number = static_cast<int32_t>(numberAt(call, 0)) + 1,
                         .IsSilent = true,
                         .IsFirst = status == Success}};
            }

            if (name == "playbetty")
            {
                const double spoken = numberAt(call, 0);

                if (spoken < 0.0 || spoken > MCEventLimit::Spoken)
                {
                    fail(call);
                }

                const auto voice = std::ranges::find(MCEventWords::VoiceNumbers, static_cast<int32_t>(spoken));

                // Others go with an objective, whose own is spoken then.
                return {{.Act = MCEventAct::Voice,
                         .Number = voice != MCEventWords::VoiceNumbers.end()
                                       ? static_cast<int32_t>(voice - MCEventWords::VoiceNumbers.begin())
                                       : OTHER_VOICE,
                         .Spoken = voice != MCEventWords::VoiceNumbers.end() ? 0 : static_cast<int32_t>(spoken)}};
            }

            if (name == "settimer")
            {
                if (isExitTimer(call.of.front()))
                {
                    return {{.Act = MCEventAct::End, .Ending = MCEventEnding::ByObjectives}};
                }

                // The game takes a whole number for next to no time.
                if (numberAt(call, 1) < 0.0 || !call.of[1].isReal ||
                    (numberAt(call, 1) > 0.0 && std::lround(numberAt(call, 1)) == 0))
                {
                    fail(call);
                }

                return {{.Act = MCEventAct::Timer,
                         .Seconds = static_cast<int32_t>(std::lround(numberAt(call, 1))),
                         .Named = timerName(call.of.front())}};
            }

            if (name == "setobjectivepos")
            {
                return marker(call);
            }

            if (name == "setrevealed")
            {
                const double side = numberAt(call, 0);
                const auto within = static_cast<int32_t>(std::lround(numberAt(call, 1)));

                if (within < 1)
                {
                    return {};
                }

                const std::optional<MCEventThing> place = thingAt(placeOfArray(call.of[2]), call);

                if ((side != 1.0 && side != -1.0) || within > MCEventLimit::Within)
                {
                    fail(call);
                }

                return !place.has_value()
                           ? std::vector<MCEventAction>()
                           : std::vector<MCEventAction>{
                                 {.Act = MCEventAct::Reveal,
                                  .Things = {*place},
                                  .Team = side < 0.0 ? std::optional(MCEventForce::Second) : std::nullopt,
                                  .Within = within}};
            }

            if (name == "playsoundeffect")
            {
                return {{.Act = MCEventAct::Sound, .Number = static_cast<int32_t>(numberAt(call, 0))}};
            }

            // What a captured crate's commander gets is the player's: nobody else takes one.
            if (name == "addstrikes" && (call.of[0].isCall("objectcommander") || numberAt(call, 0) == 0.0))
            {
                // The event looks whether there is room.
                if (!_asksForRoom)
                {
                    fail(call);
                }

                constexpr int32_t ByChance = static_cast<int32_t>(MCEventWords::Supports.size()) - 1;
                const bool isByChance = call.of[1].isCall("random") || call.of[1].isCall(DRAW);
                const double kind = isByChance ? ByChance : numberAt(call, 1);
                const double many = numberAt(call, 2);

                if (kind < 0.0 || kind > ByChance || many < 1.0 || many > MCEventLimit::Strikes)
                {
                    fail(call);
                }

                return {{.Act = MCEventAct::Support,
                         .Number = static_cast<int32_t>(many),
                         .Support = static_cast<int32_t>(kind)}};
            }

            return actsOnParts(call);
        }

        /// <summary>The building or the vehicle that <paramref name="call"/> is about, first.</summary>
        MCEventThing prizeOf(const ScriptValue& call) const
        {
            const Who who = whoOf(call.of.front());

            if (!who.thing.has_value() && who.units.size() != 1)
            {
                fail(call);
            }

            return who.thing.has_value() ? *who.thing : MCEventThing{.Name = who.units.front()};
        }

        /// <summary>
        /// "x + (random(1800) - 900)": x, and how far from it; nothing far for a number alone.
        /// </summary>
        static std::pair<double, double> scattered(const ScriptValue& at)
        {
            if (isNumber(at))
            {
                return {at.number, 0.0};
            }

            const bool isBoth = at.isTwo("+") && isNumber(at.of[0]) && at.of[1].isTwo("-") &&
                                (at.of[1].of[0].isCall("random") || at.of[1].of[0].isCall(DRAWN_BEFORE)) &&
                                isNumber(at.of[1].of[0].of.front()) && isNumber(at.of[1].of[1]) &&
                                at.of[1].of[0].of.front().number == 2.0 * at.of[1].of[1].number;

            if (!isBoth)
            {
                fail(at);
            }

            return {at.of[0].number, at.of[1].of[1].number};
        }

        /// <summary>An artillery strike on a place, the enemy's or the map's own.</summary>
        std::vector<MCEventAction> strike(const ScriptValue& call)
        {
            constexpr double Large = 507.0;
            constexpr double Small = 508.0;
            constexpr double UsualDelay = 3.0;
            constexpr double Meters = 0.2;
            constexpr size_t Given = 7;
            const double kind = numberAt(call, 0);
            const double target = numberAt(call, 1);

            if (call.of.size() != Given || (kind != Large && kind != Small) || target != -1.0 || !truthAt(call, 5))
            {
                fail(call);
            }

            const auto [x, across] = scattered(call.of[2]);
            const auto [y, farAcross] = scattered(call.of[3]);
            const std::optional<MCEventThing> place = _world.place(x, y);
            // An event counts whole seconds, and the game has none fall before the usual time.
            const double given = std::round(numberAt(call, 6));
            const double delay = given < MCEventLimit::SoonestStrike ? UsualDelay : given;

            if (!place.has_value() || across != farAcross || given < 0.0 || delay > MCEventLimit::StrikeDelay)
            {
                fail(call);
            }

            return {{.Act = MCEventAct::Strike,
                     .Seconds = delay == UsualDelay ? 0 : static_cast<int32_t>(delay),
                     .Things = {*place},
                     .Team = MCEventForce::Second,
                     .Number = static_cast<int32_t>(std::lround(across * Meters)),
                     .IsFirst = kind == Large}};
        }

        std::vector<MCEventAction> marker(const ScriptValue& call)
        {
            const Spot spot = placeOf(call.of[1], call.of[2]);
            MCEventAction act = {.Act = MCEventAct::Marker, .Number = static_cast<int32_t>(numberAt(call, 0)) + 1};

            if (spot.part.has_value() && isCar(ScriptValue::ofNumber(*spot.part)))
            {
                act.Train = trainOfEngine(ScriptValue::ofNumber(*spot.part));
                act.Team = 0;
                return {act};
            }

            if (!spot.part.has_value() || *spot.part >= MCFirstStructurePartId)
            {
                const std::optional<MCEventThing> place = thingAt(spot, call);

                if (!place.has_value())
                {
                    return {};
                }

                act.At = place->Cell.has_value() ? place->Cell : _world.cellOf(*spot.part);
                act.Team = 0;
                return {act};
            }

            const std::optional<std::string> unit = _world.unit(*spot.part);

            if (!unit.has_value())
            {
                return {};
            }

            act.Named = *unit;
            act.Team = 0;
            return {act};
        }

        /// <summary>What is done to a building, a unit or a train, the first number.</summary>
        std::vector<MCEventAction> actsOnParts(const ScriptValue& call)
        {
            const std::string& name = call.word;
            MCEventAction act;
            bool isOfUnits = false;

            if (name == "settrainspeed")
            {
                // A train that hardly moves isn't one that stands.
                if (numberAt(call, 1) != std::round(numberAt(call, 1)))
                {
                    fail(call);
                }

                return {{.Act = MCEventAct::TrainSpeed,
                         .Number = static_cast<int32_t>(std::lround(numberAt(call, 1))),
                         .Train = trainOf(call.of.front())}};
            }

            constexpr std::array<std::string_view, 12> Known = {
                "setobjectactive", "objectcreate",    "objectchangesides", "setpotentialcontact",
                "setcaptureable",  "setobjectdamage", "setanimation",      "lockgateopen",
                "lockgateclosed",  "releasegatelock", "removemechbay",     "removevehiclebay"};

            if (!std::ranges::contains(Known, std::string_view(name)))
            {
                fail(call);
            }

            const Who who = whoOf(call.of.front());

            // The player's own are awake and on the map, and the game brings in one by its own number alone.
            if (who.isNobody() ||
                (who.isPlayers && (name == "objectcreate" || (name == "setobjectactive" && truthAt(call, 1)))) ||
                (name == "objectcreate" && !who.isOne))
            {
                return {};
            }

            if (who.isPlayers)
            {
                fail(call);
            }

            const bool isBuilding = who.thing.has_value();

            if (name == "setobjectactive")
            {
                const bool isOn = truthAt(call, 1);
                isOfUnits = !isBuilding;

                // Of a group, the game stops at the first that is awake.
                if (isOfUnits && (!isOn || !who.isOne))
                {
                    fail(call);
                }

                act = {.Act = isBuilding ? MCEventAct::Power : MCEventAct::Wake, .IsFirst = isOn};
            }
            else if (name == "objectcreate")
            {
                act = {.Act = MCEventAct::BringIn,
                       .IsSilent = who.isOne && _world.isAsleep(static_cast<int32_t>(call.of.front().number))};
                isOfUnits = true;
            }
            else if (name == "objectchangesides")
            {
                const double side = numberAt(call, 1);

                if (side != 0.0 && side != INNER_SPHERE && side != -INNER_SPHERE)
                {
                    fail(call);
                }

                // Unseen, until the script says that it's a contact (Translator::tidy).
                act = {.Act = MCEventAct::Side,
                       .IsSilent = side != 0.0,
                       .Side = side == 0.0            ? MCMapSide::Neutral
                               : side == INNER_SPHERE ? MCMapSide::Team1
                                                      : MCMapSide::Team2};
            }
            else if (name == "setpotentialcontact")
            {
                constexpr double OnSensors = 1.0;
                constexpr double Seen = 2.0;

                if (numberAt(call, 1) != 0.0 && numberAt(call, 1) != OnSensors && numberAt(call, 1) != Seen)
                {
                    fail(call);
                }

                act = {.Act = MCEventAct::Contact,
                       .OnSensors = numberAt(call, 1) == OnSensors,
                       .IsFirst = numberAt(call, 1) != 0.0};
            }
            else if (name == "setcaptureable")
            {
                act = {.Act = MCEventAct::Capture, .IsFirst = truthAt(call, 1)};

                if (!isBuilding)
                {
                    act.Things = {prizeOf(call)};
                    return {act};
                }
            }
            else if (name == "setobjectdamage")
            {
                const auto percent = static_cast<int32_t>(numberAt(call, 1));

                // It does nothing to a gate.
                if (isBuilding && _world.isGate(static_cast<int32_t>(call.of.front().number)))
                {
                    return {};
                }

                act = percent >= PERCENT ? MCEventAction{.Act = MCEventAct::Destroy}
                                         : MCEventAction{.Act = MCEventAct::Damage, .Number = percent};
            }
            else if (name == "setanimation" && numberAt(call, 1) == 0.0)
            {
                const ScriptValue& picture = call.of.back();
                const bool isCounted = picture.kind == Kind::Name && isKept(picture.word) && !isTruth(picture.word);
                act = {.Act = MCEventAct::Animation,
                       .Named = isCounted ? saidOf(picture.word) : "",
                       .Number = isCounted ? 0 : static_cast<int32_t>(numberAt(call, 2))};
            }
            else if (name == "lockgateopen" || name == "lockgateclosed" || name == "releasegatelock")
            {
                if (isBuilding && who.thing->Cell.has_value())
                {
                    return {};
                }

                act = {.Act = MCEventAct::Gate,
                       .Gate = name == "lockgateopen"     ? MCGateState::Open
                               : name == "lockgateclosed" ? MCGateState::Closed
                                                          : MCGateState::Free};
            }
            else if (name == "removemechbay" || name == "removevehiclebay")
            {
                act = {.Act = MCEventAct::CloseBay};
            }
            else
            {
                fail(call);
            }

            if (isOfUnits == isBuilding || (isOfUnits && who.units.empty()))
            {
                fail(call);
            }

            if (isBuilding)
            {
                act.Things = {*who.thing};
            }
            else
            {
                act.Units = who.units;
            }

            return {act};
        }

        // The rules of one statement, in an order in which each asks what is so as the script's does.

        /// <summary>One statement's rules, and what each of them is known to wait for, by its place.</summary>
        struct Statement
        {
            const std::vector<Rule>& rules;
            const Conditions& known;
            int32_t looks = 0;
        };

        /// <summary>
        /// What <paramref name="ask"/>, asked after the first <paramref name="after"/> rules, is of the statement's start.
        /// </summary>
        static MCEventCondition atStart(const MCEventCondition& ask, size_t after, Statement& of)
        {
            if (!ask.Among.empty())
            {
                Conditions parts;
                std::ranges::transform(ask.Among, std::back_inserter(parts),
                                       [&](const MCEventCondition& one) { return atStart(one, after, of); });
                return ask.Ask == MCEventAsk::Not     ? notOf(parts.front())
                       : ask.Ask == MCEventAsk::AllOf ? allOf(parts)
                                                      : anyOf(parts);
            }

            const std::set<std::string> names = statesIn(ask);

            for (size_t rule = after; !names.empty() && rule > 0; rule--)
            {
                if (++of.looks > MOST_LOOKS)
                {
                    fail("too much");
                }

                const Rule& before = of.rules[rule - 1];
                const auto isAsked = [&names](const MCEventAction& act) { return isSetBy(act, names); };

                if (std::ranges::none_of(before.does, isAsked))
                {
                    continue;
                }

                // What chance gives is there for whoever asks after it (ordered).
                if (std::ranges::any_of(before.does,
                                        [&](const MCEventAction& act) { return isAsked(act) && isDraw(act); }))
                {
                    return ask;
                }

                if (!std::ranges::all_of(before.does,
                                         [&](const MCEventAction& act) { return !isAsked(act) || isToldAfter(act); }))
                {
                    fail(std::format("a check of what line {} changes", before.line));
                }

                // The last to set it says what it is, or how much more it is than before; were it not done, those before it do.
                const MCEventCondition& done = of.known[rule - 1];

                if (isNever(done))
                {
                    continue;
                }

                const MCEventCondition is = atStart(afterRule(before, ask), rule - 1, of);

                if (isAlways(done))
                {
                    return is;
                }

                const MCEventCondition start =
                    anyOf({allOf({done, is}), allOf({notOf(done), atStart(ask, rule - 1, of)})});

                if (sizeOf(start) > MOST_ASKS)
                {
                    fail("too much");
                }

                return start;
            }

            return ask;
        }

        /// <summary>
        /// What of the mission <paramref name="act"/> changes. A script sounds the alarm, and stops the sound, apart from
        /// raising it.
        /// </summary>
        static std::set<std::string> changedBy(const MCEventAction& act)
        {
            return act.Act == MCEventAct::Alarm && !act.IsSilent ? std::set<std::string>() : statesSetBy(act);
        }

        static bool isSetBy(const MCEventAction& act, const std::set<std::string>& states)
        {
            return std::ranges::any_of(changedBy(act),
                                       [&states](const std::string& state) { return states.contains(state); });
        }

        /// <summary>Whether it is known what is so after <paramref name="act"/>, by what was so before it.</summary>
        static bool isToldAfter(const MCEventAction& act)
        {
            return !nameSetBy(act).empty() || (act.Act == MCEventAct::Alarm && act.IsSilent);
        }

        static bool isDraw(const MCEventAction& act)
        {
            return act.Act == MCEventAct::Counter && act.Change == MCCounterChange::ByChance;
        }

        static bool isSetIn(const Rule& rule, const std::set<std::string>& names)
        {
            return std::ranges::any_of(rule.does, [&names](const MCEventAction& act)
                                       { return !isDraw(act) && isSetBy(act, names); });
        }

        /// <summary>Whether <paramref name="second"/> goes by a number that chance gives in <paramref name="first"/>.</summary>
        static bool isDrawnIn(const Rule& first, const Rule& second)
        {
            return std::ranges::any_of(
                first.does,
                [&second](const MCEventAction& act)
                {
                    return isDraw(act) && std::ranges::any_of(second.when, [&act](const Rule::Asked& asked)
                                                              { return namesIn(asked.ask).contains(act.Named); });
                });
        }

        /// <summary>
        /// Whether all that <paramref name="second"/> does is what <paramref name="first"/> does too, and once is enough: an
        /// objective that is lost for two reasons at once is lost, and a switch that goes on twice is on.
        /// </summary>
        static bool isRepeat(const Rule& first, const Rule& second)
        {
            return std::ranges::all_of(
                second.does,
                [&first](const MCEventAction& act)
                {
                    if (act.Act == MCEventAct::Objective)
                    {
                        return std::ranges::any_of(
                            first.does, [&act](const MCEventAction& one)
                            { return one.Act == act.Act && one.Number == act.Number && one.IsFirst == act.IsFirst; });
                    }

                    constexpr std::array<MCEventAct, 7> Lasting = {
                        MCEventAct::Switch, MCEventAct::Wake,    MCEventAct::Power,  MCEventAct::Gate,
                        MCEventAct::Side,   MCEventAct::Contact, MCEventAct::Capture};
                    const bool isSet = std::ranges::contains(Lasting, act.Act) ||
                                       (act.Act == MCEventAct::Counter && act.Change == MCCounterChange::Set);
                    return act.Act == MCEventAct::Voice || (isSet && std::ranges::contains(first.does, act));
                });
        }

        /// <summary>
        /// Whether <paramref name="first"/> and <paramref name="second"/> never go together: what each asks at one moment
        /// can't both be so, as in the two parts of an "if".
        /// </summary>
        static bool isEitherOr(const Rule& first, const Rule& second)
        {
            return std::ranges::any_of(first.when,
                                       [&](const Rule::Asked& asked)
                                       {
                                           const auto askedThen = [&asked](const Rule& rule)
                                           {
                                               Conditions asks;

                                               for (const Rule::Asked& one : rule.when)
                                               {
                                                   if (one.after == asked.after)
                                                   {
                                                       asks.push_back(one.ask);
                                                   }
                                               }

                                               return asks;
                                           };

                                           return isNever(withKnown(allOf(askedThen(second)), askedThen(first)));
                                       });
        }

        static Conditions asksOf(const Rule& rule)
        {
            Conditions asks;
            std::ranges::transform(rule.when, std::back_inserter(asks), &Rule::Asked::ask);
            return asks;
        }

        /// <summary>
        /// Whether <paramref name="ask"/>, of a gate, is as so after <paramref name="done"/>: that keeps it as it was.
        /// </summary>
        static bool isKeptSo(const Rule& done, const MCEventCondition& ask)
        {
            const bool isNot = ask.Ask == MCEventAsk::Not;
            const MCEventCondition& gate = isNot ? ask.Among.front() : ask;

            if (gate.Ask != MCEventAsk::Gate)
            {
                return false;
            }

            const MCGateState as = gate.IsDone != isNot ? MCGateState::Open : MCGateState::Closed;
            return std::ranges::all_of(
                done.does,
                [&](const MCEventAction& act)
                {
                    const bool isOf = std::ranges::any_of(gate.Things, [&act](const MCEventThing& one)
                                                          { return std::ranges::contains(act.Things, one); });
                    return !isOf || (act.Act == MCEventAct::Gate
                                         ? act.Gate == as
                                         : act.Act != MCEventAct::Destroy && act.Act != MCEventAct::Damage);
                });
        }

        /// <summary>
        /// Whether <paramref name="other"/>, which never goes with <paramref name="done"/>, can't happen after it in the same
        /// moment either.
        /// </summary>
        static bool isOverAfter(const Rule& done, const Rule& other)
        {
            const std::set<std::string> names = namesSetBy(done);
            Conditions known = asksOf(done);
            std::erase_if(known,
                          [&](const MCEventCondition& ask)
                          {
                              return !isKeptSo(done, ask) &&
                                     std::ranges::any_of(statesIn(ask), [&names](const std::string& name)
                                                         { return names.contains(name); });
                          });
            return isNever(withKnown(afterRule(done, allOf(asksOf(other))), known));
        }

        /// <summary>
        /// Whether all that <paramref name="first"/> does is decide objectives that <paramref name="second"/> decides
        /// otherwise.
        /// </summary>
        static bool isOutdone(const Rule& first, const Rule& second)
        {
            return std::ranges::all_of(first.does,
                                       [&second](const MCEventAction& act)
                                       {
                                           return act.Act == MCEventAct::Objective &&
                                                  std::ranges::any_of(second.does,
                                                                      [&act](const MCEventAction& other)
                                                                      {
                                                                          return other.Act == act.Act &&
                                                                                 other.Number == act.Number &&
                                                                                 other.IsFirst != act.IsFirst;
                                                                      });
                                       });
        }

        /// <summary>
        /// The order in which each of <paramref name="rules"/> can ask just what the script asks, when it asks it: after what
        /// comes before that in the script, and before the rest. None when there isn't one.
        /// </summary>
        static std::optional<std::vector<size_t>> asInScript(const std::vector<Rule>& rules)
        {
            const size_t count = rules.size();
            std::vector<std::vector<bool>> isBefore(count, std::vector<bool>(count, false));

            for (size_t second = 1; second < count; second++)
            {
                for (size_t first = 0; first < second; first++)
                {
                    if (isRepeat(rules[first], rules[second]) && isRepeat(rules[second], rules[first]))
                    {
                        continue;
                    }

                    if (isEitherOr(rules[first], rules[second]))
                    {
                        isBefore[first][second] = !isOverAfter(rules[second], rules[first]);
                        isBefore[second][first] = !isOverAfter(rules[first], rules[second]);
                        continue;
                    }

                    const std::set<std::string> firstSets = namesSetBy(rules[first]);
                    const std::set<std::string> secondSets = namesSetBy(rules[second]);
                    // Whether one asks what the other, which sets these, changes: not what that asks too and keeps so.
                    const auto asks =
                        [](const Rule& rule, const Rule& other, const std::set<std::string>& names, const auto& isWhere)
                    {
                        return std::ranges::any_of(
                            rule.when,
                            [&](const Rule::Asked& asked)
                            {
                                return isWhere(asked.after) &&
                                       !(has(asksOf(other), asked.ask) && isKeptSo(other, asked.ask)) &&
                                       std::ranges::any_of(statesIn(asked.ask), [&names](const std::string& name)
                                                           { return names.contains(name); });
                            });
                    };

                    // The script's last word on an objective stands; an event's first does. So the second goes first, where
                    // it would go in the same pass.
                    if (isOutdone(rules[first], rules[second]) &&
                        !asks(rules[second], rules[first], firstSets, [first](size_t after) { return after > first; }))
                    {
                        std::set<std::string> others = secondSets;
                        std::ranges::for_each(firstSets, [&others](const std::string& name) { others.erase(name); });
                        isBefore[second][first] = true;
                        isBefore[first][second] =
                            asks(rules[first], rules[second], others, [](size_t) { return true; });
                        continue;
                    }

                    const auto reads = [](const Rule& rule, const std::set<std::string>& names)
                    {
                        return std::ranges::any_of(
                            rule.does, [&names](const MCEventAction& act)
                            { return !nameReadBy(act).empty() && names.contains(nameReadBy(act)); });
                    };

                    isBefore[first][second] =
                        asks(rules[second], rules[first], firstSets, [first](size_t after) { return after > first; }) ||
                        asks(rules[first], rules[second], secondSets, [](size_t) { return true; }) ||
                        reads(rules[second], firstSets) || reads(rules[first], secondSets) ||
                        isOverridden(rules[first], rules[second]);
                    isBefore[second][first] =
                        asks(rules[second], rules[first], firstSets, [first](size_t after) { return after <= first; });
                }
            }

            return inOrder(isBefore);
        }

        /// <summary>The places of some rules in an order that keeps what has to come before what; none for a circle.</summary>
        static std::optional<std::vector<size_t>> inOrder(const std::vector<std::vector<bool>>& isBefore)
        {
            const size_t count = isBefore.size();
            std::vector<size_t> order;
            std::vector<bool> isPut(count, false);

            while (order.size() < count)
            {
                size_t next = 0;

                while (next < count && (isPut[next] || std::ranges::any_of(
                                                           std::views::iota(size_t{0}, count), [&](size_t other)
                                                           { return !isPut[other] && isBefore[other][next]; })))
                {
                    next++;
                }

                if (next == count)
                {
                    return std::nullopt;
                }

                isPut[next] = true;
                order.push_back(next);
            }

            return order;
        }

        /// <summary>
        /// <paramref name="rules"/>, each of which first does what no other asks for, and apart from that what others do.
        /// </summary>
        static std::vector<Rule> apart(const std::vector<Rule>& rules)
        {
            std::vector<Rule> parts;
            std::vector<size_t> places;

            for (const Rule& rule : rules)
            {
                places.push_back(parts.size());

                // Two would be drawn apart.
                if (std::ranges::any_of(rule.when, hasChance, &Rule::Asked::ask))
                {
                    parts.push_back(rule);
                    continue;
                }

                for (const bool isNamed : {false, true})
                {
                    Rule part{.when = rule.when, .line = rule.line};
                    std::ranges::copy_if(rule.does, std::back_inserter(part.does), [isNamed](const MCEventAction& act)
                                         { return isNamed == !nameSetBy(act).empty(); });

                    if (!part.does.empty())
                    {
                        parts.push_back(std::move(part));
                    }
                }
            }

            places.push_back(parts.size());

            for (Rule& part : parts)
            {
                std::ranges::for_each(part.when, [&places](Rule::Asked& asked) { asked.after = places[asked.after]; });
            }

            return parts;
        }

        /// <summary>The rules of one check, in an order in which events can be them.</summary>
        std::vector<ScriptRule> ordered(std::vector<Rule> rules) const
        {
            if (rules.size() > MOST_RULES)
            {
                fail("too much");
            }

            std::ranges::for_each(rules, [this](Rule& rule) { giveVoices(rule.does, _world.objectives); });

            const auto asRead = [](const std::vector<Rule>& some, const std::vector<size_t>& order)
            {
                std::vector<ScriptRule> read;

                for (const size_t one : order)
                {
                    Conditions when;
                    std::ranges::transform(some[one].when, std::back_inserter(when), &Rule::Asked::ask);

                    if (const MCEventCondition all = allOf(when); !isNever(all))
                    {
                        read.push_back(
                            {.when = withoutRepeats(partsOfAll(all)), .does = some[one].does, .line = some[one].line});
                    }
                }

                return read;
            };

            if (const std::optional<std::vector<size_t>> order = asInScript(rules); order.has_value())
            {
                return asRead(rules, *order);
            }

            const std::vector<Rule> parts = apart(rules);

            if (const std::optional<std::vector<size_t>> order = asInScript(parts); order.has_value())
            {
                return asRead(parts, *order);
            }

            return workedOut(std::move(rules));
        }

        /// <summary>What is left of <paramref name="ask"/> after <paramref name="rule"/>, where all of its own was so.</summary>
        static MCEventCondition afterRule(const Rule& rule, MCEventCondition ask)
        {
            for (auto act = rule.does.rbegin(); act != rule.does.rend(); ++act)
            {
                ask = ScriptConditions::after(*act, ask);
            }

            return ask;
        }

        static bool addsToAny(const Rule& rule, const std::set<std::string>& names)
        {
            return std::ranges::any_of(rule.does,
                                       [&names](const MCEventAction& act)
                                       {
                                           return act.Act == MCEventAct::Counter &&
                                                  act.Change == MCCounterChange::Add && names.contains(act.Named);
                                       });
        }

        /// <summary>Whether the two are never so at once.</summary>
        static bool isNeverBoth(const MCEventCondition& one, const MCEventCondition& other)
        {
            return isNever(allOf({one, other})) || isNever(withKnown(one, partsOfAll(other))) ||
                   isNever(withKnown(other, partsOfAll(one)));
        }

        /// <summary>Whether <paramref name="first"/> before <paramref name="second"/> leaves what that one asks as it was.</summary>
        static bool isHarmless(const Rule& first, const MCEventCondition& firstAsks, const MCEventCondition& secondAsks)
        {
            const std::set<std::string> names = statesIn(secondAsks);

            if (!isSetIn(first, names))
            {
                return true;
            }

            const Conditions known = partsOfAll(firstAsks);
            const bool isUntold = std::ranges::any_of(first.does, [&names](const MCEventAction& act)
                                                      { return isSetBy(act, names) && !isToldAfter(act); });

            if (isUntold || addsToAny(first, names))
            {
                // The first may be what makes the other so: what keeps them apart has to be so after it too.
                Conditions left = partsOfAll(secondAsks);
                std::erase_if(left, [&first](const MCEventCondition& ask) { return isSetIn(first, statesIn(ask)); });
                return isNeverBoth(firstAsks, secondAsks) &&
                       (isNeverBoth(firstAsks, allOf(left)) ||
                        (!isUntold && isNever(withKnown(afterRule(first, secondAsks), known))));
            }

            return isSame(withKnown(secondAsks, known), withKnown(afterRule(first, secondAsks), known));
        }

        /// <summary>Whether doing <paramref name="second"/> first and <paramref name="first"/> after ends otherwise.</summary>
        static bool isOverridden(const Rule& first, const Rule& second)
        {
            const auto clash = [](const MCEventAction& a, const MCEventAction& b)
            {
                if (const std::string name = nameSetBy(a); !name.empty() && name == nameSetBy(b))
                {
                    return a != b;
                }

                const bool isAlarm = a.Act == MCEventAct::Alarm && b.Act == MCEventAct::Alarm;
                const bool isSameThing =
                    a.Act == b.Act && (std::ranges::any_of(a.Things, [&b](const MCEventThing& one)
                                                           { return std::ranges::contains(b.Things, one); }) ||
                                       (a.Act == MCEventAct::Marker && a.Number == b.Number));

                if (!isAlarm && !isSameThing)
                {
                    return false;
                }

                return a.IsFirst != b.IsFirst || a.Side != b.Side || a.Number != b.Number || a.Gate != b.Gate ||
                       (a.Act == MCEventAct::Marker && (a.At != b.At || a.Named != b.Named));
            };

            return std::ranges::any_of(
                first.does, [&](const MCEventAction& a)
                { return std::ranges::any_of(second.does, [&](const MCEventAction& b) { return clash(a, b); }); });
        }

        static std::set<std::string> namesSetBy(const Rule& rule)
        {
            std::set<std::string> names;
            std::ranges::for_each(rule.does, [&names](const MCEventAction& act) { names.merge(changedBy(act)); });
            return names;
        }

        /// <summary>
        /// The rules of one check, some of which ask what is so before others change it, and in part after: what they ask is
        /// worked out for the check's start.
        /// </summary>
        static std::vector<ScriptRule> workedOut(std::vector<Rule> rules)
        {
            std::vector<MCEventCondition> asks;
            Statement statement{.rules = rules, .known = asks};

            for (const Rule& rule : rules)
            {
                Conditions all;
                std::ranges::transform(rule.when, std::back_inserter(all), [&](const Rule::Asked& asked)
                                       { return atStart(asked.ask, asked.after, statement); });
                asks.push_back(allOf(all));

                if (sizeOf(asks.back()) > MOST_ASKS)
                {
                    fail("too much");
                }
            }

            const size_t count = rules.size();
            // Whether one has to come before another, by their places in the script.
            std::vector<std::vector<bool>> isBefore(count, std::vector<bool>(count, false));

            for (size_t first = 0; first < count; first++)
            {
                for (size_t second = first + 1; second < count; second++)
                {
                    if (isNever(asks[first]) || isNever(asks[second]))
                    {
                        continue;
                    }

                    if (isDrawnIn(rules[first], rules[second]))
                    {
                        isBefore[first][second] = true;
                        continue;
                    }

                    if (isRepeat(rules[first], rules[second]) && isRepeat(rules[second], rules[first]))
                    {
                        continue;
                    }

                    const bool canStay = isHarmless(rules[first], asks[first], asks[second]);
                    const bool isOver =
                        isOverridden(rules[first], rules[second]) && !isNeverBoth(asks[first], asks[second]);
                    std::set<std::string> left;
                    std::ranges::set_difference(namesSetBy(rules[first]), namesSetBy(rules[second]),
                                                std::inserter(left, left.end()));
                    const bool canSwap = (isHarmless(rules[second], asks[second], asks[first]) && !isOver) ||
                                         (left.empty() && isNever(withKnown(afterRule(rules[second], asks[first]),
                                                                            partsOfAll(asks[second]))));

                    if (!canStay && !canSwap)
                    {
                        fail(std::format("two parts of a check that change what the other asks: lines {} and {}",
                                         rules[first].line, rules[second].line));
                    }

                    isBefore[first][second] = !canSwap;
                    isBefore[second][first] = !canStay;
                }
            }

            const std::optional<std::vector<size_t>> order = inOrder(isBefore);

            if (!order.has_value())
            {
                fail("parts of a check that go round in a circle");
            }

            std::vector<size_t> place(count, count);

            for (size_t i = 0; i < count; i++)
            {
                place[(*order)[i]] = i;
            }

            std::vector<ScriptRule> read;

            for (const size_t one : *order)
            {
                const Rule& rule = rules[one];
                Conditions when;

                for (const Rule::Asked& asked : rule.when)
                {
                    const std::set<std::string> names = statesIn(asked.ask);
                    const auto isAsAsked = [&](size_t other)
                    {
                        return other == one || !isSetIn(rules[other], names) ||
                               (other < asked.after) == (place[other] < place[one]);
                    };

                    const bool isRaw = std::ranges::all_of(std::views::iota(size_t{0}, count), isAsAsked);
                    when.push_back(isRaw ? asked.ask : atStart(asked.ask, asked.after, statement));
                }

                const MCEventCondition all = allOf(when);

                if (!isNever(all) && !isNever(asks[one]))
                {
                    read.push_back({.when = withoutRepeats(partsOfAll(all)), .does = rule.does, .line = rule.line});
                }
            }

            return read;
        }

        /// <summary><paramref name="asks"/> without what the others of them say.</summary>
        static Conditions withoutRepeats(Conditions asks)
        {
            for (size_t i = 0; i < asks.size();)
            {
                Conditions others = asks;
                others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
                const MCEventCondition left = withKnown(asks[i], others);

                if (left == asks[i])
                {
                    i++;
                    continue;
                }

                const Conditions parts = partsOfAll(left);
                asks.erase(asks.begin() + static_cast<std::ptrdiff_t>(i));
                asks.insert(asks.begin() + static_cast<std::ptrdiff_t>(i), parts.begin(), parts.end());
            }

            return asks;
        }

        const ScriptWorld& _world;
        const std::set<std::string>& _keptOnes;
        std::map<std::string, ScriptVariable> _variables;
        std::vector<ScriptStep> _startSteps;
        std::vector<ScriptStep> _passSteps;
        int32_t _turns = 0;
        std::set<std::string> _setInStart;
        std::set<std::string> _setInPasses;
        std::set<std::string> _early;
        std::set<std::string> _alignments;
        /// <summary>Those of them whose building is the player's, until the enemy takes it.</summary>
        std::set<std::string> _losses;
        /// <summary>What they have at the start: whose each building is then.</summary>
        std::map<std::string, ScriptValue> _firstSides;
        mutable std::set<std::string> _timers;
        /// <summary>The counters that chance gives a number.</summary>
        std::set<std::string> _draws;
        /// <summary>The units that may be captured at some time, and each one's force.</summary>
        std::map<std::string, int32_t> _prizes;
        /// <summary>
        /// Whether some may be captured only from some time on, or no longer, or that <see cref="_prizes"/> doesn't know of,
        /// and whether the script asks how many of them are lost.
        /// </summary>
        bool _hasUnsurePrizes = false;
        mutable bool _asksOfPrizes = false;
        /// <summary>Whether what is read is done only while the player has room for the strikes that it gives.</summary>
        bool _asksForRoom = false;
        /// <summary>What the script's variables have where it is being read, by name and place: "apoint[0]".</summary>
        std::map<std::string, ScriptValue> _now;
        /// <summary>What they have after the start.</summary>
        std::map<std::string, ScriptValue> _started;
        /// <summary>The variables that note the time: "started = gametime".</summary>
        std::set<std::string> _clocks;
        /// <summary>The list that has all of the player's units, "getUnitMates(PLAYER_FORCE, teamlist)".</summary>
        std::string _mates;
        /// <summary>What the passes give to another side than the player's, and whether some of it has no number.</summary>
        std::set<double> _given;
        bool _isGivenAny = false;
        /// <summary>What is asked where the script plays the game's own music.</summary>
        std::vector<std::vector<Rule::Asked>> _usualMusic;
        int32_t _steps = 0;
        size_t _acts = 0;
        /// <summary>The line being read, for a reason why it can't be.</summary>
        size_t _line = 0;
        std::vector<Rule> _rules;
        /// <summary>When the mission is won once it ends, where the script says so itself.</summary>
        std::optional<MCEventCondition> _wins;
        bool _isStart = false;
        /// <summary>Whether what is read now is only done while the mission isn't won.</summary>
        bool _isUnlessWon = false;
        int32_t _asksOfAny = 0;
        ScriptRules _read;
    };
}

void giveVoices(std::vector<MCEventAction>& does, const std::vector<ScriptWorld::Objective>& objectives)
{
    // What the events say of an objective by themselves, as places among the game's voices.
    enum Usual : int32_t
    {
        Complete,
        Failed,
        SecondaryFailed
    };

    const auto usualOf = [&objectives](const MCEventAction& decided)
    {
        const auto place = static_cast<size_t>(decided.Number) - 1;
        const bool isPrimary = place >= objectives.size() || objectives[place].isPrimary;
        return decided.IsFirst ? Complete : isPrimary ? Failed : SecondaryFailed;
    };

    const auto isDecision = [](const MCEventAction& act) { return act.Act == MCEventAct::Objective; };
    std::vector<MCEventAction> each;

    for (MCEventAction& act : does)
    {
        const auto before = std::ranges::find_if(each, [&](const MCEventAction& one)
                                                 { return isDecision(one) && one.Number == act.Number; });

        if (!isDecision(act) || before == each.end())
        {
            each.push_back(std::move(act));
        }
    }

    does = std::move(each);
    const bool isOne = std::ranges::count_if(does, isDecision) == 1;

    for (auto decided = std::ranges::find_if(does, isDecision); decided != does.end();)
    {
        const auto next = std::find_if(decided + 1, does.end(), isDecision);
        const auto last = isOne ? does.end() : next;
        // Each cuts the one before it short: the last is heard.
        const auto voices = std::ranges::subrange(isOne ? does.begin() : decided + 1, last) | std::views::reverse;

        if (const auto voice = std::ranges::find_if(voices, isVoiceForObjective); voice != voices.end())
        {
            decided->Spoken = voice->Number == OTHER_VOICE ? voice->Spoken
                              : voice->Number == usualOf(*decided)
                                  ? 0
                                  : MCEventWords::VoiceNumbers[static_cast<size_t>(voice->Number)];
            decided->IsSilent = false;
        }

        decided = next;
    }

    if (std::ranges::any_of(does, isDecision))
    {
        std::erase_if(does, isVoiceForObjective);
    }
}

static std::expected<ScriptRules, std::string> rulesIn(const std::vector<ScriptFunction>& functions,
                                                       const ScriptWorld& world)
{
    constexpr std::string_view Pass = "ownpass";
    constexpr std::string_view Last = "ownlast";
    const auto pass = std::ranges::find(functions, Pass, &ScriptFunction::name);
    const auto last = std::ranges::find(functions, Last, &ScriptFunction::name);
    const size_t known = (pass != functions.end() ? 1 : 0) + (last != functions.end() ? 1 : 0);

    if (functions.size() != known || pass == functions.end())
    {
        return std::unexpected(std::format("it has the function {}", functions.empty() ? "" : functions.back().name));
    }

    const std::vector<ScriptStep> ending = last != functions.end() ? last->steps : std::vector<ScriptStep>();

    std::set<std::string> kept;

    while (true)
    {
        RuleReader reader(functions, world, kept);

        try
        {
            return reader.read(pass->steps, ending);
        }
        catch (const NeedsKeeping& needs)
        {
            if (!kept.insert(needs.name).second || kept.size() > MOST_KEPT)
            {
                return std::unexpected(reader.at(needs.name));
            }
        }
        catch (const NoWords& none)
        {
            return std::unexpected(reader.at(none.what));
        }
    }
}

std::expected<ScriptRules, std::string> scriptRulesOf(const std::vector<ScriptFunction>& functions,
                                                      const ScriptWorld& world)
{
    try
    {
        return rulesIn(functions, world);
    }
    catch (const std::exception& error)
    {
        // The machine has no room for it, say: the script stays as it is.
        return std::unexpected(std::string(error.what()));
    }
}
