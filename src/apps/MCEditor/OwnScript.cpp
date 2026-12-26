#include "stdafx.h"
#include "OwnScript.h"
#include "EditorFiles.h"
#include "GameFiles.h"
#include "mission/MCOrdersScript.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace
{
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

    /// <summary>Whether <paramref name="text"/> has the function <paramref name="name"/>, at the start of a line.</summary>
    bool hasFunction(std::string_view text, std::string_view name)
    {
        for (const auto part : std::views::split(text, '\n'))
        {
            std::string_view line(part.begin(), part.end());
            line.remove_prefix((std::min)(line.find_first_not_of(" \t"), line.size()));

            if (const std::optional<std::string_view> named = after(line, "function");
                named.has_value() && after(*named, name).has_value())
            {
                return true;
            }
        }

        return false;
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

bool copyOwnScript(const CString& from, const CString& name)
{
    const std::optional<std::vector<uint8_t>> bytes = from.IsEmpty() ? std::nullopt : FileBytes(ownScriptPath(from));

    if (!bytes.has_value() || FileBytes(ownScriptPath(name)).has_value())
    {
        return true;
    }

    return WriteFileBytes(ownScriptPath(name), *bytes);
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
    const std::string path = "data\\missions\\warriors\\" + script + ".abl";
    return files.isLoose(path) || files.isArchived(path);
}

bool isOrdersScript(const CString& brainFile)
{
    return std::string_view(static_cast<LPCTSTR>(brainFile)).ends_with(MCOrdersScriptSuffix);
}
