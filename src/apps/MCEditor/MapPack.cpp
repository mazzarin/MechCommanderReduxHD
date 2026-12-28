#include "stdafx.h"
#include "MapPack.h"
#include "DaoDatabase.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "MissionForce.h"
#include "MissionKind.h"
#include "MissionRecordSet.h"
#include "MissionTextFile.h"
#include "MultiMap.h"
#include "OwnScript.h"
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
    constexpr const char* EXPANSION_KEY = "expansion";
    /// <summary>What a package is called until it's whole.</summary>
    constexpr const char* UNFINISHED_SUFFIX = ".new";

    /// <summary>What's kept with a map for its packages; empty before its first.</summary>
    struct KeptPack
    {
        std::string id;
        MapPackAsked last;
        /// <summary>A campaign's alone.</summary>
        std::optional<bool> expansion;
    };

    KeptPack keptPackOf(const CString& name)
    {
        const std::vector<uint8_t> bytes = FileBytes(mapPackPath(name)).value_or(std::vector<uint8_t>());
        const MCOrderedJson json = MCOrderedJson::parse(bytes, nullptr, false);
        const auto text = [&json](const char* key)
        { return json.is_object() && json.contains(key) && json[key].is_string() ? json[key].get<std::string>() : ""; };
        const bool hasGround = json.is_object() && json.contains(EXPANSION_KEY) && json[EXPANSION_KEY].is_boolean();
        return {.id = text(ID_KEY),
                .last = {.author = text(AUTHOR_KEY), .version = text(VERSION_KEY)},
                .expansion = hasGround ? std::optional(json[EXPANSION_KEY].get<bool>()) : std::nullopt};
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

    /// <summary>The names of the files a save writes for the mission's own units and shop (EditorMap::ownFiles).</summary>
    std::set<std::string, std::less<>> ownNamesOf(const std::vector<OwnFile>& files)
    {
        std::set<std::string, std::less<>> names;

        for (const OwnFile& file : files)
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

    /// <summary>
    /// What a package of <paramref name="name"/>, of kind <paramref name="kind"/>, says by what it's asked and what's kept
    /// from its last; or why it can't.
    /// </summary>
    std::expected<MCFacts, std::string> factsToPack(MCKind kind, const CString& name, const MapPackAsked& asked)
    {
        const KeptPack kept = keptPackOf(name);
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
            return std::unexpected(std::format("Say who made the {}: a name, or several with commas between.",
                                               kind == MCKind::Campaign ? "campaign" : "map"));
        }

        if (!MCMapPackage::IsVersion(asked.version))
        {
            return std::unexpected(std::format("A version is a number, as 1 or 1.2, not \"{}\".", asked.version));
        }

        if (MCMapPackage::IsVersion(kept.last.version) && MCMapPackage::IsEarlier(asked.version, kept.last.version))
        {
            return std::unexpected(
                std::format("Version {} is packed already, and who has it couldn't add {}: {} is next.",
                            kept.last.version, asked.version, MCMapPackage::NextVersion(kept.last.version)));
        }

        // A campaign and a map called the same, one after the other, are two: only a campaign's keeps its ground.
        const bool isSame =
            MCMapPackage::IsIdOf(kept.id, kind) && (kind == MCKind::Campaign) == kept.expansion.has_value();

        return MCFacts{.Id = isSame ? kept.id : MCMapPackage::NewId(file, kind),
                       .Version = asked.version,
                       .Made = today(),
                       .Kind = kind,
                       .File = file,
                       .Authors = authors};
    }

    /// <summary>
    /// The files of the map called <paramref name="name"/>, as its save wrote them, those of its units and
    /// shop called <paramref name="own"/> among them; or why it can't be packed.
    /// </summary>
    std::expected<std::vector<MCMapFile>, std::string> filesToPack(const CString& name, MCKind kind,
                                                                   const std::set<std::string, std::less<>>& own)
    {
        const std::string file = MCMapPackage::Lowered(static_cast<LPCTSTR>(name));

        MCMapPackage::MCResult<std::vector<MCMapFile>> files =
            MCAddedMaps::MCMapsThere(editorPlaces()).FilesOf(file, kind, own);

        if (!files.has_value())
        {
            return std::unexpected(std::format("{} can't be packed. {}", file, files.error()));
        }

        // FilesOf gives the briefings of both kinds, and those of the other are another mission's.
        for (const CString& briefing : briefingFilesOf(file.c_str(), kind != MCKind::Match))
        {
            std::erase_if(*files, [&briefing](const MCMapFile& packed)
                          { return packed.Path.ends_with(std::string("/") + briefing.GetString()); });
        }

        for (const std::string& needed : own)
        {
            if (std::ranges::none_of(*files,
                                     [&needed](const MCMapFile& packed) { return stemOf(packed.Path) == needed; }))
            {
                return std::unexpected(
                    std::format("{} can't be packed: its save's {} is missing. Save it again.", file, needed));
            }
        }

        // Written again they don't; changed here, they wouldn't be the map maker's own any more, which a match compares.
        if (std::ranges::any_of(*files, namesFolder))
        {
            return std::unexpected(std::format("{} can't be packed: an older editor wrote a folder of this computer in "
                                               "its files. Save it again, or --map build {}.",
                                               file, file));
        }

        return std::move(*files);
    }

    /// <summary>
    /// Whether <paramref name="database"/> has mission <paramref name="name"/>, as an editor's save leaves it there: a
    /// finished map from elsewhere hasn't.
    /// </summary>
    bool hasRow(DaoDatabase& database, const CString& name)
    {
        MissionRecordSet missions(&database);
        missions.Open(dbOpenDynaset, nullptr, 0);
        return missions.FindFirst("[MissionName] = '" + name + "'") != FALSE;
    }

    /// <summary>Whether the file at <paramref name="path"/> is of a mission's start alone: its save game and its shop.</summary>
    bool isStartsOwn(std::string_view path)
    {
        return path.starts_with("data/savegame/") || path.ends_with(".pur");
    }

    /// <summary>
    /// Writes the package of <paramref name="facts"/> and <paramref name="files"/> to <paramref name="to"/>, and keeps
    /// what it was asked for the next one of <paramref name="name"/>.
    /// </summary>
    std::expected<MCList, std::string> writePackage(const MCFacts& facts, std::vector<MCMapFile> files,
                                                    const CString& name, const MapPackAsked& asked,
                                                    const std::filesystem::path& to)
    {
        const MCMapPackage::MCResult<std::vector<uint8_t>> zip = MCMapPackage::Zip(facts, std::move(files));

        if (!zip.has_value())
        {
            return std::unexpected(std::format("{} can't be packed. {}", facts.File, zip.error()));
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
        MCOrderedJson kept{{ID_KEY, facts.Id}, {AUTHOR_KEY, asked.author}, {VERSION_KEY, asked.version}};

        if (facts.Kind == MCKind::Campaign)
        {
            kept[EXPANSION_KEY] = facts.Campaign.Expansion;
        }

        const std::string text = kept.dump(1, ' ', false, MCOrderedJson::error_handler_t::replace) + "\n";

        if (!ReplaceFileBytes(mapPackPath(name), {reinterpret_cast<const uint8_t*>(text.data()), text.size()}))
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

std::optional<std::string> whyNotAsked(MCKind kind, const CString& name, const MapPackAsked& asked)
{
    const std::expected<MCFacts, std::string> facts = factsToPack(kind, name, asked);
    return facts.has_value() ? std::nullopt : std::optional(facts.error());
}

std::optional<bool> keptExpansion(const CString& name)
{
    return keptPackOf(name).expansion;
}

std::optional<std::string> whyMapNotBuilt(DaoDatabase& database, const CString& name)
{
    const CString base = EditorDataPath() + MISSIONS_FOLDER + name;
    const FileStamp text = FileStamp::of(missionTextPath(name));
    const FileStamp built = FileStamp::of(base + ".fit");
    const std::string called = static_cast<LPCTSTR>(name);
    // A save names the script as the mission. A finished one from elsewhere, without a text, may have another.
    const bool hasScript = text == FileStamp() || FileStamp::of(base + ".abl") != FileStamp();

    if (built == FileStamp() || !hasScript)
    {
        return std::format("{} hasn't been built yet: --map build {} writes the files the game plays.", called, called);
    }

    const auto changed = [&called](const char* suffix)
    { return std::format("{}{} has changed since the map was built: --map build {} first.", called, suffix, called); };

    // A save writes the mission's text before the files built from it.
    if (text != FileStamp() && text.written > built.written)
    {
        return changed(MISSION_TEXT_SUFFIX);
    }

    // Save Map Only writes the ground and the buildings alone: the mission's files name buildings by their places in them.
    const bool isEditors = text != FileStamp() || hasRow(database, name);

    for (const char* ground : {".elv", ".obj"})
    {
        const FileStamp file = FileStamp::of(EditorDataPath() + "\\Data\\Terrain\\" + name + ground);

        if (isEditors && file.written > built.written)
        {
            return changed(ground);
        }
    }

    // The script made then includes the map maker's own part, and calls what that had: whatever else in it changes, the
    // game reads it as it is.
    return ownScriptOf(name) == ownScriptIn(name) ? std::nullopt : std::optional(changed(OWN_SCRIPT_SUFFIX));
}

MCAddedMaps::MCPlaces editorPlaces()
{
    return {.Game = filePath(EditorDataPath())};
}

std::expected<MCList, std::string> packMap(const EditorMap& map, const CString& name, const MapPackAsked& asked,
                                           const std::filesystem::path& to)
{
    const std::string file = MCMapPackage::Lowered(static_cast<LPCTSTR>(name));
    const MCKind kind = map.isMatchMap() ? MCKind::Match : MCKind::Solo;
    std::expected<MCFacts, std::string> facts = factsToPack(kind, name, asked);

    if (!facts.has_value())
    {
        return std::unexpected(facts.error());
    }

    const std::string title = MCWindows1252::Utf8Of(static_cast<LPCTSTR>(map.missionText.title));
    const std::string shown(trimmed(title));
    facts->Name = MCMapPackage::IsName(shown) ? shown : file;
    facts->Needs = needsOf(map);
    std::expected<std::vector<MCMapFile>, std::string> files = filesToPack(name, kind, ownNamesOf(map.ownFiles(name)));
    return files.has_value() ? writePackage(*facts, std::move(*files), name, asked, to)
                             : std::unexpected(files.error());
}

std::expected<void, std::string> CampaignPack::add(const EditorMap& map, const CString& name, bool isFirst)
{
    const std::string file = MCMapPackage::Lowered(static_cast<LPCTSTR>(name));
    // The company it starts with is the first mission's: a later one's stays out, with the shop.
    std::expected<std::vector<MCMapFile>, std::string> files =
        filesToPack(name, MCKind::Solo, ownNamesOf(isFirst ? map.ownFiles(name) : map.EditorMap::ownFiles(name)));

    if (!files.has_value())
    {
        return std::unexpected(files.error());
    }

    std::erase_if(*files, [isFirst](const MCMapFile& packed) { return isStartsOwn(packed.Path) && !isFirst; });

    for (MCMapFile& packed : *files)
    {
        const auto same = std::ranges::find(_files, packed.Path, &MCMapFile::Path);

        if (same == _files.end())
        {
            _files.push_back(std::move(packed));
        }
        else if (same->Bytes != packed.Bytes)
        {
            return std::unexpected(
                std::format("{} and a mission before it each have a {} of their own", file, packed.Path));
        }
    }

    for (std::string& need : needsOf(map))
    {
        if (!std::ranges::contains(_needs, need))
        {
            _needs.push_back(std::move(need));
        }
    }

    return {};
}

std::expected<MCList, std::string> CampaignPack::write(const MCCampaignSource& campaign, bool expansion,
                                                       const CString& name, const MapPackAsked& asked,
                                                       const std::filesystem::path& to) const
{
    std::expected<MCFacts, std::string> facts = factsToPack(MCKind::Campaign, name, asked);

    if (!facts.has_value())
    {
        return std::unexpected(facts.error());
    }

    facts->Name = campaign.Name;
    facts->Needs = _needs;
    facts->Campaign = {.Summary = campaign.Summary, .Expansion = expansion, .Operations = campaign.Operations};
    return writePackage(*facts, _files, name, asked, to);
}
