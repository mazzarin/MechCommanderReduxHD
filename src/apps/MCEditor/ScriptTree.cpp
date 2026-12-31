#include "stdafx.h"
#include "ScriptTree.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <utility>

namespace
{
    /// <summary>As deep as no script's statements or values go, but one made to.</summary>
    constexpr int32_t DEEPEST = 100;
    /// <summary>As many sums, products and "and"s and "or"s as no statement has: each is a level of what is read of it.</summary>
    constexpr int32_t MOST_LINKS = 500;
    /// <summary>Longer than any name or text of a script.</summary>
    constexpr size_t LONGEST = 1000;
    /// <summary>How many values all the cases of a script compare with, each time with all that those are made of.</summary>
    constexpr size_t MOST_COPIED = 100'000;

    struct Word
    {
        std::string text;
        size_t line = 0;
    };

    /// <summary>What ends the reading: a word the script shouldn't have there.</summary>
    struct Unread
    {
        std::string what;
    };

    bool isNameStart(char letter)
    {
        return (letter >= 'a' && letter <= 'z') || letter == '_';
    }

    bool isDigit(char letter)
    {
        return letter >= '0' && letter <= '9';
    }

    bool isName(std::string_view word)
    {
        return !word.empty() && isNameStart(word.front());
    }

    bool isOneOf(std::string_view word, std::string_view signs)
    {
        return word.size() == 1 && signs.contains(word.front());
    }

    std::vector<Word> wordsOf(std::span<const ScriptLine> lines)
    {
        std::vector<Word> words;

        for (size_t line = 0; line < lines.size(); line++)
        {
            const size_t first = words.size();

            for (std::string& text : scriptWords(lines[line].text))
            {
                if (text.size() > LONGEST)
                {
                    throw Unread{lines[line].said.substr(0, LONGEST)};
                }

                // "==", "<>", "<=" and ">=" are one.
                const bool isSecond = words.size() > first && ((text == "=" && isOneOf(words.back().text, "=<>")) ||
                                                               (text == ">" && words.back().text == "<"));

                if (isSecond)
                {
                    words.back().text += text;
                    continue;
                }

                words.push_back({.text = std::move(text), .line = line});
            }
        }

        return words;
    }

    class ScriptReader
    {
    public:
        explicit ScriptReader(std::span<const ScriptLine> lines) : _lines(lines), _words(wordsOf(lines)) {}

        std::vector<ScriptFunction> functions()
        {
            std::vector<ScriptFunction> functions;

            while (_at < _words.size())
            {
                if (!takes("function"))
                {
                    fail();
                }

                functions.push_back(function());
            }

            return functions;
        }

    private:
        const std::string& next(size_t past = 0) const
        {
            static const std::string None;
            return _at + past < _words.size() ? _words[_at + past].text : None;
        }

        bool takes(std::string_view word)
        {
            const bool isIt = next() == word;
            _at += isIt ? 1 : 0;
            return isIt;
        }

        void needs(std::string_view word)
        {
            if (!takes(word))
            {
                fail();
            }
        }

        std::string take()
        {
            if (_at >= _words.size())
            {
                fail();
            }

            return _words[_at++].text;
        }

        [[noreturn]] void fail() const
        {
            throw Unread{_at < _words.size() ? _lines[_words[_at].line].said : std::string("the end")};
        }

        size_t line() const { return _at < _words.size() ? _words[_at].line : _lines.size(); }

        ScriptFunction function()
        {
            ScriptFunction read{.name = take()};

            if (next() == "(")
            {
                fail();
            }

            // The mission's script has them all.
            while (next() == "const" || (_at < _words.size() && next() != "var" && next() != "code"))
            {
                _at++;
            }

            if (takes("var"))
            {
                while (_at < _words.size() && next() != "code")
                {
                    read.variables.push_back(variable());
                }
            }

            needs("code");
            read.steps = steps({"endfunction"}, 0);
            needs("endfunction");
            return read;
        }

        /// <summary>"static integer[12] TeamList".</summary>
        ScriptVariable variable()
        {
            const size_t at = line();
            ScriptVariable read;
            read.isEveryones = takes("eternal");
            read.isKept = takes("static") || read.isEveryones;
            read.type = take();

            if (takes("["))
            {
                read.isList = true;

                while (_at < _words.size() && !takes("]"))
                {
                    _at++;
                }
            }

            const std::string name = take();

            if (!isName(name))
            {
                _at--;
                fail();
            }

            // As its author wrote it: the last word of the line.
            const std::string& said = _lines[at].said;
            const size_t start = said.find_last_of(" ]\t");
            read.said = start != std::string::npos ? said.substr(start + 1) : name;

            if (lowerOf(read.said) != name)
            {
                read.said = name;
            }

            return read;
        }

        std::vector<ScriptStep> steps(std::initializer_list<std::string_view> ends, int32_t depth)
        {
            if (depth > DEEPEST)
            {
                fail();
            }

            std::vector<ScriptStep> read;

            while (_at < _words.size() && !std::ranges::contains(ends, std::string_view(next())))
            {
                read.push_back(step(depth));
            }

            return read;
        }

        ScriptStep step(int32_t depth)
        {
            using enum ScriptStep::Kind;
            ScriptStep read;
            read.line = line();
            _links = 0;

            if (takes("if"))
            {
                read.kind = Check;
                read.value = value(0);
                needs("then");
                read.then = steps({"else", "endif"}, depth + 1);

                if (takes("else"))
                {
                    read.otherwise = steps({"endif"}, depth + 1);
                }

                needs("endif");
                return read;
            }

            if (takes("for"))
            {
                read.kind = Count;
                read.target = {.kind = ScriptValue::Kind::Name, .word = take()};
                needs("=");
                read.value = value(0);
                needs("to");
                read.last = value(0);
                needs("do");
                read.then = steps({"endfor"}, depth + 1);
                needs("endfor");
                return read;
            }

            if (takes("while"))
            {
                read.kind = Repeat;
                read.value = value(0);
                needs("do");
                read.then = steps({"endwhile"}, depth + 1);
                needs("endwhile");
                return read;
            }

            if (takes("switch"))
            {
                return choice(read.line, depth);
            }

            if (takes("return"))
            {
                read.kind = Return;

                if (next() == "(")
                {
                    read.value = value(0);
                }

                return read;
            }

            if (!isName(next()))
            {
                fail();
            }

            read.target = named(0);

            if (takes("="))
            {
                read.kind = Set;
                read.value = value(0);

                if (read.target.kind == ScriptValue::Kind::Call)
                {
                    fail();
                }

                return read;
            }

            read.kind = Call;
            return read;
        }

        /// <summary>"switch (x) case 1: ... endcase; default: ... endswitch;" as checks.</summary>
        ScriptStep choice(size_t at, int32_t depth)
        {
            const ScriptValue of = value(0);
            std::vector<ScriptStep> cases;
            std::vector<ScriptStep> otherwise;
            bool hasDefault = false;

            // Each is in the one before it.
            const auto inCase = [&] { return depth + static_cast<int32_t>(cases.size()) + 1; };

            while (_at < _words.size() && next() != "endswitch")
            {
                // The last of them has all of the others' checks before it.
                if (hasDefault || inCase() > DEEPEST)
                {
                    fail();
                }

                if (takes("default"))
                {
                    needs(":");
                    hasDefault = true;
                    otherwise = steps({"endcase", "endswitch"}, inCase());
                    takes("endcase");
                    continue;
                }

                ScriptStep one{.kind = ScriptStep::Kind::Check, .line = line()};
                needs("case");

                while (true)
                {
                    if ((_copied += sizeOf(of)) > MOST_COPIED)
                    {
                        fail();
                    }

                    ScriptValue same{.kind = ScriptValue::Kind::Two, .word = "==", .of = {of, value(0)}};
                    one.value =
                        one.value.of.empty() ? std::move(same) : two("or", std::move(one.value), std::move(same));
                    needs(":");

                    if (!takes("case"))
                    {
                        break;
                    }
                }

                one.then = steps({"endcase"}, inCase());
                needs("endcase");
                cases.push_back(std::move(one));
            }

            needs("endswitch");

            if (cases.empty())
            {
                _at--;
                fail();
            }

            for (size_t i = cases.size(); i > 0; i--)
            {
                cases[i - 1].otherwise = std::move(otherwise);
                otherwise.clear();
                otherwise.push_back(std::move(cases[i - 1]));
            }

            otherwise.front().line = at;
            return std::move(otherwise.front());
        }

        // Values, by the order of the game's: what is compared, then + - or, then * / and, then not.

        ScriptValue two(std::string sign, ScriptValue first, ScriptValue second)
        {
            if (++_links > MOST_LINKS)
            {
                fail();
            }

            return {
                .kind = ScriptValue::Kind::Two, .word = std::move(sign), .of = {std::move(first), std::move(second)}};
        }

        ScriptValue value(int32_t depth)
        {
            constexpr std::array<std::string_view, 6> Compares = {"==", "<>", "<", ">", "<=", ">="};
            ScriptValue read = sum(depth);

            if (std::ranges::contains(Compares, std::string_view(next())))
            {
                std::string sign = take();
                read = two(std::move(sign), std::move(read), sum(depth));
            }

            return read;
        }

        ScriptValue sum(int32_t depth)
        {
            const bool isLess = takes("-");
            takes("+");
            ScriptValue read = product(depth);

            if (isLess)
            {
                read = read.kind == ScriptValue::Kind::Number
                           ? ScriptValue::ofNumber(-read.number, read.isReal)
                           : ScriptValue{.kind = ScriptValue::Kind::Minus, .of = {std::move(read)}};
            }

            while (next() == "+" || next() == "-" || next() == "or")
            {
                std::string sign = take();
                read = two(std::move(sign), std::move(read), product(depth));
            }

            return read;
        }

        ScriptValue product(int32_t depth)
        {
            ScriptValue read = factor(depth);

            while (next() == "*" || next() == "/" || next() == "div" || next() == "mod" || next() == "and")
            {
                std::string sign = take();
                read = two(std::move(sign), std::move(read), factor(depth));
            }

            return read;
        }

        ScriptValue factor(int32_t depth)
        {
            if (depth > DEEPEST)
            {
                fail();
            }

            if (takes("not"))
            {
                return {.kind = ScriptValue::Kind::Not, .of = {factor(depth + 1)}};
            }

            if (takes("("))
            {
                ScriptValue read = value(depth + 1);
                needs(")");
                return read;
            }

            const std::string& word = next();

            if (word.starts_with('"'))
            {
                return {.kind = ScriptValue::Kind::Text, .word = take()};
            }

            if (!word.empty() && (isDigit(word.front()) || word.front() == '.'))
            {
                char* end = nullptr;
                const double number = std::strtod(word.c_str(), &end);

                if (end != word.c_str() + word.size() || !std::isfinite(number))
                {
                    fail();
                }

                const bool isReal = word.find_first_of(".e") != std::string::npos;
                _at++;
                return ScriptValue::ofNumber(number, isReal);
            }

            if (!isName(word))
            {
                fail();
            }

            return named(depth);
        }

        /// <summary>A name, with what it is given or its places.</summary>
        ScriptValue named(int32_t depth)
        {
            ScriptValue read{.kind = ScriptValue::Kind::Name, .word = take()};
            const bool isCall = next() == "(";

            if (!isCall && next() != "[")
            {
                return read;
            }

            read.kind = isCall ? ScriptValue::Kind::Call : ScriptValue::Kind::Place;
            const std::string_view end = isCall ? ")" : "]";
            _at++;

            while (!takes(end))
            {
                read.of.push_back(value(depth + 1));

                if (next() != end)
                {
                    needs(",");
                }
            }

            // A place needs its number.
            if (!isCall && read.of.empty())
            {
                fail();
            }

            return read;
        }

        std::span<const ScriptLine> _lines;
        std::vector<Word> _words;
        size_t _at = 0;
        /// <summary>How many of two values the statement being read has.</summary>
        int32_t _links = 0;
        size_t _copied = 0;
    };
}

std::string textOf(const ScriptValue& value)
{
    using enum ScriptValue::Kind;
    const auto listed = [&value]
    {
        std::string texts;

        for (const ScriptValue& one : value.of)
        {
            texts += (texts.empty() ? "" : ",") + textOf(one);
        }

        return texts;
    };

    switch (value.kind)
    {
        case Number:
            return std::format("{}", value.number);
        case Text:
        case Name:
            return value.word;
        case Place:
            return std::format("{}[{}]", value.word, listed());
        case Call:
            return std::format("{}({})", value.word, listed());
        case Not:
            return std::format("not {}", textOf(value.of.front()));
        case Minus:
            return std::format("-{}", textOf(value.of.front()));
        case Two:
            return std::format("({} {} {})", textOf(value.of[0]), value.word, textOf(value.of[1]));
    }

    return {};
}

size_t sizeOf(const ScriptValue& value)
{
    size_t size = 1;
    std::ranges::for_each(value.of, [&size](const ScriptValue& one) { size += sizeOf(one); });
    return size;
}

std::expected<std::vector<ScriptFunction>, std::string> scriptFunctionsOf(std::span<const ScriptLine> lines)
{
    try
    {
        return ScriptReader(lines).functions();
    }
    catch (const Unread& unread)
    {
        return std::unexpected(unread.what);
    }
    catch (const std::exception& error)
    {
        // The machine has no room for it: the script stays as it is.
        return std::unexpected(error.what());
    }
}
