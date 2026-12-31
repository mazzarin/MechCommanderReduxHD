#include "stdafx.h"
#include "OwnScript.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "GameFiles.h"
#include "MapPack.h"
#include "MissionForce.h"
#include "MissionScriptText.h"
#include "MoverObject.h"
#include "abl/MCAblIncludes.h"
#include "logistics/MCAddedMaps.h"
#include "mission/MCOrdersScript.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    constexpr std::string_view UNIT_SCRIPTS_FOLDER = "data\\missions\\warriors\\";

    std::string unitScriptPath(const std::string& script)
    {
        return std::string(UNIT_SCRIPTS_FOLDER) + script + ".abl";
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

    /// <summary>
    /// Goes through the scripts of <paramref name="map"/>'s units and the files those include, each once.
    /// <paramref name="textOf"/> gets the game's files and one's path, and gives its text; none to look no further in it.
    /// </summary>
    void throughUnitScripts(
        const EditorMap& map,
        const std::function<std::optional<std::string>(const GameFiles&, const std::string&)>& textOf)
    {
        std::vector<std::string> paths;
        std::ranges::transform(unitScriptsOf(map), std::back_inserter(paths), unitScriptPath);

        if (paths.empty())
        {
            return;
        }

        const GameFiles files(EditorDataPath() + "\\");

        for (size_t i = 0; i < paths.size(); i++)
        {
            // Copied: more are added on the way.
            const std::string path = paths[i];
            const std::optional<std::string> text = textOf(files, path);

            if (!text.has_value())
            {
                continue;
            }

            for (const std::string& included : MCAblIncludes(*text, UNIT_SCRIPTS_FOLDER))
            {
                std::string file = MCMapPackage::Lowered(included);
                std::ranges::replace(file, '/', '\\');

                if (!std::ranges::contains(paths, file))
                {
                    paths.push_back(std::move(file));
                }
            }
        }
    }

    /// <summary>The names that <paramref name="words"/>, a script's in small letters, declare: "static integer[3] a, b;".</summary>
    std::set<std::string> declaredIn(const std::vector<std::string>& words)
    {
        constexpr std::array<std::string_view, 4> Types = {"boolean", "integer", "real", "char"};
        std::set<std::string> declared;

        for (size_t i = 0; i < words.size(); i++)
        {
            if (!std::ranges::contains(Types, std::string_view(words[i])))
            {
                continue;
            }

            for (i++; i < words.size() && words[i] != ";" && words[i] != ")" && words[i] != "="; i++)
            {
                if (isNameLetter(words[i].front()))
                {
                    declared.insert(words[i]);
                }
            }
        }

        return declared;
    }

    /// <summary><paramref name="path"/> in the game's folder, as a package lists it.</summary>
    std::string listedPath(const std::string& path)
    {
        std::string listed = MCMapPackage::Lowered(path);
        std::ranges::replace(listed, '\\', '/');
        return listed;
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

    return bytes.has_value() ? ownScriptOfText(std::string(bytes->begin(), bytes->end())) : OwnScript();
}

namespace
{
    /// <summary>The names that "eternal integer[2] Seen, Done;" in <paramref name="words"/> declare.</summary>
    std::set<std::string> sharedNamesIn(const std::vector<std::string>& words)
    {
        constexpr std::string_view SHARED = "eternal";
        std::set<std::string> names;

        for (size_t at = 0; at < words.size(); at++)
        {
            if (words[at] != SHARED)
            {
                continue;
            }

            // After its type and how many it is.
            for (at += 2; at < words.size() && words[at] != ";"; at++)
            {
                if (isNameLetter(words[at].front()) && !(words[at].front() >= '0' && words[at].front() <= '9'))
                {
                    names.insert(words[at]);
                }
            }
        }

        return names;
    }
}

OwnScript ownScriptOfText(const std::string& script)
{
    // A function in a comment isn't there for the game: the mission's script can't call it.
    const std::string text = withoutComments(script);
    std::vector<std::string> words = scriptWords(text);
    std::set<std::string> shared = sharedNamesIn(scriptWords(lowerOf(text)));
    return {.isThere = true,
            .starts = hasFunction(text, OWN_START_FUNCTION),
            .passes = hasFunction(text, OWN_PASS_FUNCTION),
            .endsPasses = hasFunction(text, OWN_LAST_FUNCTION),
            .words = std::move(words),
            .shared = std::move(shared)};
}

OwnScript ownScriptIn(const CString& name)
{
    const std::vector<uint8_t> bytes =
        FileBytes(EditorDataPath() + "\\Data\\Missions\\" + name + ".abl").value_or(std::vector<uint8_t>());
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const CString include = "#include_ \"" + name + OWN_SCRIPT_SUFFIX + "\"";
    return {.isThere = hasStatement(text, static_cast<LPCTSTR>(include)),
            .starts = hasStatement(text, OWN_START_FUNCTION),
            .passes = hasStatement(text, OWN_PASS_FUNCTION),
            .endsPasses = hasStatement(text, OWN_LAST_FUNCTION)};
}

bool copyOwnScript(const std::optional<std::vector<uint8_t>>& script, const CString& name)
{
    return !script.has_value() || FileBytes(ownScriptPath(name)) == script ||
           ReplaceFileBytes(ownScriptPath(name), *script);
}

bool isUnitScriptName(std::string_view script)
{
    // As MCMapProblemsOf says them.
    static constexpr std::string_view OTHER_LETTERS = "-. ";
    return std::ranges::all_of(script,
                               [](char letter) { return isNameLetter(letter) || OTHER_LETTERS.contains(letter); });
}

bool UnitScripts::has(const std::string& script)
{
    if (!isUnitScriptName(script))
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

std::vector<OwnScriptFile> ownScriptFiles(const EditorMap& map, const CString& name,
                                          const std::set<std::string>& others)
{
    std::set<std::string> paths = others;
    std::ranges::transform(unitScriptsOf(map), std::inserter(paths, paths.end()),
                           [](const std::string& script) { return MCMapPackage::Lowered(unitScriptPath(script)); });
    paths.insert(MCMapPackage::Lowered(static_cast<LPCTSTR>("data\\missions\\" + name + OWN_SCRIPT_SUFFIX)));
    std::vector<OwnScriptFile> loose;

    for (const std::string& path : paths)
    {
        if (isLooseFile(path))
        {
            loose.push_back({.path = path, .stamp = FileStamp::of(EditorDataPath() + "\\" + path.c_str())});
        }
    }

    return loose;
}

std::vector<OwnFile> addedScriptsOf(const EditorMap& map)
{
    std::vector<OwnFile> added;
    throughUnitScripts(map,
                       [&added](const GameFiles& files, const std::string& path) -> std::optional<std::string>
                       {
                           const bool isLoose = files.isLoose(path);
                           const std::optional<std::vector<uint8_t>> bytes =
                               isLoose || !files.isArchived(path) ? files.read(path) : std::nullopt;

                           // The game's own include only the game's.
                           if (!bytes.has_value())
                           {
                               return std::nullopt;
                           }

                           std::string text(bytes->begin(), bytes->end());

                           if (!isLoose)
                           {
                               added.push_back({.path = EditorDataPath() + "\\" + path.c_str(), .text = text});
                           }

                           return text;
                       });
    return added;
}

std::set<std::string> namesUnitScriptsUse(const EditorMap& map)
{
    std::set<std::string> used;
    throughUnitScripts(map,
                       [&used](const GameFiles& files, const std::string& path) -> std::optional<std::string>
                       {
                           const std::optional<std::vector<uint8_t>> bytes = files.read(path);

                           if (!bytes.has_value())
                           {
                               return std::nullopt;
                           }

                           std::string text(bytes->begin(), bytes->end());
                           const std::vector<std::string> words = scriptWords(lowerOf(withoutComments(text)));
                           const std::set<std::string> declared = declaredIn(words);
                           std::ranges::copy_if(words, std::inserter(used, used.end()),
                                                [&declared](const std::string& word)
                                                { return !declared.contains(word); });
                           return text;
                       });
    return used;
}

bool hasOwnScripts(const EditorMap& map, const CString& name)
{
    return !unitScriptsOf(map).empty() || ownScriptOf(name).isThere;
}

std::expected<CString, std::string> unitScriptsToPack(const EditorMap& map, const CString& name)
{
    // The map maker's own part goes under the copies' name: only what it includes is listed here.
    const std::string own = listedPath(static_cast<LPCTSTR>("data\\missions\\" + name + OWN_SCRIPT_SUFFIX));
    const MCMapPackage::MCResult<std::vector<MCMapPackage::MCMapFile>> scripts =
        MCAddedMaps::MCMapsThere(editorPlaces()).ScriptsOf(unitScriptsOf(map), own);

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
