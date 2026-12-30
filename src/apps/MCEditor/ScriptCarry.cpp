#include "stdafx.h"
#include "ScriptCarry.h"

#include <algorithm>
#include <array>
#include <format>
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

    /// <summary>Where the statements stand: in the first pass's block, and in the function itself.</summary>
    constexpr size_t START_INDENT = 15;
    constexpr size_t PASS_INDENT = 10;
    constexpr size_t FUNCTION_INDENT = 5;
    /// <summary>The function the game calls itself, for each message to the mission.</summary>
    const std::string MESSAGES = "handlemessage";
    /// <summary>The line before a function's code.</summary>
    constexpr std::string_view CODE = "code";

    /// <summary>Whether <paramref name="text"/> is a line of a check that says when: "if(x==1)then", "else", "endif".</summary>
    bool isCheckLine(std::string_view text)
    {
        return text == "else" || text == "endif" || (text.starts_with("if") && text.ends_with("then"));
    }

    /// <summary>Whether <paramref name="statement"/> has one of <paramref name="lines"/>.</summary>
    bool hasOneOf(const ScriptStatement& statement, const std::set<size_t>& lines)
    {
        const auto line = lines.lower_bound(statement.first);
        return line != lines.end() && statement.has(*line);
    }

    /// <summary>
    /// The statements of a script the own part takes. What each needs is taken after it, one at a time: a script can have
    /// tens of thousands of names, each with the next one's value.
    /// </summary>
    class Carrier
    {
    public:
        Carrier(const ScriptOutline& original, const ScriptOutline& copy) : _original(original), _copy(copy)
        {
            const std::vector<ScriptStatement>& functions = _original.functions();

            for (size_t at = 0; at < functions.size(); at++)
            {
                _functionOf.try_emplace(nameOf(functions[at]), at);
            }

            for (const bool isStart : {true, false})
            {
                for (size_t at = 0; at < partOf(isStart).size(); at++)
                {
                    addGiver({.isStart = isStart, .at = at});
                }
            }
        }

        void take(const ScriptToCarry& carry)
        {
            for (const bool isStart : {true, false})
            {
                for (size_t at = 0; at < partOf(isStart).size(); at++)
                {
                    if (hasOneOf(partOf(isStart)[at], carry.lines))
                    {
                        takeStatement({.isStart = isStart, .at = at});
                    }
                }
            }

            for (const std::string& name : carry.used)
            {
                takeName(name);
            }

            do
            {
                while (takeNeeds())
                {
                }
            } while (takeWaiting());
        }

        /// <summary>
        /// Whether all that is taken has the values it had, and no function that isn't taken, and that the script or the game
        /// calls, has one of <paramref name="lines"/>.
        /// </summary>
        bool hasAll(const std::set<size_t>& lines) const
        {
            const std::vector<ScriptStatement>& functions = _original.functions();
            std::set<std::string> left;

            for (size_t at = 0; at < functions.size(); at++)
            {
                if (!_functions.contains(at) && hasOneOf(functions[at], lines))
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
            return _waiting.empty() && !left.contains(MESSAGES) && std::ranges::none_of(_original.start(), calls) &&
                   std::ranges::none_of(_original.passes(), calls) && std::ranges::none_of(functions, codeCalls);
        }

        bool isEmpty() const { return _start.empty() && _passes.empty(); }

        std::string text(std::string_view title) const
        {
            std::string constants;
            std::string variables = std::format("          static boolean {};\n", STARTED);

            std::string text =
                std::format("//------------------------------------------------------------------\n"
                            "// {}\n"
                            "// These are the parts of its script that the map editor has no settings for,\n"
                            "// as its map maker wrote them.\n"
                            "//------------------------------------------------------------------\n",
                            title);

            std::set<std::string> shared;

            for (const size_t function : _functions)
            {
                text += functionText(_original.functions()[function], shared) + "\n";
            }

            for (const size_t place : _original.placesOf(_names))
            {
                if (const ScriptName& name = _original.names()[place]; !shared.contains(name.name))
                {
                    (name.isConstant ? constants : variables) += std::format("          {};\n", name.said);
                }
            }

            text += std::format("function {};\n", OWN_PASS_FUNCTION);
            text += constants.empty() ? std::string() : "     const\n" + constants;
            text += "     var\n" + variables + "     code\n";

            if (!_start.empty())
            {
                text += std::format("          if (NOT {}) then\n               {} = TRUE;\n", STARTED, STARTED);
                text += textOf(_original.start(), _start, START_INDENT);
                text += "          endif;\n";
            }

            text += textOf(_original.passes(), _passes, PASS_INDENT);
            return text + "endfunction;\n";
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

        /// <summary>The name of <paramref name="function"/>, whose first line is "function name...".</summary>
        std::string nameOf(const ScriptStatement& function) const
        {
            const std::vector<std::string> words = scriptWords(lineAt(function.first));
            return words.size() > 1 ? words[1] : std::string();
        }

        /// <summary>Notes the names that the statement at <paramref name="place"/> gives a value.</summary>
        void addGiver(const Place& place)
        {
            const ScriptStatement& statement = statementAt(place);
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

            for (const std::string& name : given)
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
                const std::string statement =
                    indented(_original.script().textOf(part[at].first, part[at].last), indent);
                const bool isLine = std::ranges::count(statement, '\n') == 1;
                text += isLine && isAfterLine ? statement : "\n" + statement;
                isAfterLine = isLine;
            }

            return text;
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

                if (!own.contains(name) && _original.declares(name) && !_copy.declares(name) &&
                    missing.insert(name).second)
                {
                    left.append_range(declaredWith(name));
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
                words.append_range(scriptWords(lowerOf(_original.names()[place].said)));
            }

            return words;
        }

        /// <summary>
        /// The mission's <paramref name="function"/> whole, with the names it has from the script's own that the save's
        /// doesn't. The variables are "eternal", which one function declares and those after it have too, as the functions
        /// share the script's own: they go into <paramref name="shared"/>.
        /// </summary>
        std::string functionText(const ScriptStatement& function, std::set<std::string>& shared) const
        {
            const size_t code = codeOf(function);
            std::string constants;
            std::string variables;

            for (const size_t place : _original.placesOf(namesMissingIn(function)))
            {
                const ScriptName& name = _original.names()[place];

                if (name.isConstant)
                {
                    constants += std::format("          {};\n", name.said);
                }
                else if (shared.insert(name.name).second)
                {
                    const size_t type = name.isKept ? name.said.find(' ') + 1 : 0;
                    variables += std::format("          eternal {};\n", name.said.substr(type));
                }
            }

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

        void takeStatement(const Place& place)
        {
            if ((place.isStart ? _start : _passes).insert(place.at).second)
            {
                _newStatements.push_back(place);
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
            if (_original.declares(name) && !_copy.declares(name) && _names.insert(name).second)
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

                if (const auto givers = _givers.find(name); givers != _givers.end())
                {
                    std::ranges::for_each(givers->second, [this](const Place& place) { takeStatement(place); });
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
            std::set<std::string> seen;

            for (size_t line = statement.first; line <= statement.last; line++)
            {
                const ScriptStatement one{.first = line, .last = line};

                for (const std::string& name : _original.wordsOf(one))
                {
                    if (!seen.insert(name).second)
                    {
                        continue;
                    }

                    takeFunction(name);
                    takeName(name);

                    // One that has its value from before the statement, not one that this sets first.
                    if (_original.isScratch(name) && !_original.sets(one, name) && !isGiven(one, name))
                    {
                        takeValue(place, name);
                    }
                }
            }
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

                    takeStatement(before);
                    continue;
                }

                if (isGiven(statement, name))
                {
                    takeStatement(before);
                    return;
                }

                const std::string& text = lineAt(statement.first);
                const std::string to = text.substr(0, text.find('='));

                // One of an earlier place's.
                if (!set.insert(to).second)
                {
                    return;
                }

                takeStatement(before);

                if (to == name)
                {
                    return;
                }
            }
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
            return open != std::string::npos &&
                   std::ranges::any_of(GIVERS, [&text, function](std::string_view start)
                                       { return std::string_view(text).substr(function).starts_with(start); }) &&
                   (text.contains("," + name + ",") || text.ends_with("," + name + ")"));
        }

        const ScriptOutline& _original;
        const ScriptOutline& _copy;
        /// <summary>The place of each function, by its name.</summary>
        std::map<std::string, size_t> _functionOf;
        /// <summary>The statements that give each name a value, in the script's order.</summary>
        std::map<std::string, std::vector<Place>> _givers;
        /// <summary>The places of the statements in the script's start and in its passes.</summary>
        std::set<size_t> _start;
        std::set<size_t> _passes;
        /// <summary>Those of the functions they call.</summary>
        std::set<size_t> _functions;
        std::set<std::string> _names;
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
    Carrier carrier(original, copy);
    carrier.take(carry);
    return {.text = carrier.isEmpty() ? std::nullopt : std::optional(carrier.text(title)),
            .isWhole = carrier.hasAll(carry.lines)};
}
