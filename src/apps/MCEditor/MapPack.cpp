#include "stdafx.h"
#include "MapPack.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "MissionForce.h"
#include "MissionTextFile.h"
#include "MultiMap.h"
#include "lib/MCJsonText.h"
#include "network/MCMapNeeds.h"
#include "network/MCMatchFeatures.h"
#include "platform/MCUtf8Path.h"
#include "platform/MCWindows1252.h"

#include <chrono>
#include <format>
#include <ranges>
#include <system_error>

using MCMapPackage::MCFacts;
using MCMapPackage::MCKind;
using MCMapPackage::MCList;
using MCMapPackage::MCMapFile;

namespace
{
    const char* const MISSIONS_FOLDER = "\\Data\\Missions\\";
    const char* const PACK_SUFFIX = ".package.json";
    constexpr const char* ID_KEY = "id";
    constexpr const char* AUTHOR_KEY = "author";
    constexpr const char* VERSION_KEY = "version";
    /// <summary>What a package is called until it's whole.</summary>
    constexpr const char* UNFINISHED_SUFFIX = ".new";

    /// <summary>What's kept with a map for its packages; empty before its first.</summary>
    struct KeptPack
    {
        std::string id;
        MapPackAsked last;
    };

    KeptPack keptPackOf(const CString& name)
    {
        const std::vector<uint8_t> bytes = FileBytes(mapPackPath(name)).value_or(std::vector<uint8_t>());
        const MCOrderedJson json = MCOrderedJson::parse(bytes, nullptr, false);
        const auto text = [&json](const char* key)
        { return json.is_object() && json.contains(key) && json[key].is_string() ? json[key].get<std::string>() : ""; };
        return {.id = text(ID_KEY), .last = {.author = text(AUTHOR_KEY), .version = text(VERSION_KEY)}};
    }

    std::string_view trimmed(std::string_view text)
    {
        const size_t first = text.find_first_not_of(' ');
        return first == std::string_view::npos ? std::string_view()
                                               : text.substr(first, text.find_last_not_of(' ') - first + 1);
    }

    /// <summary>The names in <paramref name="author"/>, with commas between.</summary>
    std::vector<std::string> authorsIn(std::string_view author)
    {
        std::vector<std::string> authors;

        for (const auto part : std::views::split(author, ','))
        {
            if (const std::string_view name = trimmed(std::string_view(part.begin(), part.end())); !name.empty())
            {
                authors.emplace_back(name);
            }
        }

        return authors;
    }

    /// <summary>What the map needs of the game, in the words a room's file has for it.</summary>
    std::vector<std::string> needsOf(const EditorMap& map)
    {
        // A single-player mission plays in one game: only its sky is one an older game doesn't know.
        const uint32_t features =
            MCMapNeedsOf(map.isMatchMap() ? static_cast<const MultiMap&>(map).contents()
                                          : MCMapContents{.ClearWeather = map.weather == MISSION_WEATHER_CLEAR,
                                                          .Night = map.timeOfDay == MissionTimeOfDay::Night});
        const std::string words = MCNeedsWords(features);
        std::vector<std::string> needs;

        for (const auto word : std::views::split(words, ' '))
        {
            if (!word.empty())
            {
                needs.emplace_back(word.begin(), word.end());
            }
        }

        return needs;
    }

    /// <summary>The name of a file at <paramref name="path"/>, with either slash, in small letters without its extension.</summary>
    std::string stemOf(std::string_view path)
    {
        const std::string_view name = path.substr(path.find_last_of("/\\") + 1);
        return MCMapPackage::Lowered(name.substr(0, name.find('.')));
    }

    /// <summary>The names of the files a save writes for the mission's own units and shop.</summary>
    std::set<std::string, std::less<>> ownNamesOf(const EditorMap& map, const CString& name)
    {
        std::set<std::string, std::less<>> names;

        for (const OwnFile& file : map.ownFiles(name))
        {
            names.insert(stemOf(static_cast<LPCTSTR>(file.path)));
        }

        return names;
    }

    /// <summary>
    /// Whether <paramref name="file"/> names a folder of the map maker's: the game's, or the one an editor before EB-179's
    /// fix, the original among them, wrote in a mission's lookout points.
    /// </summary>
    bool namesFolder(const MCMapFile& file)
    {
        constexpr std::string_view LOOKOUTS_SUFFIX = "_lop.abi";
        constexpr std::string_view LOOKOUTS_LINE = "Include file for mission ";
        const std::string_view text(reinterpret_cast<const char*>(file.Bytes.data()), file.Bytes.size());

        if (const CString folder = EditorDataPath(); text.contains(static_cast<LPCTSTR>(folder)))
        {
            return true;
        }

        const size_t line = file.Path.ends_with(LOOKOUTS_SUFFIX) ? text.find(LOOKOUTS_LINE) : std::string_view::npos;
        return line != std::string_view::npos && text.substr(line, text.find('\n', line) - line).contains('\\');
    }

    std::string today()
    {
        return std::format("{:%F}", std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
    }
}

CString mapPackPath(const CString& name)
{
    return EditorDataPath() + MISSIONS_FOLDER + name + PACK_SUFFIX;
}

MapPackAsked nextMapPack(const CString& name)
{
    MapPackAsked next = keptPackOf(name).last;
    next.version = MCMapPackage::NextVersion(next.version);
    return next;
}

std::optional<std::string> whyMapNotBuilt(const CString& name)
{
    const FileStamp text = FileStamp::of(missionTextPath(name));
    const FileStamp built = FileStamp::of(EditorDataPath() + MISSIONS_FOLDER + name + ".fit");
    const std::string called = static_cast<LPCTSTR>(name);

    if (built == FileStamp())
    {
        return std::format("{} hasn't been built yet: --map build {} writes the files the game plays.", called, called);
    }

    // A save writes the mission's text before the files built from it.
    return text != FileStamp() && text.written > built.written
               ? std::optional(std::format("{}{} has changed since the map was built: --map build {} first.", called,
                                           MISSION_TEXT_SUFFIX, called))
               : std::nullopt;
}

MCAddedMaps::MCPlaces editorPlaces()
{
    return {.Game = filePath(EditorDataPath())};
}

std::expected<MCList, std::string> packMap(const EditorMap& map, const CString& name, const MapPackAsked& asked,
                                           const std::filesystem::path& to)
{
    KeptPack kept = keptPackOf(name);
    const std::string file = MCMapPackage::Lowered(static_cast<LPCTSTR>(name));
    const std::vector<std::string> authors = authorsIn(asked.author);

    if (!MCMapPackage::IsFileName(file))
    {
        return std::unexpected(
            std::format("A map to pack is called with the letters a to z, 0 to 9, _ and - alone: save "
                        "{} under another name first.",
                        MCWindows1252::Utf8Of(file)));
    }

    if (authors.empty() || !std::ranges::all_of(authors, MCMapPackage::IsName))
    {
        return std::unexpected("Say who made the map: a name, or several with commas between.");
    }

    if (!MCMapPackage::IsVersion(asked.version))
    {
        return std::unexpected(std::format("A version is a number, as 1 or 1.2, not \"{}\".", asked.version));
    }

    if (MCMapPackage::IsVersion(kept.last.version) && MCMapPackage::IsEarlier(asked.version, kept.last.version))
    {
        return std::unexpected(std::format("Version {} is packed already, and who has it couldn't add {}: {} is next.",
                                           kept.last.version, asked.version,
                                           MCMapPackage::NextVersion(kept.last.version)));
    }

    if (kept.id.empty())
    {
        kept.id = MCMapPackage::NewId(file);
    }

    kept.last = asked;
    const std::string title = MCWindows1252::Utf8Of(static_cast<LPCTSTR>(map.missionText.title));
    const std::string shown(trimmed(title));
    const MCFacts facts{.Id = kept.id,
                        .Version = asked.version,
                        .Name = MCMapPackage::IsName(shown) ? shown : file,
                        .Made = today(),
                        .Kind = map.isMatchMap() ? MCKind::Match : MCKind::Solo,
                        .File = file,
                        .Authors = authors,
                        .Needs = needsOf(map)};
    const std::set<std::string, std::less<>> own = ownNamesOf(map, name);
    MCMapPackage::MCResult<std::vector<MCMapFile>> files =
        MCAddedMaps::MCMapsThere(editorPlaces()).FilesOf(file, facts.Kind, own);

    if (!files.has_value())
    {
        return std::unexpected(std::format("{} can't be packed. {}", file, files.error()));
    }

    for (const std::string& needed : own)
    {
        if (std::ranges::none_of(*files, [&needed](const MCMapFile& packed) { return stemOf(packed.Path) == needed; }))
        {
            return std::unexpected(
                std::format("{} can't be packed: its save's {} is missing. Save it again.", file, needed));
        }
    }

    // Written again they don't; changed here, they wouldn't be the map maker's own any more, which a match compares.
    if (std::ranges::any_of(*files, namesFolder))
    {
        return std::unexpected(std::format("{} can't be packed: an older editor wrote a folder of this computer in its "
                                           "files. Save it again, or --map build {}.",
                                           file, file));
    }

    const MCMapPackage::MCResult<std::vector<uint8_t>> zip = MCMapPackage::Zip(facts, std::move(*files));

    if (!zip.has_value())
    {
        return std::unexpected(std::format("{} can't be packed. {}", file, zip.error()));
    }

    std::filesystem::path unfinished = to;
    unfinished += UNFINISHED_SUFFIX;
    std::error_code error;

    if (!MCMapPackage::WriteBytes(unfinished, *zip))
    {
        std::filesystem::remove(unfinished, error);
        return std::unexpected(std::format("{} can't be written.", MCFileSystem::ToUtf8(to)));
    }

    // What's kept goes first: a package without it would be another map's at the next.
    const std::string text =
        MCOrderedJson{{ID_KEY, kept.id}, {AUTHOR_KEY, asked.author}, {VERSION_KEY, asked.version}}.dump(
            1, ' ', false, MCOrderedJson::error_handler_t::replace) +
        "\n";

    if (!WriteFileBytes(mapPackPath(name), {reinterpret_cast<const uint8_t*>(text.data()), text.size()}))
    {
        std::filesystem::remove(unfinished, error);
        return std::unexpected(
            std::format("{} can't be written.", MCWindows1252::Utf8Of(static_cast<LPCTSTR>(mapPackPath(name)))));
    }

    std::filesystem::rename(unfinished, to, error);

    if (error)
    {
        std::error_code ignored;
        std::filesystem::remove(unfinished, ignored);
        return std::unexpected(std::format("{} can't be written: {}.", MCFileSystem::ToUtf8(to), error.message()));
    }

    MCMapPackage::MCResult<MCMapPackage::MCPackage> written = MCMapPackage::FromBytes(*zip);
    return written.has_value() ? std::expected<MCList, std::string>(std::move(written->List))
                               : std::unexpected(written.error());
}
