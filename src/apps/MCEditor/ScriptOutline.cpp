#include "stdafx.h"
#include "ScriptOutline.h"

#include <algorithm>
#include <array>
#include <span>

#include "OwnScript.h"

namespace
{
    constexpr std::string_view CONSTANTS = "const";
    constexpr std::string_view TYPES = "type";
    constexpr std::string_view VARIABLES = "var";
    constexpr std::string_view CODE = "code";
    constexpr std::string_view FUNCTION = "function ";
    constexpr std::string_view START_FUNCTION = "function init";
    constexpr std::string_view FUNCTION_END = "endfunction";
    constexpr std::string_view MODULE_END = "endmodule";
    constexpr std::string_view OTHERWISE = "else";
    /// <summary>What comes before the type of a variable that keeps its value.</summary>
    constexpr std::string_view EVERYONES = "eternal";
    constexpr std::array<std::string_view, 2> STORAGES = {EVERYONES, "static"};

    /// <summary>How a statement that has others in it starts, and how the line that ends it does.</summary>
    constexpr std::array<std::string_view, 5> OPENINGS = {"if", "for", "while", "repeat", "switch"};
    constexpr std::array<std::string_view, 5> CLOSINGS = {"endif", "endfor", "endwhile", "until", "endswitch"};

    bool isNameStart(char letter)
    {
        return letter == '_' || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
    }

    std::string firstWordOf(const ScriptLine& line)
    {
        const std::vector<std::string> words = scriptWords(line.text);
        return words.empty() ? std::string() : words.front();
    }
}

ScriptOutline::ScriptOutline(const MissionScript& script) : _script(script)
{
    const std::vector<ScriptLine>& lines = script.lines;
    std::string_view part;

    for (size_t at = 0; at < lines.size(); at++)
    {
        const std::string& text = lines[at].text;

        if (text.starts_with(FUNCTION))
        {
            const auto isEnd = [](const ScriptLine& line) { return line.text == FUNCTION_END; };
            const auto end = static_cast<size_t>(
                std::find_if(lines.begin() + static_cast<ptrdiff_t>(at), lines.end(), isEnd) - lines.begin());

            if (text == START_FUNCTION)
            {
                const auto code = static_cast<size_t>(std::ranges::find(lines.begin() + static_cast<ptrdiff_t>(at),
                                                                        lines.begin() + static_cast<ptrdiff_t>(end),
                                                                        CODE, &ScriptLine::text) -
                                                      lines.begin());
                _start = code < end ? statementsOf(code + 1, end) : std::vector<ScriptStatement>();
            }
            else if (end < lines.size())
            {
                _functions.push_back({.first = at, .last = end});
            }

            at = end;
            part = {};
        }
        else if (text == CODE)
        {
            const auto isEnd = [](const ScriptLine& line) { return line.text.starts_with(MODULE_END); };
            const auto end = static_cast<size_t>(
                std::find_if(lines.begin() + static_cast<ptrdiff_t>(at), lines.end(), isEnd) - lines.begin());
            _passes = statementsOf(at + 1, end);
            break;
        }
        else if (text == CONSTANTS || text == TYPES || text == VARIABLES)
        {
            part = text;
        }
        else if (part == CONSTANTS || part == VARIABLES)
        {
            addNames(at, part == CONSTANTS);
        }
    }
}

MCOptionalRef<const ScriptName> ScriptOutline::nameOf(std::string_view name) const
{
    const auto found = _declared.find(name);
    return found != _declared.end() ? MCOptionalRef<const ScriptName>(_names[found->second]) : std::nullopt;
}

bool ScriptOutline::declaresSame(const ScriptName& name) const
{
    const MCOptionalRef<const ScriptName> own = nameOf(name.name);
    return own.has_value() && own->get().kind == name.kind && own->get().isConstant == name.isConstant &&
           own->get().isKept == name.isKept;
}

bool ScriptOutline::hides(const ScriptName& name) const
{
    const MCOptionalRef<const ScriptName> own = nameOf(name.name);
    return name.isEveryones && own.has_value() && !own->get().isEveryones;
}

bool ScriptOutline::isScratch(std::string_view name) const
{
    const MCOptionalRef<const ScriptName> own = nameOf(name);
    return own.has_value() && !own->get().isConstant && !own->get().isKept;
}

std::vector<ScriptStatement> ScriptOutline::statementsIn(const ScriptStatement& statement) const
{
    std::vector<ScriptStatement> inside = statementsOf(statement.first + 1, statement.last);
    const auto isElse = [this](const ScriptStatement& one) { return _script.lines[one.first].text == OTHERWISE; };
    inside.erase(std::ranges::find_if(inside, isElse), inside.end());
    return inside;
}

std::set<size_t> ScriptOutline::placesOf(const std::set<std::string>& names) const
{
    std::set<size_t> places;

    for (const std::string& name : names)
    {
        if (const auto found = _declared.find(name); found != _declared.end())
        {
            places.insert(found->second);
        }
    }

    return places;
}

MCOptionalRef<const ScriptStatement> ScriptOutline::statementWith(const std::vector<ScriptStatement>& part, size_t line)
{
    const auto after = std::ranges::upper_bound(part, line, {}, &ScriptStatement::first);
    return after != part.begin() && std::prev(after)->has(line)
               ? MCOptionalRef<const ScriptStatement>(*std::prev(after))
               : std::nullopt;
}

std::set<std::string> ScriptOutline::wordsOf(const ScriptStatement& statement) const
{
    std::set<std::string> found;

    for (const ScriptLine& line :
         std::span(_script.lines).subspan(statement.first, statement.last + 1 - statement.first))
    {
        for (std::string& word : scriptWords(line.text))
        {
            if (isNameStart(word.front()))
            {
                found.insert(std::move(word));
            }
        }
    }

    return found;
}

bool ScriptOutline::sets(const ScriptStatement& statement, std::string_view name) const
{
    return std::ranges::any_of(std::span(_script.lines).subspan(statement.first, statement.last + 1 - statement.first),
                               [name](const ScriptLine& line)
                               {
                                   const std::string& text = line.text;
                                   const std::string_view after =
                                       std::string_view(text).substr((std::min)(name.size(), text.size()));
                                   return text.starts_with(name) &&
                                          (after.starts_with('=') || (after.starts_with('[') && after.contains("]=")));
                               });
}

std::optional<size_t> ScriptOutline::returnIn(const ScriptStatement& statement) const
{
    constexpr std::string_view Return = "return";

    for (size_t line = statement.first; line <= statement.last; line++)
    {
        if (firstWordOf(_script.lines[line]) == Return)
        {
            return line;
        }
    }

    return std::nullopt;
}

bool ScriptOutline::isSavesCall(const OwnCall& call) const
{
    constexpr std::string_view Once = "if(not ownstarted)then";
    // The first of the checks that every save writes after the two.
    constexpr std::string_view Forces = "if(isdeadorfled(player_force))then";
    const auto textOf = [this](const ScriptStatement& one) -> const std::string&
    { return _script.lines[one.first].text; };

    if (_passes.empty() || call.before < _passes.front().first)
    {
        return false;
    }

    // The statement of the line before it, when it goes on after it.
    const MCOptionalRef<const ScriptStatement> before = statementWith(_passes, call.before - 1);
    const bool isInside = before.has_value() && before->get().last >= call.before;

    if (call.line.text == lowerOf(OWN_LAST_FUNCTION))
    {
        // But for the result, which the pass ends with.
        return !isInside && call.before >= _passes.back().first;
    }

    const auto forces = std::ranges::find(_passes, Forces, textOf);
    const bool isBeforeChecks = forces == _passes.end() || call.before <= forces->first;

    const auto areAll = [this](std::string_view text, const auto& isPlace)
    {
        return std::ranges::all_of(_script.ownCalls,
                                   [&](const OwnCall& one) { return one.line.text != text || isPlace(one.before); });
    };

    if (call.line.text != lowerOf(OWN_START_FUNCTION))
    {
        return !isInside && isBeforeChecks &&
               areAll(lowerOf(OWN_START_FUNCTION), [&call](size_t at) { return at <= call.before; });
    }

    // It is said there alone that it was called, and that it wasn't as the mission starts alone.
    const auto isHere = [&call](size_t at) { return at == call.before; };
    const auto isAtStart = [this](size_t at)
    { return !_start.empty() && at >= _start.front().first && at <= _start.back().last + 1; };
    const bool isOnce = std::ranges::contains(_script.ownCalls, OWN_STARTED,
                                              [](const OwnCall& one) -> const std::string& { return one.line.text; }) &&
                        areAll(OWN_STARTED, isHere) && areAll(OWN_NOT_STARTED, isAtStart);

    // "if (NOT OwnStarted) then", "endif;".
    return isInside && isBeforeChecks && isOnce && textOf(before->get()) == Once &&
           before->get().last == before->get().first + 1;
}

void ScriptOutline::addNames(size_t line, bool isConstant)
{
    const std::vector<std::string> words = scriptWords(_script.lines[line].said);

    if (words.empty())
    {
        return;
    }

    if (isConstant)
    {
        const std::string name = lowerOf(words.front());
        _declared.try_emplace(name, _names.size());
        _names.push_back({.name = name,
                          .said = _script.lines[line].said,
                          .kind = _script.lines[line].text.substr(name.size()),
                          .isConstant = true});
        return;
    }

    // "static integer[12] TeamList, Others": how it is kept, its type with its sizes, and the names.
    const bool hasStorage = std::ranges::contains(STORAGES, lowerOf(words.front()));
    size_t at = hasStorage ? 2 : 1;

    if (at < words.size() && words[at] == "[")
    {
        at = static_cast<size_t>(std::ranges::find(words, "]") - words.begin()) + 1;
    }

    const auto typeFrom = [&words, at](size_t first)
    {
        std::string type;

        for (size_t word = first; word < (std::min)(at, words.size()); word++)
        {
            const bool isSign = !isNameStart(words[word].front());
            type += (type.empty() || isSign || type.ends_with('[') ? "" : " ") + words[word];
        }

        return type;
    };

    const std::string type = typeFrom(0);
    const std::string kind = lowerOf(typeFrom(hasStorage ? 1 : 0));
    const bool isEveryones = lowerOf(words.front()) == EVERYONES;

    for (; at < words.size(); at++)
    {
        if (isNameStart(words[at].front()))
        {
            _declared.try_emplace(lowerOf(words[at]), _names.size());
            _names.push_back({.name = lowerOf(words[at]),
                              .said = type + " " + words[at],
                              .kind = kind,
                              .isKept = hasStorage,
                              .isEveryones = isEveryones});
        }
    }
}

std::vector<ScriptStatement> ScriptOutline::statementsOf(size_t first, size_t end) const
{
    std::vector<ScriptStatement> statements;
    int32_t depth = 0;

    for (size_t at = first; at < end; at++)
    {
        const std::string word = firstWordOf(_script.lines[at]);

        if (depth == 0)
        {
            statements.push_back({.first = at, .last = at});
        }

        depth += std::ranges::contains(OPENINGS, word) ? 1 : 0;
        depth -= depth > 0 && std::ranges::contains(CLOSINGS, word) ? 1 : 0;
        statements.back().last = at;
    }

    return statements;
}
