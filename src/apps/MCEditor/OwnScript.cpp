#include "stdafx.h"
#include "OwnScript.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "GameFiles.h"
#include "MapPack.h"
#include "MissionScriptText.h"
#include "MoverObject.h"
#include "logistics/MCAddedMaps.h"
#include "mission/MCOrdersScript.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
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

    /// <summary>Whether <paramref name="path"/>, a file of the game's, is loose in its folder.</summary>
    bool isLooseFile(const std::string& path)
    {
        std::error_code error;
        return std::filesystem::is_regular_file(filePath(EditorDataPath() + "\\" + path.c_str()), error);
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

    // A function in a comment isn't there for the game: the mission's script can't call it.
    const std::string text = withoutComments(std::string(bytes->begin(), bytes->end()));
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

bool UnitScripts::has(const std::string& script)
{
    static constexpr std::string_view OTHER_LETTERS = "-. ";

    if (!std::ranges::all_of(script,
                             [](char letter) { return isNameLetter(letter) || OTHER_LETTERS.contains(letter); }))
    {
        return false;
    }

    const auto [known, isNew] = _known.try_emplace(script, false);

    if (isNew)
    {
        const std::string path = unitScriptPath(script);
        known->second = isLooseFile(path);

        if (!known->second)
        {
            const GameFiles& files = _files.has_value() ? *_files : _files.emplace(EditorDataPath() + "\\");
            known->second = files.isArchived(path) || files.isAdded(path);
        }
    }

    return known->second;
}

std::vector<std::string> looseUnitScripts(const EditorMap& map)
{
    std::set<std::string> paths;
    std::ranges::transform(unitScriptsOf(map), std::inserter(paths, paths.end()),
                           [](const std::string& script) { return MCMapPackage::Lowered(unitScriptPath(script)); });
    std::vector<std::string> loose;
    std::ranges::copy_if(paths, std::back_inserter(loose), isLooseFile);
    return loose;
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
