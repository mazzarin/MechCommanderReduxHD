#include "stdafx.h"
#include "ScriptCarry.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

#include "OwnScript.h"

namespace
{
    /// <summary>The flag that the first pass is over.</summary>
    constexpr std::string_view STARTED = "CarriedPartStarted";
    /// <summary>How the game's functions start that hand a value to a variable they are given: "getObjectPosition(x,aPoint)".</summary>
    constexpr std::array<std::string_view, 2> GIVERS = {"get", "num"};
    /// <summary>The one of them for a whole number: "numVehicleType(RAVEN,CLAN_FORCE,y)".</summary>
    constexpr std::string_view NUMBER_GIVER = "num";
    /// <summary>How the game's functions start that only say something, so that asking twice does nothing more.</summary>
    constexpr std::array<std::string_view, 6> ASKERS = {"get", "num", "is", "check", "in", "object"};
    /// <summary>The words before a parenthesis that call nothing.</summary>
    constexpr std::array<std::string_view, 4> JOINTS = {"if", "and", "or", "not"};
    /// <summary>Those that start so and do something.</summary>
    constexpr std::array<std::string_view, 3> DOERS = {"objectchangesides", "objectcreate", "objectsuicide"};
    /// <summary>The most names of functions looked at for the lines that call them: far past any script's.</summary>
    constexpr size_t MOST_NEEDS = 1'000'000;
    /// <summary>
    /// The most lines looked at for one that gives a name its value, for all of the names: as far past any script's.
    /// Those that give one and those that ask for it are kept in pairs, so this bounds them too.
    /// </summary>
    constexpr size_t MOST_GIVERS = 1'000'000;
    /// <summary>How a variable is kept that all functions have.</summary>
    constexpr std::string_view SHARED = "eternal";
    /// <summary>What comes before the name of one that a unit's script has another for.</summary>
    constexpr std::string_view RENAMED = "Carried";

    /// <summary>Where the statements stand: in the first pass's block, and in the function itself.</summary>
    constexpr size_t START_INDENT = 15;
    constexpr size_t PASS_INDENT = 10;
    constexpr size_t FUNCTION_INDENT = 5;
    /// <summary>The function the game calls itself, for each message to the mission.</summary>
    const std::string MESSAGES = "handlemessage";
    /// <summary>The line before a function's code.</summary>
    constexpr std::string_view CODE = "code";
    constexpr std::string_view OTHERWISE = "else";
    constexpr std::string_view CHECK_END = "endif";

    /// <summary>
    /// How the script's clock starts, which does what is in it once a second. A save's script has it before the own part, so
    /// there it asks whether that has just been done, as the script does for its alarm; until the first second, the two are
    /// so without it.
    /// </summary>
    constexpr std::array<std::string_view, 2> CLOCK = {"if(gametime>=nextsecond)then", "nextsecond=gametime+1"};
    constexpr std::string_view CLOCK_TICKED = "if ((nextsecond == gametime + 1) AND (gametime > 0.0)) then";

    /// <summary>How a line starts that has others in it, and how those that end one do.</summary>
    constexpr std::string_view LOOP = "for";
    constexpr std::array<std::string_view, 6> BLOCKS = {"if", LOOP, "while", "repeat", "switch", "case"};
    constexpr std::array<std::string_view, 5> BLOCK_ENDS = {CHECK_END, "endfor", "endwhile", "endswitch", "endcase"};
    constexpr std::string_view UNTIL = "until";

    constexpr std::string_view WHOLE_NUMBER = "integer";
    /// <summary>What an ordinary variable has at the start of each pass, by its type.</summary>
    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> FIRST_VALUES = {
        {{WHOLE_NUMBER, "0"}, {"real", "0.0"}, {"boolean", "FALSE"}}};
    /// <summary>The type of a place, an array of three numbers.</summary>
    constexpr std::string_view POSITION = "position";
    constexpr size_t POSITION_PARTS = 3;

    std::optional<std::string_view> firstValueOf(const ScriptName& name)
    {
        const auto value = std::ranges::find(FIRST_VALUES, std::string_view(name.kind),
                                             &std::pair<std::string_view, std::string_view>::first);
        return value != FIRST_VALUES.end() ? std::optional(value->second) : std::nullopt;
    }

    /// <summary>Whether <paramref name="text"/> is a line of a check that says when: "if(x==1)then", "else", "endif".</summary>
    bool isCheckLine(std::string_view text)
    {
        return text == OTHERWISE || text == CHECK_END || (text.starts_with("if") && text.ends_with("then"));
    }

    /// <summary>Whether <paramref name="statement"/> has one of <paramref name="lines"/>.</summary>
    bool hasOneOf(const ScriptStatement& statement, const std::set<size_t>& lines)
    {
        const auto line = lines.lower_bound(statement.first);
        return line != lines.end() && statement.has(*line);
    }

    /// <summary>The values that the lines of a statement give for sure, whichever of its checks hold, up to the one read.</summary>
    class GivenValues
    {
    public:
        bool has(const std::string& value) const { return _given.contains(value); }

        void add(const std::string& value)
        {
            if (_given.insert(value).second && !_inside.empty())
            {
                _inside.back().added.push_back(value);
            }
        }

        /// <summary>Goes into what may not be done: a check, a loop or a case.</summary>
        void open() { _inside.emplace_back(); }

        /// <summary>Goes on to what is done where that isn't.</summary>
        void turn()
        {
            if (!_inside.empty())
            {
                std::vector<std::string>& added = _inside.back().added;
                std::ranges::for_each(added, [this](const std::string& value) { _given.erase(value); });
                _inside.back().otherwise.emplace(added.begin(), added.end());
                added.clear();
            }
        }

        /// <summary>Comes out, with the values that both of the two give.</summary>
        void close()
        {
            if (_inside.empty())
            {
                return;
            }

            const Inside last = std::move(_inside.back());
            _inside.pop_back();

            for (const std::string& value : last.added)
            {
                _given.erase(value);

                if (last.otherwise.has_value() && last.otherwise->contains(value))
                {
                    add(value);
                }
            }
        }

    private:
        struct Inside
        {
            std::vector<std::string> added;
            std::optional<std::set<std::string>> otherwise;
        };

        std::set<std::string> _given;
        std::vector<Inside> _inside;
    };

    /// <summary>
    /// The statements of a script the own part takes. What each needs is taken after it, one at a time: a script can have
    /// tens of thousands of names, each with the next one's value.
    /// </summary>
    class Carrier
    {
    public:
        Carrier(const ScriptOutline& original, const ScriptOutline& copy, const ScriptToCarry& carry)
            : _original(original), _copy(copy), _carry(carry)
        {
            const std::vector<ScriptStatement>& functions = _original.functions();

            for (size_t at = 0; at < functions.size(); at++)
            {
                _functionOf.try_emplace(nameOf(functions[at]), at);
                const size_t code = codeOf(functions[at]);
                _neededIn.push_back(
                    code + 1 < functions[at].last
                        ? valuesNeededBy({.first = code + 1, .last = functions[at].last - 1},
                                         _original.wordsOf({.first = functions[at].first, .last = code}))
                        : std::set<std::string>());
            }

            for (const bool isStart : {true, false})
            {
                for (size_t at = 0; at < partOf(isStart).size(); at++)
                {
                    addGiver({.isStart = isStart, .at = at});
                }
            }
        }

        void take()
        {
            for (const ScriptStatement& statement : _original.passes())
            {
                if (hasOneOf(statement, _carry.lines))
                {
                    const auto isFlag = [](const std::string& word) { return isLookoutFlag(word); };
                    std::ranges::copy_if(_original.wordsOf(statement), std::inserter(_lookouts, _lookouts.end()),
                                         isFlag);
                }
            }

            for (const bool isStart : {true, false})
            {
                for (size_t at = 0; at < partOf(isStart).size(); at++)
                {
                    if (hasOneOf(partOf(isStart)[at], _carry.lines))
                    {
                        takeStatement({.isStart = isStart, .at = at});
                    }
                }
            }

            for (const std::string& name : _carry.used)
            {
                takeName(name);
            }

            do
            {
                while (takeNeeds())
                {
                }
            } while (takeWaiting());

            for (const bool isStart : {true, false})
            {
                for (const size_t at : isStart ? _start : _passes)
                {
                    if (const Place place{.isStart = isStart, .at = at}; isClock(statementAt(place)))
                    {
                        takeFromClock(place);
                        _isWhole = _isWhole && hasAllOfClock(statementAt(place));
                    }
                }
            }

            putLast();
            shareNames();
        }

        /// <summary>
        /// Whether all that is taken has the values it had, and no function that isn't taken, and that the script or the game
        /// calls, has one of the lines to carry.
        /// </summary>
        bool hasAll() const
        {
            const std::vector<ScriptStatement>& functions = _original.functions();
            std::set<std::string> left;

            for (size_t at = 0; at < functions.size(); at++)
            {
                if (!_functions.contains(at) && hasOneOf(functions[at], _carry.lines))
                {
                    left.insert(nameOf(functions[at]));
                }
            }

            const auto calls = [&](const ScriptStatement& statement)
            {
                return !left.empty() &&
                       std::ranges::any_of(_original.wordsOf(statement),
                                           [&left](const std::string& word) { return left.contains(word); });
            };

            const auto codeCalls = [&](const ScriptStatement& function)
            { return calls({.first = codeOf(function), .last = function.last}); };
            return _isWhole && _waiting.empty() && !left.contains(MESSAGES) &&
                   std::ranges::none_of(_original.start(), calls) && std::ranges::none_of(_original.passes(), calls) &&
                   std::ranges::none_of(functions, codeCalls);
        }

        /// <summary>Whether nothing is taken: a name alone may be one that the units' scripts have from the mission's.</summary>
        bool isEmpty() const { return _start.empty() && _passes.empty() && _names.empty(); }

        std::string text(std::string_view title) const
        {
            std::string text =
                std::format("//------------------------------------------------------------------\n"
                            "// {}\n"
                            "// These are the parts of its script that the map editor has no settings for,\n"
                            "// as its map maker wrote them.\n"
                            "//------------------------------------------------------------------\n",
                            title);

            std::set<std::string> declared;

            for (const size_t function : _functions)
            {
                text += functionText(_original.functions()[function], declared) + "\n";
            }

            const std::set<std::string> lastNames = namesOf(_last, false);

            // The units' scripts have the names that nothing here asks for; a value the functions share starts each pass.
            if (_last.empty() || !_start.empty() || !_pass.empty() ||
                std::ranges::any_of(_names, [&](const std::string& name)
                                    { return !lastNames.contains(name) || _shared.contains(name); }))
            {
                text += passText(declared, lastNames);
            }

            text += _last.empty() ? std::string() : "\n" + lastText(declared, lastNames);
            // Those of the script that it shares with no unit: here, they are for all.
            std::set<std::string> renamed;
            std::ranges::set_intersection(_shared, _carry.taken, std::inserter(renamed, renamed.end()));

            if (renamed.empty())
            {
                return text;
            }

            // One that neither has.
            std::string before(RENAMED);
            const auto isTaken = [&](const std::string& name)
            {
                const std::string now = lowerOf(before + name);
                return _carry.units.contains(now) || lowerOf(text).contains(now);
            };

            for (int32_t more = 2; std::ranges::any_of(renamed, isTaken); more++)
            {
                before = std::format("{}{}", RENAMED, more);
            }

            return std::format("// The units' scripts have names of these too: here, those start with {}.\n", before) +
                   withNamesAfter(text, renamed, before);
        }

    private:
        using Statements = std::vector<ScriptStatement>;

        /// <summary>A statement's place in the script's start, or in its passes.</summary>
        struct Place
        {
            bool isStart = false;
            size_t at = 0;
        };

        /// <summary>A name whose value at a statement comes from one that isn't taken.</summary>
        struct Waiting
        {
            Place place;
            std::string name;
        };

        const Statements& partOf(bool isStart) const { return isStart ? _original.start() : _original.passes(); }
        const ScriptStatement& statementAt(const Place& place) const { return partOf(place.isStart)[place.at]; }

        /// <summary>The own part's function for each pass, which does what the script's start does in the first.</summary>
        std::string passText(std::set<std::string>& declared, const std::set<std::string>& lastNames) const
        {
            std::string variables = std::format("          static boolean {};\n", STARTED);
            const std::set<std::string> passNames = namesOf(_pass, true);
            std::set<std::string> names;
            std::ranges::copy_if(_names, std::inserter(names, names.end()), [&](const std::string& name)
                                 { return passNames.contains(name) || !lastNames.contains(name); });
            const std::string constants = declarationsOf(names, declared, variables);
            std::string text = headText(OWN_PASS_FUNCTION, constants, variables);

            // An ordinary variable of the script's has no value as a pass starts.
            for (const size_t place : _original.placesOf(_shared))
            {
                if (const ScriptName& name = _original.names()[place]; !name.isKept)
                {
                    text += std::format("          {} = {};\n", name.said.substr(name.said.rfind(' ') + 1),
                                        firstValueOf(name).value_or("0"));
                }
            }

            if (!_start.empty())
            {
                text += std::format("          if (NOT {}) then\n               {} = TRUE;\n", STARTED, STARTED);
                text += textOf(_original.start(), _start, START_INDENT);
                text += "          endif;\n";
            }

            return text + textOf(_original.passes(), _pass, PASS_INDENT) + "endfunction;\n";
        }

        /// <summary>The own part's function for the end of each pass.</summary>
        std::string lastText(std::set<std::string>& declared, const std::set<std::string>& lastNames) const
        {
            std::string variables;
            std::set<std::string> names;
            std::ranges::set_intersection(_names, lastNames, std::inserter(names, names.end()));
            const std::string constants = declarationsOf(names, declared, variables);
            return headText(OWN_LAST_FUNCTION, constants, variables) + textOf(_original.passes(), _last, PASS_INDENT) +
                   "endfunction;\n";
        }

        static std::string headText(std::string_view function, const std::string& constants,
                                    const std::string& variables)
        {
            return std::format("function {};\n", function) +
                   (constants.empty() ? std::string() : "     const\n" + constants) +
                   (variables.empty() ? std::string() : "     var\n" + variables) + "     code\n";
        }

        /// <summary>
        /// Adds what declares <paramref name="names"/> to <paramref name="variables"/>, but for those that a function before
        /// has <paramref name="declared"/> for all; returns the constants.
        /// </summary>
        std::string declarationsOf(const std::set<std::string>& names, std::set<std::string>& declared,
                                   std::string& variables) const
        {
            std::string constants;

            for (const size_t place : _original.placesOf(names))
            {
                const ScriptName& name = _original.names()[place];

                if (name.isConstant)
                {
                    constants += std::format("          {};\n", name.said);
                }
                else if (!_shared.contains(name.name))
                {
                    variables += std::format("          {};\n", name.said);
                }
                else if (declared.insert(name.name).second)
                {
                    variables += sharedText(name);
                }
            }

            return constants;
        }

        /// <summary>
        /// The variable <paramref name="name"/> as "eternal", which one function declares and those after it have too, as the
        /// script's functions share its own.
        /// </summary>
        static std::string sharedText(const ScriptName& name)
        {
            return std::format("          {} {};\n", SHARED,
                               name.said.substr(name.isKept ? name.said.find(' ') + 1 : 0));
        }

        /// <summary>
        /// The names in the statements of the passes at <paramref name="places"/>, with those of the start where
        /// <paramref name="hasStart"/>, and all that they are declared with.
        /// </summary>
        std::set<std::string> namesOf(const std::set<size_t>& places, bool hasStart) const
        {
            std::vector<std::string> left;

            for (const size_t at : places)
            {
                std::ranges::copy(_original.wordsOf(_original.passes()[at]), std::back_inserter(left));
            }

            for (const size_t at : hasStart ? _start : std::set<size_t>())
            {
                std::ranges::copy(_original.wordsOf(_original.start()[at]), std::back_inserter(left));
            }

            std::set<std::string> names;

            while (!left.empty())
            {
                const std::string name = std::move(left.back());
                left.pop_back();

                if (_names.contains(name) && names.insert(name).second)
                {
                    std::ranges::copy(declaredWith(name), std::back_inserter(left));
                }
            }

            return names;
        }

        /// <summary>The name of <paramref name="function"/>, whose first line is "function name...".</summary>
        std::string nameOf(const ScriptStatement& function) const
        {
            const std::vector<std::string> words = scriptWords(lineAt(function.first));
            return words.size() > 1 ? words[1] : std::string();
        }

        /// <summary>The names that <paramref name="statement"/> gives a value.</summary>
        std::set<std::string> givenBy(const ScriptStatement& statement) const
        {
            std::set<std::string> given;

            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const ScriptStatement one{.first = line, .last = line};

                for (const std::string& word : _original.wordsOf(one))
                {
                    if (_original.declares(word) && (_original.sets(one, word) || isGiven(one, word)))
                    {
                        given.insert(word);
                    }
                }
            }

            return given;
        }

        /// <summary>Notes the names that the statement at <paramref name="place"/> gives a value.</summary>
        void addGiver(const Place& place)
        {
            for (const std::string& name : givenBy(statementAt(place)))
            {
                _givers[name].push_back(place);
            }
        }

        /// <summary>The statements at <paramref name="taken"/>, a blank line around each that isn't a line alone.</summary>
        std::string textOf(const Statements& part, const std::set<size_t>& taken, size_t indent) const
        {
            std::string text;
            bool isAfterLine = false;

            for (const size_t at : taken)
            {
                // One in another's is a check as any other: that has just wound it.
                const std::string statement =
                    _ownInClock.contains(part[at].first)
                        ? clockText(part[at], indent)
                        : indented(_original.script().textOf(part[at].first, part[at].last), indent);
                const bool isLine = std::ranges::count(statement, '\n') == 1;
                text += isLine && isAfterLine ? statement : "\n" + statement;
                isAfterLine = isLine;
            }

            return text;
        }

        bool isClock(const ScriptStatement& statement) const
        {
            return statement.last > statement.first + 1 && lineAt(statement.first) == CLOCK[0] &&
                   lineAt(statement.first + 1) == CLOCK[1];
        }

        /// <summary>
        /// Finds the statements in the clock at <paramref name="place"/> that the own part has: those that have lines to carry,
        /// and those before them that give a value which they, or a statement after the clock, ask for.
        /// </summary>
        void takeFromClock(const Place& place)
        {
            const Statements inside = _original.statementsIn(statementAt(place));
            std::set<size_t>& own = _ownInClock[statementAt(place).first];
            std::set<std::string> asked = place.isStart ? std::set<std::string>() : _askedOf[place.at];

            // Not the first, which winds it: the save's script does.
            for (size_t at = inside.size(); at-- > 1;)
            {
                const ScriptStatement& statement = inside[at];
                const bool isLine = statement.first == statement.last;
                const bool isToCarry = hasOneOf(statement, _carry.lines);
                std::set<std::string> given = givenBy(statement);
                std::erase_if(given, [&asked](const std::string& name) { return !asked.contains(name); });

                if (!isToCarry && given.empty())
                {
                    continue;
                }

                // One that a save's script has too would do the rest of it twice.
                _isWhole = _isWhole && (isToCarry || isLine || onlyGivesValues(statement));
                own.insert(at);

                // A check may not give it, and "aPoint[0] = 128;" gives a part.
                std::erase_if(given,
                              [&](const std::string& name)
                              {
                                  const std::string& text = lineAt(statement.first);
                                  return !isLine || !(isGiven(statement, name) || text.starts_with(name + "="));
                              });
                std::ranges::for_each(given, [&asked](const std::string& name) { asked.erase(name); });
                asked.merge(valuesNeededBy(statement, {}));
            }
        }

        /// <summary>What the clock does each second that a save's doesn't: that one has just asked it, and set the next.</summary>
        std::string clockText(const ScriptStatement& clock, size_t indent) const
        {
            const Statements inside = _original.statementsIn(clock);
            const std::string margin(indent, ' ');
            return std::format("{}{}\n{}{}endif;\n", margin, CLOCK_TICKED,
                               textOf(inside, _ownInClock.at(clock.first), indent + START_INDENT - PASS_INDENT),
                               margin);
        }

        /// <summary>Whether <see cref="clockText"/> has all the lines to carry of <paramref name="clock"/>.</summary>
        bool hasAllOfClock(const ScriptStatement& clock) const
        {
            const Statements inside = _original.statementsIn(clock);
            const std::set<size_t>& own = _ownInClock.at(clock.first);
            const auto isIn = [&](size_t line)
            { return !clock.has(line) || std::ranges::any_of(own, [&](size_t at) { return inside[at].has(line); }); };
            return std::ranges::all_of(_carry.lines, isIn);
        }

        /// <summary>The lines of <paramref name="text"/> moved so that the first stands at <paramref name="indent"/>.</summary>
        static std::string indented(const std::string& text, size_t indent)
        {
            constexpr size_t Tab = 4;
            std::istringstream lines(text);
            std::string moved;
            std::optional<size_t> first;

            for (std::string line; std::getline(lines, line);)
            {
                size_t column = 0;
                size_t at = 0;

                for (; at < line.size() && (line[at] == ' ' || line[at] == '\t'); at++)
                {
                    column = line[at] == '\t' ? (column / Tab + 1) * Tab : column + 1;
                }

                if (at < line.size())
                {
                    first = first.value_or(column);
                    moved += std::string(indent + (column > *first ? column - *first : 0), ' ') + line.substr(at);
                }

                moved += "\n";
            }

            return moved;
        }

        const std::string& lineAt(size_t line) const { return _original.script().lines[line].text; }

        /// <summary>The line of <paramref name="function"/> its code starts after, "code".</summary>
        size_t codeOf(const ScriptStatement& function) const
        {
            size_t line = function.first;

            while (line < function.last && lineAt(line) != CODE)
            {
                line++;
            }

            return line;
        }

        /// <summary>
        /// Whether <paramref name="name"/> is one of the script's that a save's doesn't have, or has for something else: for
        /// itself alone too, where the units' scripts ask for it.
        /// </summary>
        bool isOwn(const std::string& name) const
        {
            const MCOptionalRef<const ScriptName> own = _original.nameOf(name);
            return own.has_value() && (_lookouts.contains(name) || !_copy.declaresSame(*own) ||
                                       (_copy.hides(*own) && _carry.used.contains(name)));
        }

        /// <summary>
        /// Whether <paramref name="name"/> is a look-out's flag, "lop0". A save counts its own from the first, whichever the
        /// script's were: that of a look-out taken over is another.
        /// </summary>
        static bool isLookoutFlag(std::string_view name)
        {
            constexpr std::string_view Lookout = "lop";
            return name.size() > Lookout.size() && name.starts_with(Lookout) &&
                   name.find_first_not_of("0123456789", Lookout.size()) == std::string_view::npos;
        }

        /// <summary>The names of the mission's script that only <paramref name="function"/>'s code has to declare here.</summary>
        std::set<std::string> namesMissingIn(const ScriptStatement& function) const
        {
            const std::set<std::string> own = _original.wordsOf({.first = function.first, .last = codeOf(function)});
            const std::set<std::string> used = _original.wordsOf({.first = codeOf(function), .last = function.last});
            std::set<std::string> missing;
            std::vector<std::string> left(used.begin(), used.end());

            while (!left.empty())
            {
                const std::string name = std::move(left.back());
                left.pop_back();

                if (!own.contains(name) && isOwn(name) && missing.insert(name).second)
                {
                    std::ranges::copy(declaredWith(name), std::back_inserter(left));
                }
            }

            return missing;
        }

        /// <summary>The words that declare <paramref name="name"/>: "guards" of "static integer[guards] list" is one of list's.</summary>
        std::vector<std::string> declaredWith(const std::string& name) const
        {
            std::vector<std::string> words;

            for (const size_t place : _original.placesOf({name}))
            {
                std::ranges::copy(scriptWords(lowerOf(_original.names()[place].said)), std::back_inserter(words));
            }

            return words;
        }

        /// <summary>
        /// The mission's <paramref name="function"/> whole, with the names it has from the script's own that the save's
        /// doesn't, but for the variables that are <paramref name="declared"/> before it.
        /// </summary>
        std::string functionText(const ScriptStatement& function, std::set<std::string>& declared) const
        {
            const size_t code = codeOf(function);
            std::string variables;
            const std::string constants = declarationsOf(namesMissingIn(function), declared, variables);
            std::string text = indented(_original.script().textOf(function.first, function.first), 0);
            text += constants.empty() ? std::string() : "     const\n" + constants;
            text += code > function.first + 1
                        ? indented(_original.script().textOf(function.first + 1, code - 1), FUNCTION_INDENT)
                    : variables.empty() ? std::string()
                                        : "     var\n";
            return text + variables + "     code\n" +
                   (function.last > code + 1
                        ? indented(_original.script().textOf(code + 1, function.last - 1), PASS_INDENT)
                        : std::string()) +
                   "endfunction;\n";
        }

        /// <summary>Takes the mission's function <paramref name="name"/>, if it has one.</summary>
        void takeFunction(const std::string& name)
        {
            if (const auto found = _functionOf.find(name);
                found != _functionOf.end() && _functions.insert(found->second).second)
            {
                _newFunctions.push_back(found->second);
            }
        }

        /// <summary>
        /// Takes the statement at <paramref name="place"/>, but for one that ends the pass, which only the script itself can:
        /// what it gives isn't in the own part then.
        /// </summary>
        void takeStatement(const Place& place)
        {
            if (isTaken(place))
            {
                return;
            }

            if (_original.returnIn(statementAt(place)).has_value())
            {
                _isWhole = false;
                return;
            }

            (place.isStart ? _start : _passes).insert(place.at);
            _newStatements.push_back(place);
        }

        /// <summary>
        /// Takes the statement at <paramref name="giver"/>, which gives <paramref name="name"/> the value that
        /// <paramref name="taker"/> asks for.
        /// </summary>
        void takeGiver(const Place& giver, const Place& taker, const std::string& name)
        {
            takeStatement(giver);

            if (!giver.isStart && isTaken(giver))
            {
                _giversOf[taker.at].insert(giver.at);
                _takersOf[giver.at].insert(taker.at);
                _askedOf[giver.at].insert(name);
            }
        }

        bool isTaken(const Place& place) const { return (place.isStart ? _start : _passes).contains(place.at); }

        /// <summary>Looks again for the values that wait for a statement: it may have been taken since.</summary>
        /// <returns>Whether that took any.</returns>
        bool takeWaiting()
        {
            for (const Waiting& one : std::exchange(_waiting, {}))
            {
                takeValue(one.place, one.name);
            }

            return !_newStatements.empty();
        }

        /// <summary>Declares <paramref name="name"/> if a save's script doesn't.</summary>
        void takeName(const std::string& name)
        {
            if (isOwn(name) && _names.insert(name).second)
            {
                _newNames.push_back(name);
            }
        }

        /// <summary>Takes what one of those taken last needs.</summary>
        /// <returns>False when there is none left.</returns>
        bool takeNeeds()
        {
            const auto last = [](auto& taken)
            {
                auto one = std::move(taken.back());
                taken.pop_back();
                return one;
            };

            if (!_newStatements.empty())
            {
                takeNeedsOf(last(_newStatements));
            }
            else if (!_newFunctions.empty())
            {
                // The functions it calls, and the names it has from the script.
                const ScriptStatement& function = _original.functions()[last(_newFunctions)];
                std::ranges::for_each(_original.wordsOf(function),
                                      [this](const std::string& word) { takeFunction(word); });
                std::ranges::for_each(namesMissingIn(function), [this](const std::string& name) { takeName(name); });
            }
            else if (!_newNames.empty())
            {
                // What it is declared with, and all that gives it a value.
                const std::string name = last(_newNames);
                std::ranges::for_each(declaredWith(name), [this](const std::string& word) { takeName(word); });

                // The own part declares it for the units' scripts, and its lines have the save's script's.
                if (_copy.hides(*_original.nameOf(name)))
                {
                    _isWhole = false;
                }
                else if (const auto givers = _givers.find(name); givers != _givers.end())
                {
                    // A save's script does that of a name it has for something else too, but for a line that only gives it.
                    const auto isSaves = [this, &name](const Place& place)
                    {
                        const ScriptStatement& statement = statementAt(place);
                        return _copy.declares(name) && !_lookouts.contains(name) && statement.first != statement.last &&
                               !hasOneOf(statement, _carry.lines);
                    };

                    _isWhole = _isWhole && std::ranges::none_of(givers->second, isSaves);
                    std::ranges::for_each(givers->second,
                                          [&](const Place& place)
                                          {
                                              if (!isSaves(place) && !_carry.given.contains(statementAt(place).first))
                                              {
                                                  takeStatement(place);
                                              }
                                          });
                }
            }
            else
            {
                return false;
            }

            return true;
        }

        void takeNeedsOf(const Place& place)
        {
            const ScriptStatement& statement = statementAt(place);

            for (const std::string& name : _original.wordsOf(statement))
            {
                takeFunction(name);
                takeName(name);
            }

            for (const std::string& name : valuesNeededBy(statement, {}))
            {
                takeValue(place, name);
            }
        }

        /// <summary>
        /// The variables that keep no value whose values <paramref name="statement"/>, or a function it calls, may have from
        /// before it, but for those that are its <paramref name="own"/>: a line asks for them before one in it gives them, or
        /// after a check that may not.
        /// </summary>
        std::set<std::string> valuesNeededBy(const ScriptStatement& statement, const std::set<std::string>& own)
        {
            std::set<std::string> needed;
            GivenValues given;

            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const std::string& text = lineAt(line);
                const std::vector<std::string> words = scriptWords(text);

                if (words.empty())
                {
                    continue;
                }

                if (text == OTHERWISE)
                {
                    given.turn();
                    continue;
                }

                // A name can start so too: "EndScore = x;".
                if (std::ranges::contains(BLOCK_ENDS, words.front()))
                {
                    given.close();
                    continue;
                }

                const ScriptStatement one{.first = line, .last = line};
                std::vector<std::string> values;

                for (size_t at = 0; at < words.size(); at++)
                {
                    const std::string& name = words[at];

                    if (const auto function = _functionOf.find(name);
                        function != _functionOf.end() && function->second < _neededIn.size())
                    {
                        addNeeds(_neededIn[function->second], given, needed);
                    }

                    if (own.contains(name) || !_original.isScratch(name))
                    {
                        continue;
                    }

                    const bool isPart = at + 1 < words.size() && words[at + 1] == "[";
                    const bool isLoops = at == 1 && words.front() == LOOP;
                    // "aPoint[0]" of the line "aPoint[0]=128".
                    const std::string part = isPart ? text.substr(0, text.find('=')) : std::string();

                    if (isLoops || (at == 0 && _original.sets(one, name)) || isGiven(one, name))
                    {
                        values.push_back(isPart && at == 0 ? part : name);
                        continue;
                    }

                    if (!hasValue(given, name, isPart ? partAt(words, at) : std::string()))
                    {
                        needed.insert(name);
                    }
                }

                // The loop's own has one whether it goes round or not.
                std::ranges::for_each(values, [&given](const std::string& value) { given.add(value); });

                if (std::ranges::contains(BLOCKS, words.front()))
                {
                    given.open();
                }
                else if (words.front() == UNTIL)
                {
                    given.close();
                }
            }

            return needed;
        }

        /// <summary>Adds what a function needs, <paramref name="needs"/>, that isn't <paramref name="given"/> where it is called.</summary>
        void addNeeds(const std::set<std::string>& needs, const GivenValues& given, std::set<std::string>& needed)
        {
            _needsLooked += needs.size();

            if (_needsLooked > MOST_NEEDS)
            {
                _isWhole = false;
                return;
            }

            std::ranges::copy_if(needs, std::inserter(needed, needed.end()),
                                 [&](const std::string& name) { return !hasValue(given, name, {}); });
        }

        /// <summary>"aPoint[0]", the part of an array that the word at <paramref name="at"/> of a line asks for.</summary>
        static std::string partAt(const std::vector<std::string>& words, size_t at)
        {
            constexpr size_t PartWords = 4;
            const bool isPlain = at + PartWords <= words.size() && words[at + PartWords - 1] == "]";
            return isPlain ? words[at] + "[" + words[at + 2] + "]" : std::string();
        }

        /// <summary>
        /// Whether <paramref name="name"/>, or its part <paramref name="part"/>, is among <paramref name="given"/>: an array
        /// has all of its value once each part does.
        /// </summary>
        bool hasValue(const GivenValues& given, const std::string& name, const std::string& part) const
        {
            if (given.has(name) || (!part.empty() && given.has(part)))
            {
                return true;
            }

            const size_t parts = partsIn(_original.nameOf(name)->get());
            size_t at = 0;

            while (at < parts && given.has(std::format("{}[{}]", name, at)))
            {
                at++;
            }

            return parts > 0 && at == parts;
        }

        /// <summary>How many parts the array <paramref name="name"/> has; 0 for another variable, or when a name says how many.</summary>
        static size_t partsIn(const ScriptName& name)
        {
            const size_t open = name.kind.find('[');

            if (open == std::string::npos)
            {
                return name.kind == POSITION ? POSITION_PARTS : 0;
            }

            const std::string_view size = std::string_view(name.kind).substr(open + 1);
            return static_cast<size_t>((std::max)(wholeNumberOf(size.substr(0, size.find(']'))).value_or(0), 0));
        }

        /// <summary>
        /// Takes the lines before <paramref name="place"/> that give <paramref name="name"/> the value it has there: the last
        /// one, or for a place, "aPoint[0] = 128;", the last of each of its parts. A check that does no more than give values,
        /// "if ... x = 1; endif;", is taken with those before it. One that does something else has to be taken for its own
        /// sake, as a save's may have it: until it is, the name waits.
        /// </summary>
        void takeValue(const Place& place, const std::string& name)
        {
            const auto givers = _givers.find(name);

            if (givers == _givers.end())
            {
                return;
            }

            std::set<std::string> set;
            const auto orderOf = [](const Place& one) { return std::pair(!one.isStart, one.at); };
            auto after = std::ranges::lower_bound(givers->second, orderOf(place), {}, orderOf);

            while (after != givers->second.begin())
            {
                const Place& before = *--after;
                const ScriptStatement& statement = statementAt(before);
                _giversLooked += isTaken(before) ? 1 : statement.last + 1 - statement.first;

                if (_giversLooked > MOST_GIVERS)
                {
                    _isWhole = false;
                    return;
                }

                if (before.isStart != place.isStart)
                {
                    return;
                }

                if (statement.first != statement.last)
                {
                    if (!isTaken(before) && !onlyGivesValues(statement))
                    {
                        _waiting.push_back({.place = place, .name = name});
                        return;
                    }

                    takeGiver(before, place, name);
                    continue;
                }

                if (isGiven(statement, name))
                {
                    takeGiver(before, place, name);
                    return;
                }

                const std::string& text = lineAt(statement.first);
                const std::string to = text.substr(0, text.find('='));

                // One of an earlier place's.
                if (!set.insert(to).second)
                {
                    return;
                }

                takeGiver(before, place, name);

                if (to == name)
                {
                    return;
                }
            }
        }

        /// <summary>
        /// Splits the statements of the passes: those to do last, with what gives them their values, and the others. One that
        /// only gives values can be in both.
        /// </summary>
        void putLast()
        {
            std::vector<size_t> left;

            for (const size_t at : _passes)
            {
                if (hasOneOf(_original.passes()[at], _carry.last))
                {
                    left.push_back(at);
                }
            }

            const auto addAll = [](const std::map<size_t, std::set<size_t>>& places, size_t at, std::vector<size_t>& to)
            {
                if (const auto found = places.find(at); found != places.end())
                {
                    std::ranges::copy(found->second, std::back_inserter(to));
                }
            };

            while (!left.empty())
            {
                const size_t at = left.back();
                left.pop_back();

                if (_last.insert(at).second)
                {
                    addAll(_giversOf, at, left);

                    // Those that ask for what it does otherwise have to come after it.
                    if (!onlyGivesValues(_original.passes()[at]))
                    {
                        addAll(_takersOf, at, left);
                    }
                }
            }

            std::ranges::set_difference(_passes, _last, std::back_inserter(left));

            while (!left.empty())
            {
                const size_t at = left.back();
                left.pop_back();

                if (_pass.insert(at).second)
                {
                    addAll(_giversOf, at, left);
                    _isWhole = _isWhole && (!_last.contains(at) || onlyAsks(_original.passes()[at]));
                }
            }
        }

        /// <summary>Finds the variables that several of the own part's functions have, which the script has once for all of them.</summary>
        void shareNames()
        {
            const std::vector<ScriptStatement>& functions = _original.functions();
            const auto isVariable = [this](const std::string& name)
            { return !_original.nameOf(name)->get().isConstant; };

            for (const size_t function : _functions)
            {
                std::ranges::copy_if(namesMissingIn(functions[function]), std::inserter(_shared, _shared.end()),
                                     isVariable);
            }

            const std::set<std::string> lastNames = namesOf(_last, false);
            std::ranges::copy_if(
                namesOf(_pass, true), std::inserter(_shared, _shared.end()), [&](const std::string& name)
                { return lastNames.contains(name) && isVariable(name) && _original.nameOf(name)->get().isKept; });

            // One that the save's script has for something else hides it from the functions, and a list has no first value.
            const auto canShare = [this](const std::string& name)
            {
                const ScriptName& own = *_original.nameOf(name);
                return !_copy.declares(name) && (own.isKept || firstValueOf(own).has_value());
            };

            _isWhole = _isWhole && std::ranges::all_of(_shared, canShare);
        }

        /// <summary>Whether <paramref name="statement"/> calls no function that does something.</summary>
        bool onlyAsks(const ScriptStatement& statement) const
        {
            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const std::vector<std::string> words = scriptWords(lineAt(line));

                for (size_t at = 0; at + 1 < words.size(); at++)
                {
                    const std::string& word = words[at];
                    const bool isCall = words[at + 1] == "(" && word.front() >= 'a' && word.front() <= 'z' &&
                                        !std::ranges::contains(JOINTS, word);
                    const bool isAsker = std::ranges::any_of(ASKERS, [&word](std::string_view start)
                                                             { return word.starts_with(start); });

                    if (isCall && (!isAsker || std::ranges::contains(DOERS, word)))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        /// <summary>Whether <paramref name="statement"/>, a check, does no more than give names that keep none their values.</summary>
        bool onlyGivesValues(const ScriptStatement& statement) const
        {
            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const ScriptStatement one{.first = line, .last = line};
                const auto isGivenOne = [&](const std::string& word)
                { return _original.isScratch(word) && (_original.sets(one, word) || isGiven(one, word)); };

                if (!isCheckLine(lineAt(line)) && std::ranges::none_of(_original.wordsOf(one), isGivenOne))
                {
                    return false;
                }
            }

            return true;
        }

        /// <summary>
        /// Whether a function of <paramref name="statement"/>, a line, hands <paramref name="name"/> its value:
        /// "getObjectPosition(x,aPoint)".
        /// </summary>
        bool isGiven(const ScriptStatement& statement, const std::string& name) const
        {
            if (statement.first != statement.last)
            {
                return false;
            }

            const std::string& text = lineAt(statement.first);
            const size_t open = text.find('(');
            const size_t function = text.substr(0, open).rfind('=') + 1;
            const MCOptionalRef<const ScriptName> own = _original.nameOf(name);
            const std::string_view kind = own.has_value() ? std::string_view(own->get().kind) : std::string_view();
            return open != std::string::npos &&
                   std::ranges::any_of(GIVERS,
                                       [&](std::string_view start)
                                       {
                                           return std::string_view(text).substr(function).starts_with(start) &&
                                                  (start == NUMBER_GIVER || kind != WHOLE_NUMBER);
                                       }) &&
                   (text.contains("," + name + ",") || text.ends_with("," + name + ")"));
        }

        const ScriptOutline& _original;
        const ScriptOutline& _copy;
        const ScriptToCarry& _carry;
        /// <summary>The place of each function, by its name.</summary>
        std::map<std::string, size_t> _functionOf;
        /// <summary>The statements that give each name a value, in the script's order.</summary>
        std::map<std::string, std::vector<Place>> _givers;
        /// <summary>The places of the statements in the script's start and in its passes.</summary>
        std::set<size_t> _start;
        std::set<size_t> _passes;
        /// <summary>Those of the passes in each of the own part's two functions (<see cref="putLast"/>).</summary>
        std::set<size_t> _pass;
        std::set<size_t> _last;
        /// <summary>By a statement of the passes, those that give it values, and those that it gives them to.</summary>
        std::map<size_t, std::set<size_t>> _giversOf;
        std::map<size_t, std::set<size_t>> _takersOf;
        /// <summary>By the same, the names they are the values of.</summary>
        std::map<size_t, std::set<std::string>> _askedOf;
        /// <summary>By the first line of a clock that is taken, the places in it of what the own part has.</summary>
        std::map<size_t, std::set<size_t>> _ownInClock;
        /// <summary>Those of the functions they call.</summary>
        std::set<size_t> _functions;
        std::set<std::string> _names;
        /// <summary>The flags of the look-outs taken over.</summary>
        std::set<std::string> _lookouts;
        /// <summary>Those that several of the own part's functions have.</summary>
        std::set<std::string> _shared;
        /// <summary>By function, the values it needs from before it is called: those before it have theirs as it is looked at.</summary>
        std::vector<std::set<std::string>> _neededIn;
        size_t _needsLooked = 0;
        size_t _giversLooked = 0;
        bool _isWhole = true;
        /// <summary>Those whose values aren't taken: in the end, they are of statements that can't be.</summary>
        std::vector<Waiting> _waiting;
        /// <summary>Those whose needs aren't taken yet.</summary>
        std::vector<Place> _newStatements;
        std::vector<size_t> _newFunctions;
        std::vector<std::string> _newNames;
    };
}

CarriedPart carriedPart(const ScriptOutline& original, const ScriptOutline& copy, const ScriptToCarry& carry,
                        std::string_view title)
{
    Carrier carrier(original, copy, carry);
    carrier.take();
    return {.text = carrier.isEmpty() ? std::nullopt : std::optional(carrier.text(title)), .isWhole = carrier.hasAll()};
}
