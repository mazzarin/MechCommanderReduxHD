#include "stdafx.h"
#include "OwnScript.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "GameFiles.h"
#include "MoverObject.h"
#include "mission/MCOrdersScript.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    std::string unitScriptPath(const std::string& script)
    {
        return "data\\missions\\warriors\\" + script + ".abl";
    }

    bool isNameLetter(char letter)
    {
        return std::isalnum(static_cast<unsigned char>(letter)) != 0 || letter == '_';
    }

    /// <summary>What comes after <paramref name="word"/> at the start of <paramref name="line"/>, past the spaces.</summary>
    std::optional<std::string_view> after(std::string_view line, std::string_view word)
    {
        const auto isSame = [](char a, char b)
        { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); };

        if (line.size() < word.size() || !std::ranges::equal(line.substr(0, word.size()), word, isSame) ||
            (line.size() > word.size() && isNameLetter(line[word.size()])))
        {
            return std::nullopt;
        }

        line.remove_prefix(word.size());
        line.remove_prefix((std::min)(line.find_first_not_of(" \t"), line.size()));
        return line;
    }

    /// <summary>Whether <paramref name="fits"/> holds of a line of <paramref name="text"/>, past the spaces it starts with.</summary>
    bool hasLine(std::string_view text, auto&& fits)
    {
        return std::ranges::any_of(text | std::views::split('\n'),
                                   [&fits](const auto& part)
                                   {
                                       std::string_view line(part.begin(), part.end());
                                       line.remove_prefix((std::min)(line.find_first_not_of(" \t"), line.size()));
                                       return fits(line);
                                   });
    }

    /// <summary>Whether <paramref name="text"/> has the function <paramref name="name"/>, at the start of a line.</summary>
    bool hasFunction(std::string_view text, std::string_view name)
    {
        return hasLine(text,
                       [name](std::string_view line)
                       {
                           const std::optional<std::string_view> named = after(line, "function");
                           return named.has_value() && after(*named, name).has_value();
                       });
    }

    /// <summary>Whether <paramref name="text"/> has the statement <paramref name="statement"/>, at the start of a line.</summary>
    bool hasStatement(std::string_view text, std::string_view statement)
    {
        return hasLine(text, [statement](std::string_view line) { return after(line, statement).has_value(); });
    }
}

CString ownScriptPath(const CString& name)
{
    return EditorDataPath() + "\\Data\\Missions\\" + name + OWN_SCRIPT_SUFFIX;
}

OwnScript ownScriptOf(const CString& name)
{
    const std::optional<std::vector<uint8_t>> bytes = FileBytes(ownScriptPath(name));

    if (!bytes.has_value())
    {
        return {};
    }

    const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    return {.isThere = true,
            .starts = hasFunction(text, OWN_START_FUNCTION),
            .passes = hasFunction(text, OWN_PASS_FUNCTION)};
}

OwnScript ownScriptIn(const CString& name)
{
    const std::vector<uint8_t> bytes =
        FileBytes(EditorDataPath() + "\\Data\\Missions\\" + name + ".abl").value_or(std::vector<uint8_t>());
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const CString include = "#include_ \"" + name + OWN_SCRIPT_SUFFIX + "\"";
    return {.isThere = hasStatement(text, static_cast<LPCTSTR>(include)),
            .starts = hasStatement(text, OWN_START_FUNCTION),
            .passes = hasStatement(text, OWN_PASS_FUNCTION)};
}

bool copyOwnScript(const CString& from, const CString& name)
{
    const std::optional<std::vector<uint8_t>> bytes = from.IsEmpty() ? std::nullopt : FileBytes(ownScriptPath(from));

    return !bytes.has_value() || FileBytes(ownScriptPath(name)) == bytes ||
           ReplaceFileBytes(ownScriptPath(name), *bytes);
}

bool hasUnitScript(const std::string& script)
{
    static constexpr std::string_view OTHER_LETTERS = "-. ";

    if (!std::ranges::all_of(script,
                             [](char letter) { return isNameLetter(letter) || OTHER_LETTERS.contains(letter); }))
    {
        return false;
    }

    const GameFiles files(EditorDataPath() + "\\");
    const std::string path = unitScriptPath(script);
    return files.isLoose(path) || files.isArchived(path) || files.isAdded(path);
}

CString unitScriptsToPack(const EditorMap& map)
{
    const GameFiles files(EditorDataPath() + "\\");
    std::set<std::string> paths;

    for (const EditorObject* unit : map.movers)
    {
        if (const std::string& script = static_cast<const MoverObject*>(unit)->script; !script.empty())
        {
            paths.insert(static_cast<LPCTSTR>(CString(unitScriptPath(script).c_str()).MakeLower()));
        }
    }

    CString lines;

    for (const std::string& path : paths)
    {
        if (files.isLoose(path))
        {
            lines += CString(path.c_str()) + "\n";
        }
    }

    return lines;
}

CString ordersScriptOf(const CString& name)
{
    return name + CString(MCOrdersScriptSuffix.data());
}

bool isOrdersScript(const CString& brainFile)
{
    return std::string_view(static_cast<LPCTSTR>(brainFile)).ends_with(MCOrdersScriptSuffix);
}
