#include "stdafx.h"
#include "OwnScript.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "GameFiles.h"
#include "MapPack.h"
#include "MoverObject.h"
#include "logistics/MCAddedMaps.h"
#include "mission/MCOrdersScript.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <iterator>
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

    /// <summary>The scripts of <paramref name="map"/>'s units, each once, as its text has them.</summary>
    std::set<std::string> unitScriptsOf(const EditorMap& map)
    {
        std::set<std::string> scripts;

        for (const EditorObject* unit : map.movers)
        {
            if (const std::string& script = static_cast<const MoverObject*>(unit)->script; !script.empty())
            {
                scripts.insert(script);
            }
        }

        return scripts;
    }

    /// <summary><paramref name="path"/> in the game's folder, as a package lists it.</summary>
    std::string listedPath(const std::string& path)
    {
        std::string listed = MCMapPackage::Lowered(path);
        std::ranges::replace(listed, '\\', '/');
        return listed;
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
    const std::string path = unitScriptPath(script);
    return files.isLoose(path) || files.isArchived(path) || files.isAdded(path);
}

std::optional<std::string> whyUnitScriptsStay(const EditorMap& map)
{
    const GameFiles files(EditorDataPath() + "\\");

    for (const std::string& script : unitScriptsOf(map))
    {
        if (const std::string path = unitScriptPath(script); !files.isLoose(path) && !files.isArchived(path))
        {
            return std::format("A unit runs the script \"{}\", which isn't in Data\\Missions\\Warriors. If another map "
                               "brought it, copy it there first.",
                               script);
        }
    }

    return std::nullopt;
}

std::expected<CString, std::string> unitScriptsToPack(const EditorMap& map, const CString& name)
{
    if (std::optional<std::string> why = whyUnitScriptsStay(map); why.has_value())
    {
        return std::unexpected(std::move(*why));
    }

    std::set<std::string> units;
    std::ranges::transform(unitScriptsOf(map), std::inserter(units, units.end()),
                           [](const std::string& script) { return listedPath(unitScriptPath(script)); });
    // The map maker's own part goes under the copies' name: only what it includes is listed here.
    const std::string own = listedPath(static_cast<LPCTSTR>("data\\missions\\" + name + OWN_SCRIPT_SUFFIX));
    std::vector<std::string> paths(units.begin(), units.end());
    paths.push_back(own);
    const MCMapPackage::MCResult<std::vector<MCMapPackage::MCMapFile>> scripts =
        MCAddedMaps::MCMapsThere(editorPlaces()).ScriptsAt(paths);

    if (!scripts.has_value())
    {
        return std::unexpected(scripts.error());
    }

    CString lines;

    for (const MCMapPackage::MCMapFile& script : *scripts)
    {
        if (script.Path != own)
        {
            CString line = script.Path.c_str();
            line.Replace('/', '\\');
            lines += line + "\n";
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
