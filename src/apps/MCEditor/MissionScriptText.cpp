#include "stdafx.h"
#include "MissionScriptText.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <limits>
#include <span>
#include <sstream>

#include "OwnScript.h"
#include "abl/MCAblIncludes.h"
#include "network/MCMapPacket.h"
#include "network/MCMapUnits.h"

namespace
{
    /// <summary>The most a text file of a mission has: the longest the game ships has 200 KB.</summary>
    constexpr size_t MOST_TEXT = 4 * 1024 * 1024;
    /// <summary>The most files a script names and lines it has, all told, that are read.</summary>
    constexpr size_t MOST_FILES = 32;
    constexpr size_t MOST_LINES = 200'000;
    /// <summary>The deepest one check is in another.</summary>
    constexpr int32_t MOST_DEPTH = 32;
    constexpr std::string_view SCRIPT_EXTENSION = ".abl";
    /// <summary>How a script's line that includes a file starts.</summary>
    constexpr std::string_view INCLUDE = "#include";
    /// <summary>The game's own names, which every script includes.</summary>
    constexpr std::string_view GAME_NAMES = "misconst.abi";
    constexpr std::string_view CHECK_START = "if(";
    constexpr std::string_view OTHERWISE = "else";
    constexpr std::string_view CHECK_END = "endif";
    /// <summary>What calls the functions of the map maker's own part.</summary>
    constexpr std::array<std::string_view, 3> OWN_CALLS = {"ownstart", "ownpass", "ownlast"};
    constexpr std::string_view FUNCTION = "function ";
    /// <summary>The words that end a line without a semicolon.</summary>
    constexpr std::array<std::string_view, 7> LAST_WORDS = {"then", "else", "do", "code", "var", "const", "type"};

    bool isDigit(char letter)
    {
        return letter >= '0' && letter <= '9';
    }

    /// <summary>Whether a name of a script has <paramref name="letter"/> in it.</summary>
    constexpr std::string_view LINE_COMMENT = "//";

    /// <summary><paramref name="line"/> up to its comment; two strokes in quotes are none.</summary>
    std::string_view withoutComment(std::string_view line)
    {
        bool quoted = false;

        for (size_t at = 0; at < line.size(); at++)
        {
            quoted = quoted != (line[at] == '"');

            if (!quoted && line.substr(at).starts_with(LINE_COMMENT))
            {
                return line.substr(0, at);
            }
        }

        return line;
    }

    /// <summary>Calls <paramref name="use"/> with each line of <paramref name="text"/>, its comment and its blanks off.</summary>
    template <typename Use> void forEachLine(std::string_view text, Use&& use)
    {
        for (size_t at = 0; at < text.size();)
        {
            const size_t end = (std::min)(text.find('\n', at), text.size());
            use(trimmed(withoutComment(text.substr(at, end - at))));
            at = end + 1;
        }
    }

    /// <summary>Where the word, number, quoted text or sign of a script that starts at <paramref name="at"/> ends.</summary>
    size_t wordEnd(std::string_view line, size_t at)
    {
        const auto pastAll = [line](size_t from, auto&& isIn)
        {
            while (from < line.size() && isIn(line[from]))
            {
                from++;
            }

            return from;
        };

        if (line[at] == '"')
        {
            const size_t quote = line.find('"', at + 1);
            return quote == std::string_view::npos ? line.size() : quote + 1;
        }

        if (isDigit(line[at]))
        {
            const size_t end = pastAll(at, isDigit);
            const bool hasPart = end + 1 < line.size() && line[end] == '.' && isDigit(line[end + 1]);
            return hasPart ? pastAll(end + 1, isDigit) : end;
        }

        return isNameLetter(line[at]) ? pastAll(at, isNameLetter) : at + 1;
    }

    /// <summary>
    /// The name in the missions' folder of <paramref name="file"/>, one a script includes (MCAblIncludes): "#include_ "x"" is
    /// relative to that folder, and "#include "data\missions\x"" names it. The path as it is for one from elsewhere.
    /// </summary>
    std::string inMissionsFolder(const std::string& file)
    {
        std::string path = file;
        std::ranges::replace(path, '/', '\\');
        return lowerOf(path).starts_with(MISSIONS_FOLDER) ? path.substr(MISSIONS_FOLDER.size()) : file;
    }

    /// <summary>
    /// <paramref name="text"/> with what it makes of an objective in the game's word for it (misconst.abi):
    /// "setobjectivestatus(0,2)" is "setobjectivestatus(0,failed)".
    /// </summary>
    std::string withOutcomeNamed(std::string text)
    {
        constexpr std::array<std::string_view, 3> Outcomes = {"incomplete", "success", "failed"};
        const auto parts = partsOf(text, "setobjectivestatus(?,?)");
        const int32_t outcome = parts.has_value() ? wholeNumberOf(parts->back()).value_or(-1) : -1;
        const bool isNamed = outcome >= 0 && static_cast<size_t>(outcome) < Outcomes.size();
        return isNamed
                   ? std::format("setobjectivestatus({},{})", parts->front(), Outcomes[static_cast<size_t>(outcome)])
                   : text;
    }

    /// <summary>
    /// <paramref name="text"/> with the number of each unit that joins the player in place of what a save's script has it by
    /// (MCPartInScript): "isdead((joiningunits+1))" is "isdead(537)". Not where the script sets that.
    /// </summary>
    std::string withJoiningNumbered(std::string text)
    {
        const std::string name = lowerOf(MCJoiningUnitsName);
        constexpr int32_t First = MCUnitPartId(0, MCPlayersUnitGroup, 0);
        const auto isOfName = [](char letter)
        { return std::isalnum(static_cast<unsigned char>(letter)) != 0 || letter == '_'; };

        for (size_t at = text.find(name); at != std::string::npos; at = text.find(name, at + 1))
        {
            const size_t after = at + name.size();
            const bool isWhole =
                (at == 0 || !isOfName(text[at - 1])) && (after == text.size() || !isOfName(text[after]));
            const bool isSet = text.compare(after, 1, "=") == 0 && text.compare(after, 2, "==") != 0;

            if (!isWhole || isSet)
            {
                continue;
            }

            const size_t close = text.find(')', after);
            const std::optional<int32_t> place =
                at > 0 && text[at - 1] == '(' && text.compare(after, 1, "+") == 0 && close != std::string::npos
                    ? wholeNumberOf(std::string_view(text).substr(after + 1, close - after - 1))
                    : std::nullopt;

            if (place.has_value())
            {
                text.replace(at - 1, close + 2 - at, std::to_string(First + *place));
            }
            else
            {
                text.replace(at, name.size(), std::to_string(First));
            }
        }

        return text;
    }
}

std::string withoutComments(std::string text)
{
    constexpr std::string_view Start = "/*";
    constexpr std::string_view End = "*/";

    for (size_t at = text.find('/'); at != std::string::npos; at = text.find('/', at + 1))
    {
        const bool isLine = text.compare(at, LINE_COMMENT.size(), LINE_COMMENT) == 0;

        if (!isLine && text.compare(at, Start.size(), Start) != 0)
        {
            continue;
        }

        const size_t close = isLine ? text.find('\n', at) : text.find(End, at + Start.size());
        const size_t end = close == std::string::npos ? text.size() : isLine ? close : close + End.size();
        std::replace_if(
            text.begin() + static_cast<ptrdiff_t>(at), text.begin() + static_cast<ptrdiff_t>(end),
            [](char letter) { return letter != '\n'; }, ' ');
        at = end - 1;
    }

    return text;
}

std::string_view trimmed(std::string_view text)
{
    constexpr std::string_view Blank = " \t\f\v\r\n";
    const size_t first = text.find_first_not_of(Blank);
    return first == std::string_view::npos ? std::string_view()
                                           : text.substr(first, text.find_last_not_of(Blank) - first + 1);
}

std::string lowerOf(std::string_view text)
{
    std::string lower(text);
    std::ranges::transform(lower, lower.begin(),
                           [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    return lower;
}

bool isFileName(std::string_view name)
{
    return !name.empty() && name != "." && name != ".." && name.find_first_of("\\/:") == std::string_view::npos;
}

std::optional<std::string> gameTextOf(const GameFileReader& read, std::string_view folder, std::string_view name,
                                      std::string_view extension)
{
    if (!isFileName(name))
    {
        return std::nullopt;
    }

    const std::optional<std::vector<uint8_t>> bytes = read(std::format("{}{}{}", folder, name, extension));

    if (!bytes.has_value() || bytes->size() > MOST_TEXT)
    {
        return std::nullopt;
    }

    std::string text(bytes->begin(), bytes->end());
    std::erase_if(text, [](char letter) { return letter == '\r' || letter == '\0'; });
    return text;
}

OwnPart ownPartOf(const GameFileReader& read, const std::string& name)
{
    const std::string script = gameTextOf(read, MISSIONS_FOLDER, name, SCRIPT_EXTENSION).value_or(std::string());
    const std::string suffix = lowerOf(OWN_SCRIPT_SUFFIX);
    const std::vector<std::string> included = MCAblIncludes(script, MISSIONS_FOLDER);
    const auto part =
        std::ranges::find_if(included, [&suffix](const std::string& file) { return lowerOf(file).ends_with(suffix); });
    return part != included.end() ? OwnPart{.file = inMissionsFolder(*part), .isNamed = true}
                                  : OwnPart{.file = name + OWN_SCRIPT_SUFFIX};
}

FitText::FitText(std::string_view text)
{
    std::vector<Value>* values = nullptr;
    forEachLine(text.substr(0, MCFitTextEnd(text)),
                [this, &values](std::string_view line)
                {
                    const size_t close = line.find(']');

                    if (line.starts_with('[') && close != std::string_view::npos)
                    {
                        // The game takes the first of two.
                        const auto [block, isNew] = _blocks.try_emplace(lowerOf(line.substr(1, close - 1)));
                        values = isNew ? &block->second : nullptr;
                        return;
                    }

                    const size_t equals = line.find('=');

                    if (equals == std::string_view::npos || values == nullptr)
                    {
                        return;
                    }

                    // "st Name = "x"", "l[12] Mates = 1, 2": the key is the last word before the sign.
                    const std::string_view typed = trimmed(line.substr(0, equals));
                    std::string_view value = trimmed(line.substr(equals + 1));

                    if (value.starts_with('"'))
                    {
                        value = value.substr(1, (std::min)(value.find('"', 1), value.size()) - 1);
                    }

                    values->push_back(
                        {.key = lowerOf(typed.substr(typed.find_last_of(" \t") + 1)), .value = std::string(value)});
                });
}

std::optional<std::string> FitText::find(std::string_view block, std::string_view key) const
{
    const auto found = _blocks.find(lowerOf(block));

    if (found == _blocks.end())
    {
        return std::nullopt;
    }

    const auto value = std::ranges::find(found->second, lowerOf(key), &Value::key);
    return value != found->second.end() ? std::optional(value->value) : std::nullopt;
}

std::optional<double> FitText::number(std::string_view block, std::string_view key) const
{
    const std::optional<std::string> value = find(block, key);

    if (!value.has_value())
    {
        return std::nullopt;
    }

    char* end = nullptr;
    const double number = std::strtod(value->c_str(), &end);
    return end != value->c_str() && std::isfinite(number) ? std::optional(number) : std::nullopt;
}

int32_t FitText::whole(std::string_view block, std::string_view key, int32_t otherwise) const
{
    const double value = number(block, key).value_or(otherwise);
    const bool fits = value >= (std::numeric_limits<int32_t>::min)() && value <= (std::numeric_limits<int32_t>::max)();
    return fits ? static_cast<int32_t>(value) : otherwise;
}

bool FitText::isTrue(std::string_view block, std::string_view key) const
{
    const std::string value = find(block, key).value_or(std::string());
    return value.starts_with('T') || value.starts_with('t') || whole(block, key) != 0;
}

bool isNameLetter(char letter)
{
    return isDigit(letter) || letter == '_' || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
}

std::optional<int32_t> wholeNumberOf(std::string_view text)
{
    // "-5056.0" is whole too.
    if (const size_t point = text.find('.'); point != std::string_view::npos)
    {
        if (text.find_first_not_of('0', point + 1) != std::string_view::npos)
        {
            return std::nullopt;
        }

        text = text.substr(0, point);
    }

    int32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

MissionScript::MissionScript(const GameFileReader& read, const std::string& name)
    : _read(read), _ownPart(lowerOf(ownPartOf(read, name).file))
{
    addFile(name, SCRIPT_EXTENSION);
}

void MissionScript::addFile(const std::string& name, std::string_view extension)
{
    if (files.size() + missing.size() >= MOST_FILES)
    {
        hasMoreFiles = true;
        return;
    }

    const std::string file = std::format("{}{}", name, extension);
    const std::optional<std::string> text = gameTextOf(_read, MISSIONS_FOLDER, name, extension);

    if (!text.has_value())
    {
        missing.push_back(file);
        return;
    }

    files.push_back(file);
    std::vector<std::string>& lines = _texts.emplace_back();
    std::istringstream whole(*text);

    for (std::string line; std::getline(whole, line);)
    {
        lines.push_back(line);
    }

    addText(*text, files.size() - 1);
}

void MissionScript::addText(const std::string& text, size_t file)
{
    ScriptLine current;
    int32_t lineNumber = 0;
    int32_t open = 0;

    const auto end = [&]
    {
        if (!current.text.empty())
        {
            current.text = withJoiningNumbered(withOutcomeNamed(std::move(current.text)));
            addLine(std::move(current));
        }

        current = ScriptLine();
        open = 0;
    };

    forEachLine(withoutComments(text),
                [&](std::string_view line)
                {
                    lineNumber++;

                    for (size_t at = 0; at < line.size();)
                    {
                        if (line[at] == ' ' || line[at] == '\t')
                        {
                            at++;
                            continue;
                        }

                        const std::string_view word = line.substr(at, wordEnd(line, at) - at);
                        const bool spaced = at > 0 && (line[at - 1] == ' ' || line[at - 1] == '\t');
                        at += word.size();

                        if (word == ";")
                        {
                            end();
                            continue;
                        }

                        if (current.text.empty())
                        {
                            current.file = file;
                            current.line = lineNumber;
                        }
                        else
                        {
                            const auto isWord = [](char letter) { return isNameLetter(letter) || letter == '"'; };
                            current.text += isWord(current.text.back()) && isWord(word.front()) ? " " : "";
                            current.said += spaced || at == word.size() ? " " : "";
                        }

                        const std::string lower = lowerOf(word);
                        current.lastLine = lineNumber;
                        current.text += lower;
                        current.said += word;
                        open += word == "(" ? 1 : word == ")" ? -1 : 0;

                        if ((open <= 0 && std::ranges::contains(LAST_WORDS, lower)) ||
                            (word == ":" && current.text.starts_with("case ")))
                        {
                            end();
                        }
                    }

                    // A line ends without its semicolon too, but for a check, which may go on.
                    if (open <= 0 && !current.text.starts_with(CHECK_START))
                    {
                        end();
                    }
                });

    end();
}

void MissionScript::addLine(ScriptLine line)
{
    if (const std::vector<std::string> included =
            line.text.starts_with(INCLUDE) ? MCAblIncludes(line.text, MISSIONS_FOLDER) : std::vector<std::string>();
        !included.empty())
    {
        const std::string name = inMissionsFolder(included.front());

        if (name == _ownPart && gameTextOf(_read, MISSIONS_FOLDER, name, {}).has_value())
        {
            ownPart = name;
        }
        else if (name != GAME_NAMES)
        {
            addFile(name, {});
        }

        return;
    }

    if (lines.size() + ownCalls.size() >= MOST_LINES)
    {
        hasMoreLines = true;
        return;
    }

    _hasOwnFunctions =
        _hasOwnFunctions || (line.text.starts_with(FUNCTION) &&
                             std::ranges::contains(OWN_CALLS, std::string_view(line.text).substr(FUNCTION.size())));

    if (line.text == OWN_STARTED || line.text == OWN_NOT_STARTED ||
        (!_hasOwnFunctions && std::ranges::contains(OWN_CALLS, line.text)))
    {
        ownCalls.push_back({.line = std::move(line), .before = lines.size()});
        return;
    }

    lines.push_back(std::move(line));
}

std::vector<ScriptCheck> MissionScript::checks() const
{
    std::vector<ScriptCheck> all;

    for (size_t at = 0; at < lines.size(); at++)
    {
        // One "endif" too many ends nothing.
        std::vector<ScriptCheck> next = checksFrom(at, 0);
        std::ranges::move(next, std::back_inserter(all));
    }

    return all;
}

std::vector<ScriptCheck> MissionScript::checksFrom(size_t& at, int32_t depth) const
{
    std::vector<ScriptCheck> found;

    while (at < lines.size() && lines[at].text != OTHERWISE && lines[at].text != CHECK_END)
    {
        ScriptCheck check{.line = at};
        const bool isCheck = lines[at].text.starts_with(CHECK_START) && depth < MOST_DEPTH;
        at++;

        if (isCheck)
        {
            check.then = checksFrom(at, depth + 1);

            if (at < lines.size() && lines[at].text == OTHERWISE)
            {
                at++;
                check.otherwise = checksFrom(at, depth + 1);
            }

            if (at < lines.size() && lines[at].text == CHECK_END)
            {
                at++;
            }
        }

        found.push_back(std::move(check));
    }

    return found;
}

std::string MissionScript::placeOf(const ScriptLine& line) const
{
    return std::format("{}, line {}", files[line.file], line.line);
}

std::string MissionScript::textOf(size_t first, size_t last) const
{
    const ScriptLine& start = lines[first];
    const ScriptLine& end = lines[last];
    const bool isShared =
        (first > 0 && lines[first - 1].file == start.file && lines[first - 1].lastLine == start.line) ||
        (last + 1 < lines.size() && lines[last + 1].file == end.file && lines[last + 1].line == end.lastLine);
    const bool isInOne = std::ranges::all_of(std::span(lines).subspan(first, last + 1 - first),
                                             [&start](const ScriptLine& line) { return line.file == start.file; });
    std::string text;

    if (!isShared && isInOne)
    {
        const std::vector<std::string>& texts = _texts[start.file];
        int32_t from = start.line;

        // What the map maker says of it stands right above.
        while (from > 1 && trimmed(texts[static_cast<size_t>(from) - 2]).starts_with(LINE_COMMENT))
        {
            from--;
        }

        for (int32_t line = from; line <= end.lastLine; line++)
        {
            text += texts[static_cast<size_t>(line) - 1] + "\n";
        }

        return text;
    }

    for (const ScriptLine& line : std::span(lines).subspan(first, last + 1 - first))
    {
        const std::vector<std::string> words = scriptWords(line.text);
        const bool isOpen = !words.empty() && std::ranges::contains(LAST_WORDS, words.back());
        text += line.said + (isOpen ? "\n" : ";\n");
    }

    return text;
}

std::vector<std::string> scriptWords(std::string_view text)
{
    std::vector<std::string> words;

    for (size_t at = 0; at < text.size();)
    {
        const size_t end = wordEnd(text, at);

        if (!std::isspace(static_cast<unsigned char>(text[at])))
        {
            words.emplace_back(text.substr(at, end - at));
        }

        at = end;
    }

    return words;
}

std::string withNamesAfter(const std::string& text, const std::set<std::string>& names, std::string_view before)
{
    // As long as the text, with blanks for its comments.
    const std::string read = lowerOf(withoutComments(text));
    const std::vector<std::string> words = scriptWords(read);
    const std::set<std::string_view> taken(words.begin(), words.end());
    std::string added(before);

    while (std::ranges::any_of(names, [&](const std::string& name) { return taken.contains(lowerOf(added) + name); }))
    {
        added += before;
    }

    std::string renamed;

    for (size_t at = 0; at < text.size();)
    {
        const size_t end = wordEnd(read, at);
        renamed += (names.contains(read.substr(at, end - at)) ? added : std::string()) + text.substr(at, end - at);
        at = end;
    }

    return renamed;
}

std::optional<std::vector<std::string>> partsOf(std::string_view text, std::string_view form)
{
    constexpr char AnyNumber = '?';
    constexpr char AnyName = '@';
    std::vector<std::string> parts;
    size_t at = 0;

    for (size_t i = 0; i < form.size(); i++)
    {
        if (form[i] != AnyNumber && form[i] != AnyName)
        {
            if (at >= text.size() || text[at] != form[i])
            {
                return std::nullopt;
            }

            at++;
            continue;
        }

        const size_t start = at;

        if (form[i] == AnyNumber)
        {
            at += at < text.size() && text[at] == '-' ? 1 : 0;

            if (at >= text.size() || !isDigit(text[at]))
            {
                return std::nullopt;
            }

            at = wordEnd(text, at);
        }
        else
        {
            if (at >= text.size() || !isNameLetter(text[at]) || isDigit(text[at]))
            {
                return std::nullopt;
            }

            at = wordEnd(text, at);
            // What the form's name ends with ("@alignment") isn't of the part.
            const std::string_view rest = form.substr(i + 1);
            const size_t ending = std::ranges::find_if_not(rest, isNameLetter) - rest.begin();

            if (at - start <= ending)
            {
                return std::nullopt;
            }

            at -= ending;
        }

        parts.emplace_back(text.substr(start, at - start));
    }

    return at == text.size() ? std::optional(std::move(parts)) : std::nullopt;
}
