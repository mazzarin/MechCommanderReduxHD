#include "stdafx.h"
#include "MapCommandParts.h"
#include "MapDocumentFiles.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorPath.h"
#include "EditorUtil.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapName.h"
#include "MapProblems.h"
#include "MissionFile.h"
#include "MissionForce.h"
#include "MissionKind.h"
#include "MissionRecordSet.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "QuietSave.h"
#include "TileLibrary.h"
#include "platform/MCWindows1252.h"

#include <format>
#include <iterator>

// The map command's verbs about a map's files: check, build and new, and a map opened and saved for the others.

namespace
{
    constexpr const char* TERRAIN_FOLDER = "Data\\Terrain\\";
    constexpr const char* MISSIONS_FOLDER = "Data\\Missions";
    /// <summary>How long a command waits for another that writes the same map: longer than a big one takes to save.</summary>
    constexpr std::chrono::seconds TURN_WAIT{10};
    /// <summary>The sizes a new map has, in tiles, by the New Map box's own numbers from 0.</summary>
    constexpr std::array<int32_t, 3> NEW_MAP_SIZES = {120, 180, 240};

    /// <summary>What the New Map box calls a ground, the tile set it's in, and the texture a map starts with.</summary>
    struct Ground
    {
        std::string_view name;
        bool cermak;
        uint8_t texture;
    };

    /// <summary>The grounds, the box's first of each tile set also by the set's name.</summary>
    constexpr Ground GROUNDS[] = {{"grass", false, TEXTURE_GRASS},       {"dirt", false, TEXTURE_DIRT},
                                  {"sand", true, TEXTURE_GRASS},         {"ash", true, TEXTURE_DIRT},
                                  {"port arthur", false, TEXTURE_GRASS}, {"cermak", true, TEXTURE_GRASS}};

    std::string joined(const std::vector<SaidMessage>& said)
    {
        std::string all;

        for (const SaidMessage& message : said)
        {
            all += (all.empty() ? "" : " ") + message.text;
        }

        return all;
    }

    /// <summary>Why something of the editor's failed: what it said of it, or <paramref name="otherwise"/>.</summary>
    std::string whyFailed(std::string_view otherwise)
    {
        const std::string said = joined(takeSaid());
        return said.empty() ? std::string(otherwise) : said;
    }

    /// <summary>The files under the game's folder that a save may write, with when each was written.</summary>
    std::vector<std::pair<std::filesystem::path, FileStamp>> savedFiles(const CString& dataPath)
    {
        std::vector<std::pair<std::filesystem::path, FileStamp>> files;

        for (const char* folder : {TERRAIN_FOLDER, MISSIONS_FOLDER, "Data\\SaveGame"})
        {
            std::error_code error;
            std::filesystem::recursive_directory_iterator entry(filePath(dataPath + folder), error);

            // A folder that isn't there yet has none.
            for (; !error && entry != std::filesystem::recursive_directory_iterator(); entry.increment(error))
            {
                if (entry->is_regular_file(error))
                {
                    files.emplace_back(entry->path(), FileStamp{.written = entry->last_write_time(error),
                                                                .size = entry->file_size(error)});
                }
            }
        }

        return files;
    }

    bool isThere(const CString& file)
    {
        return FileStamp::of(file) != FileStamp();
    }

    /// <summary>
    /// Whether another program has written the ground or the mission's text of <paramref name="open"/> since it was opened.
    /// </summary>
    bool isChangedSince(CommandMap& open)
    {
        CommandDocument& document = open.document;
        const CString name(open.name.c_str());

        // A new map, or a copy, has none of its own yet.
        if (document.missionName().CompareNoCase(name) != 0)
        {
            return false;
        }

        // The document's first look at a change waits for its writer to finish; its second says so.
        const bool isChanged = document.changedOnDisk() || document.changedOnDisk();
        const std::optional<std::string> text = readMissionText(name);
        return isChanged || (text.has_value() && *text != document.missionText.text);
    }

    /// <summary>A map's problems in a line.</summary>
    std::string headline(const std::string& name, size_t problems, size_t stopping)
    {
        if (problems == 0)
        {
            return std::format("{}: nothing wrong.\n", name);
        }

        const std::string count = counted(problems, "problem", "problems");
        const std::string_view stop = stopping == 1 ? "stops" : "stop";
        return stopping == 0          ? std::format("{}: {}, but a save goes ahead.\n", name, count)
               : stopping == problems ? std::format("{}: {}, which {} a save.\n", name, count, stop)
                                      : std::format("{}: {}, {} of which {} a save.\n", name, count, stopping, stop);
    }

    /// <summary>"river.mpk" or "river.sol": a match map and a solo mission can both be called river.</summary>
    std::string savedAs(const MapListing& map)
    {
        const std::string name = map.room.empty() ? std::string(map.name.GetString()) : map.room;
        const std::string path = map.match.value_or(true) ? roomFileOf(name) : saveFileOf(name);
        return path.substr(path.find_last_of('\\') + 1);
    }

    /// <summary>Whether <paramref name="map"/>'s room file has the name of another's of <paramref name="maps"/>.</summary>
    bool sharesRoom(const std::vector<MapListing>& maps, const MapListing& map)
    {
        return std::ranges::count(maps, map.room, &MapListing::room) > 1;
    }

    /// <summary>
    /// The map of <paramref name="maps"/> that <paramref name="name"/> is: one of the map maker's own, or by its room
    /// file's name, its ground's or what the game calls it, in that order; or why there is none.
    /// </summary>
    CommandResult<MapListing> listed(const std::vector<MapListing>& maps, const std::string& name)
    {
        const auto named = [&](auto&& nameOf)
        {
            std::vector<MapListing> found;
            std::ranges::copy_if(maps, std::back_inserter(found),
                                 [&](const MapListing& map) { return isSameName(nameOf(map), name); });
            return found;
        };

        const auto fileOf = [](const MapListing& map) { return std::string_view(map.name.GetString()); };
        const auto roomOf = [](const MapListing& map) { return std::string_view(map.room); };
        // The game's names are the editor's text, and a command line is UTF-8.
        const auto titleOf = [](const MapListing& map) { return utf8(map.title.c_str()); };
        std::vector<MapListing> found = named(fileOf);

        if (found.size() != 1 || !found.front().own)
        {
            std::vector<MapListing> rooms = named(roomOf);
            found = !rooms.empty() ? std::move(rooms) : !found.empty() ? std::move(found) : named(titleOf);
            found = found.empty() ? named(savedAs) : std::move(found);
        }

        if (found.size() > 1)
        {
            std::string rooms;

            for (const MapListing& map : found)
            {
                rooms +=
                    std::format("{}{}{}", rooms.empty() ? "" : ", ", sharesRoom(found, map) ? savedAs(map) : map.room,
                                map.title.empty() ? std::string() : std::format(" ({})", titleOf(map)));
            }

            return std::unexpected(std::format("{} has {} missions: {}. Name one of them.", name, found.size(), rooms));
        }

        if (found.empty())
        {
            std::vector<std::string> names;

            for (const MapListing& map : maps)
            {
                for (std::string known : {std::string(fileOf(map)), map.room, titleOf(map)})
                {
                    if (!known.empty())
                    {
                        names.push_back(std::move(known));
                    }
                }
            }

            return std::unexpected(std::format("There is no map called {}{}", name, didYouMean(name, names)));
        }

        return found.front();
    }

    /// <summary>Why a new map can't be called <paramref name="name"/>, or nothing.</summary>
    std::optional<std::string> whyNotName(const std::string& name, const std::vector<MapListing>& maps)
    {
        const auto isLetter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
        const auto fits = [&](char c) { return isLetter(c) || (c >= '0' && c <= '9') || c == '_'; };

        if (name.empty() || name.size() > static_cast<size_t>(MAP_NAME_LIMIT) || !isLetter(name[0]) ||
            !std::ranges::all_of(name, fits))
        {
            return std::format("A map's name is 1 to {} letters, digits and underscores, and starts with a letter: "
                               "\"{}\" isn't one.",
                               MAP_NAME_LIMIT, name);
        }

        const auto known = std::ranges::find_if(maps, [&name](const MapListing& map)
                                                { return isSameName(static_cast<LPCTSTR>(map.name), name); });

        const GameFiles files(EditorDataPath() + "\\");

        if (isGamesMap(files, name) || (known != maps.end() && !known->own))
        {
            return std::format("{} is {}. Choose another name.", name,
                               isAddedMap(files, name) ? "an added map, in the Maps folder"
                                                       : "a map of the game's own");
        }

        if (startsAsCampaignFile(name.c_str()))
        {
            return CAMPAIGN_FILE_NAME;
        }

        if (known != maps.end())
        {
            return std::format("There is a map called {0} already: --map edit {0} changes it. A new map needs another "
                               "name.",
                               name);
        }

        if (isCampaignName(name.c_str()))
        {
            return std::format("{} is a campaign's name too. Choose another name.", name);
        }

        // The list goes by the grounds: a mission that a player put there may be on one called something else.
        const std::string file = CString(name.c_str()).MakeLower().GetString();

        for (const std::string& path :
             {"Data/SaveGame/" + file + ".mpk", "Data/SaveGame/" + file + ".sol", "Data/Missions/" + file + ".fit"})
        {
            if (isThere(EditorDataPath() + "\\" + path.c_str()))
            {
                return std::format("There is a mission called {} already: {}. A new map needs another name.", file,
                                   path);
            }
        }

        return std::nullopt;
    }

    /// <summary>Makes the map the options ask for, or copies the one they name.</summary>
    CommandResult<std::unique_ptr<CommandMap>> madeMap(const CommandOptions& options)
    {
        const bool isCopy = !options.from.empty();

        if (isCopy &&
            (options.size.has_value() || !options.ground.empty() || options.water + options.forest + options.hills > 0))
        {
            return std::unexpected("--from copies a map as it is: it takes no --size, --ground, --water, --forest or "
                                   "--hills.");
        }

        if (isCopy)
        {
            // In its turn, as one to write is: half written, it would be so in the copy for good.
            CommandResult<std::unique_ptr<CommandMap>> copied =
                openCommandMap(options.from, options.solo, /*toWrite=*/true);

            if (!copied)
            {
                return copied;
            }

            if (const size_t mistakes = (*copied)->mistakes(); mistakes > 0)
            {
                return std::unexpected(std::format("{} has {}, so its mission can't be copied: check {} lists them.",
                                                   (*copied)->textName(), counted(mistakes, "mistake", "mistakes"),
                                                   (*copied)->called));
            }

            if (const std::optional<std::string> why = (*copied)->whyMissionStays(); why.has_value())
            {
                return std::unexpected(*why);
            }

            if (options.solo && (*copied)->map().isMatchMap())
            {
                return std::unexpected(std::format("{} is a match map, and its mission is one: a copy of it can't be "
                                                   "--solo.",
                                                   (*copied)->name));
            }

            return copied;
        }

        const auto size = std::ranges::find(NEW_MAP_SIZES, options.size.value_or(NEW_MAP_SIZES[0]));

        if (size == NEW_MAP_SIZES.end())
        {
            return std::unexpected(std::format("--size must be 120, 180 or 240 tiles, not {}.", *options.size));
        }

        const auto* const ground =
            std::ranges::find_if(GROUNDS, [&options](const Ground& known)
                                 { return options.ground.empty() || isSameName(known.name, options.ground); });

        if (ground == std::end(GROUNDS))
        {
            std::vector<std::string> names;
            std::ranges::transform(GROUNDS, std::back_inserter(names),
                                   [](const Ground& known) { return std::string(known.name); });
            return std::unexpected(std::format("--ground must be grass, dirt, sand or ash, not \"{}\"{}",
                                               options.ground, didYouMean(options.ground, names)));
        }

        // The box's sliders give way to each other so.
        if (options.water + options.forest > PERCENT_MOST || options.water + options.hills > PERCENT_MOST)
        {
            return std::unexpected("--water with --forest, and --water with --hills, can't be more than 100.");
        }

        CommandResult<std::unique_ptr<CommandMap>> open = startEditor();

        if (!open)
        {
            return open;
        }

        useTileSet(ground->cermak);
        seedRandom(static_cast<uint32_t>(options.seed));
        const std::optional<bool> made =
            (*open)->document.makeMap(!options.solo, {.size = static_cast<int32_t>(size - NEW_MAP_SIZES.begin()),
                                                      .texture = ground->texture,
                                                      .water = options.water,
                                                      .forest = options.forest,
                                                      .hill = options.hills});

        if (!made.value_or(false))
        {
            return std::unexpected(whyFailed("The map couldn't be made."));
        }

        return open;
    }
}

bool addProblems(CommandReport& report, CommandMap& open)
{
    const std::vector<MCMapProblem> problems = open.problems();
    const auto stopping = std::ranges::count_if(problems, MCStopsSave, &MCMapProblem::Kind);
    report.json["map"] = open.name;
    report.json["mission"] = open.hasMission();
    report.json["stops a save"] = stopping > 0;
    report.json["problems"] = MCOrderedJson::array();
    report.text += headline(open.name, problems.size(), static_cast<size_t>(stopping));
    size_t mistake = 0;

    for (const MCMapProblem& problem : problems)
    {
        const bool stops = MCStopsSave(problem.Kind);
        MCOrderedJson json = {{"what", utf8(problem.Sentence.c_str())}, {"stops a save", stops}};
        std::string line = std::format("  {}{}", stops ? "" : "(warning) ", utf8(problem.Sentence.c_str()));

        // The text's mistakes are the list's first, in the text's order.
        if (problem.Kind == MCMapProblemKind::TextMistake && mistake < open.document.missionText.mistakes.size())
        {
            const MCTextPlace at = open.document.missionText.mistakes[mistake++].At;
            json["line"] = at.Line;
            json["column"] = at.Column;
        }

        if (problem.Piece.has_value())
        {
            const MCMapPiece& piece = *problem.Piece;
            json["at"] = cellJson(piece.Col, piece.Row);

            if (!piece.Name.empty())
            {
                json["type"] = utf8(piece.Name.c_str());
            }

            if (const EditorObject* object = pieceAt(open.map(), piece); object != nullptr && !object->name.empty())
            {
                json["name"] = object->name;
                line += std::format(" \"{}\"", object->name);
            }

            // Unless the sentence says it.
            const std::string at = cellText(piece.Col, piece.Row);
            line += line.contains(at) ? "" : " " + at;
        }

        report.text += line + "\n";
        report.json["problems"].push_back(std::move(json));
    }

    return stopping > 0;
}

void addWritten(CommandReport& report, const SavedFiles& saved)
{
    report.json["wrote"] = saved.written;
    report.text += std::format("Wrote {}:\n", counted(saved.written.size(), "file", "files"));

    for (const std::string& file : saved.written)
    {
        report.text += std::format("  {}\n", file);
    }

    for (const std::string& note : saved.notes)
    {
        report.json["notes"].push_back(note);
        report.text += note + "\n";
    }
}

std::string whyMapStays(const CommandMap& open)
{
    const std::string what = !open.ground.empty() ? std::format("is on the ground of {}", open.ground)
                             : open.added         ? std::string("is an added map, in the Maps folder")
                                                  : std::string("is a map of the game's own");
    return std::format("{} {}, which stays as it is. Make a copy to change: --map new NAME --from {}", open.name, what,
                       open.called);
}

std::vector<MCMapProblem> CommandMap::problems()
{
    std::vector<MCMapProblem> problems = document.findProblems().list;

    // What only a save asks of a mission. One that isn't the map maker's own isn't saved.
    if (own && hasMission() && std::ranges::none_of(problems, MCStopsSave, &MCMapProblem::Kind))
    {
        if (const CString refusal = missionRefusal(map(), name.c_str()); !refusal.IsEmpty())
        {
            problems.push_back(
                {.Kind = MCMapProblemKind::MissionRefused, .Sentence = refusal.GetString(), .Piece = {}});
        }
    }

    return problems;
}

bool CommandMap::hasMission()
{
    return hasText || document.findProblems().hasMission;
}

std::string CommandMap::whyMissionIsnt(std::string_view shown) const
{
    return std::format("{} has {}, so its mission isn't {}: check {} lists them.", textName(),
                       counted(mistakes(), "mistake", "mistakes"), shown, called);
}

std::optional<std::string> CommandMap::whyMissionStays() const
{
    // The map maker's own finished files stay whole until they ask for the text.
    if (own && document.readBackNotes.has_value())
    {
        return std::format(
            "{}'s mission is only in its finished files. --map read {} writes its text, which can then be "
            "changed.",
            name, called);
    }

    const int32_t unknown = map().unlistedUnits;

    if (unknown == 0)
    {
        return std::nullopt;
    }

    return std::format("{}'s mission has {} the editor doesn't know, which a save would remove from it.", name,
                       counted(static_cast<size_t>(unknown), "unit", "units"));
}

void CommandDocument::drawHdPictures(const CString& base)
{
    _pictures.draw(base, objectTypesPath, tileTablePath(), tileSetStringOffset == GTILES_OFFSET, map->briefingMarks);
}

std::vector<EditorSaveFile> CommandDocument::filesOfSave(const CString& path, bool withMission, MissionSave save)
{
    std::vector<EditorSaveFile> files = MapDocument::filesOfSave(path, withMission, save);

    if (newMission.has_value())
    {
        const CString name = mapNameOf(withoutExtension(path));

        for (const CString& file : {missionTextPath(name), ownScriptPath(name)})
        {
            files.push_back({file + NEW_FILE_SUFFIX, EditorFileWrite::Alone});
            files.push_back({file, EditorFileWrite::Replaced});
        }

        std::ranges::transform(newMission->files, std::back_inserter(files), [](const OwnFile& file)
                               { return EditorSaveFile{.path = file.path, .how = EditorFileWrite::Shared}; });
    }

    return files;
}

bool CommandDocument::writeSave(const CString& path, bool withMission, MissionSave save)
{
    if (!MapDocument::writeSave(path, withMission, save))
    {
        return false;
    }

    if (!newMission.has_value())
    {
        return true;
    }

    const CString name = mapNameOf(withoutExtension(path));

    if (!writeText(name, newMission->text))
    {
        return false;
    }

    if (!copyOwnScript(newMission->script, name))
    {
        SayOfSave("Couldn't write " + ownScriptPath(name) + ".");
        return false;
    }

    writeOwnFiles(newMission->files);
    return true;
}

std::vector<std::string> CommandDocument::finishPictures()
{
    _pictures.finish();
    std::vector<std::string> notes;

    for (const OwnPictures::News& news : _pictures.takeNews())
    {
        if (!news.failure.empty())
        {
            notes.push_back(utf8(news.failure.c_str()));
        }

        if (!news.leftOut.empty())
        {
            std::string note = "The new briefing map cannot have marks that overlap or go past its edge.";

            for (const std::string& mark : news.leftOut)
            {
                note += " " + utf8(mark.c_str());
            }

            notes.push_back(std::move(note));
        }
    }

    return notes;
}

std::optional<std::string> whyNotGameFolder()
{
    const CString folder = EditorDataPath();
    return IsGameFolder(folder)
               ? std::nullopt
               : std::optional(std::format("{} isn't a MechCommander folder: it has no SYSTEM.CFG. Name the game's "
                                           "folder with --data.",
                                           utf8(folder)));
}

CommandResult<std::unique_ptr<CommandMap>> startEditor()
{
    const CString folder = EditorDataPath();

    if (const std::optional<std::string> why = whyNotGameFolder(); why.has_value())
    {
        return std::unexpected(*why);
    }

    if (const std::vector<CString> missing = MissingEditorFiles(folder); !missing.empty())
    {
        return std::unexpected(std::format("The map editor's own files aren't in {}: {} is missing.", utf8(folder),
                                           utf8(missing.front())));
    }

    auto open = std::make_unique<CommandMap>();

    if (open->document.openMissions() == nullptr)
    {
        return std::unexpected(whyFailed("The map editor's list of missions couldn't be opened."));
    }

    return open;
}

CommandResult<void> CommandMap::takeTurn(std::string_view mapName)
{
    const CString map(std::string(mapName).c_str());
    std::optional<MapTurn> taken = takeMapTurn(map, TURN_WAIT);

    if (!taken.has_value())
    {
        return std::unexpected(std::format("Another command is writing {}. Nothing was changed: do this one again when "
                                           "that has finished.",
                                           mapName));
    }

    turn = std::move(*taken);

    // Of one that was stopped while this waited for it.
    if (!putBackCutShort(map))
    {
        return std::unexpected(whyFailed(std::format("{} couldn't be put back as it was.", mapName)));
    }

    return {};
}

CommandResult<std::unique_ptr<CommandMap>> openCommandMap(const std::string& name, bool solo, bool toWrite)
{
    CommandResult<std::unique_ptr<CommandMap>> open = startEditor();

    if (!open)
    {
        return open;
    }

    CommandMap& command = **open;
    const std::vector<MapListing> maps = command.document.listMaps();
    const CommandResult<MapListing> listing = listed(maps, name);

    if (!listing)
    {
        return std::unexpected(listing.error());
    }

    // The game's go by their room files: a ground may have several missions, and is often called something else.
    command.name = listing->room.empty() ? std::string(listing->name.GetString()) : listing->room;
    command.called = !listing->room.empty() && sharesRoom(maps, *listing) ? savedAs(*listing) : command.name;

    if (const CommandResult<void> turn = toWrite ? command.takeTurn(command.name) : CommandResult<void>(); !turn)
    {
        return std::unexpected(turn.error());
    }

    command.document.isOnlyRead = !toWrite;

    if (!command.document.openMission(listing->name, listing->match.value_or(!solo), listing->room))
    {
        return std::unexpected(whyFailed(std::format("{} couldn't be opened.", name)));
    }

    // The editor's window says so once a map is open.
    command.document.tellOfHiddenObjects();

    if (listing->own && listing->name.CompareNoCase(command.name.c_str()) != 0)
    {
        command.ground = listing->name.GetString();
    }

    command.own = listing->own && command.ground.empty();
    command.added = listing->added;
    command.hasText = !command.document.missionText.text.empty();
    return open;
}

std::optional<std::string> whyObjectsLost(const CommandMap& open)
{
    return open.document.areObjectsLost
               ? std::optional(
                     std::format("Open {0} in the map editor, look for missing objects, and save it. Its last "
                                 "save stopped before its end, so {0}.obj is not complete.",
                                 open.name))
               : std::nullopt;
}

CommandResult<SavedFiles> saveCommandMap(CommandMap& open, bool withMission)
{
    if (isChangedSince(open))
    {
        return std::unexpected(std::format("Another program changed {} after this command opened it. Nothing was "
                                           "written: do the command again.",
                                           open.name));
    }

    CommandDocument& document = open.document;
    const auto before = savedFiles(document.dataPath);
    const CString path = document.dataPath + TERRAIN_FOLDER + open.name.c_str() + ".fit";
    // The first save makes the folder.
    std::error_code error;
    std::filesystem::create_directories(filePath(document.dataPath + TERRAIN_FOLDER), error);

    const bool saved = document.saveAll(path, withMission);
    SavedFiles result{.notes = document.finishPictures()};

    if (!saved)
    {
        // A file that couldn't be put back is in what was said.
        const std::string why = whyFailed(std::format("{} couldn't be saved.", open.name));
        return std::unexpected(why + (document.isPutBack ? " Its files are as they were." : ""));
    }

    std::vector<std::string>& written = result.written;

    for (const auto& [file, stamp] : savedFiles(document.dataPath))
    {
        if (!std::ranges::contains(before, std::pair(file, stamp)))
        {
            const std::filesystem::path place = file.lexically_relative(filePath(document.dataPath));
            const std::u8string text = place.generic_u8string();
            written.emplace_back(text.begin(), text.end());
        }
    }

    std::ranges::sort(written);
    return result;
}

CommandReport checkCommand(const CommandOptions& options)
{
    const CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(options.name);

    if (!open)
    {
        return CommandReport::notRun(open.error());
    }

    CommandReport report;
    report.end = addProblems(report, **open) ? CommandEnd::Mistakes : CommandEnd::Done;

    if ((*open)->own && !(*open)->hasMission())
    {
        report.text += std::format("It has no mission yet: {} would be its text.\n", (*open)->textName());
    }

    return report;
}

CommandReport buildCommand(const CommandOptions& options)
{
    const CommandResult<std::unique_ptr<CommandMap>> open =
        openCommandMap(options.name, /*solo=*/false, /*toWrite=*/true);

    if (!open)
    {
        return CommandReport::notRun(open.error());
    }

    CommandMap& map = **open;

    if (!map.own)
    {
        return CommandReport::notRun(whyMapStays(map));
    }

    if (!map.hasMission())
    {
        return CommandReport::notRun(std::format("{} has no mission to build. Write its text first, in "
                                                 "Data/Missions/{}.",
                                                 map.name, map.textName()));
    }

    CommandReport report;

    if (const std::optional<std::string> why = map.whyMissionStays(); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    if (const std::optional<std::string> why = whyObjectsLost(map); why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    if (addProblems(report, map))
    {
        report.end = CommandEnd::Mistakes;
        report.json["wrote"] = MCOrderedJson::array();
        report.text += "Nothing was written.\n";
        return report;
    }

    const CommandResult<SavedFiles> written = saveCommandMap(map, true);

    if (!written)
    {
        return CommandReport::notRun(written.error());
    }

    addWritten(report, *written);
    return report;
}

/// <summary>
/// The map maker's own script that the mission of <paramref name="open"/> uses, for the map <paramref name="name"/> to have
/// under its own name; none without one. An error where that would go over another script than it, which the text calls
/// <paramref name="whose"/>, or where one of the two can't be read.
/// </summary>
CommandResult<std::optional<std::vector<uint8_t>>> ownScriptFor(const CommandMap& open, const std::string& name,
                                                                std::string_view whose)
{
    const std::expected<std::optional<std::vector<uint8_t>>, CString> script = open.document.ownScript();
    const CString path = ownScriptPath(CString(name.c_str()));

    if (!script.has_value() || (script->has_value() && isFileUnread(path)))
    {
        return std::unexpected(
            std::format("{} can't be read. Nothing was written.", utf8(script.has_value() ? path : script.error())));
    }

    const std::optional<std::vector<uint8_t>> there = FileBytes(path);

    if (script->has_value() && there.has_value() && *script != there)
    {
        return std::unexpected(std::format("{}{} is there already, with another script than {}. Move it away first.",
                                           name, OWN_SCRIPT_SUFFIX, whose));
    }

    return *script;
}

CommandReport readCommand(const CommandOptions& options)
{
    const CommandResult<std::unique_ptr<CommandMap>> opened =
        openCommandMap(options.name, /*solo=*/false, /*toWrite=*/true);

    if (!opened)
    {
        return CommandReport::notRun(opened.error());
    }

    CommandMap& open = **opened;

    if (!open.own)
    {
        return CommandReport::notRun(whyMapStays(open));
    }

    const CString name(open.name.c_str());

    if (isThere(missionTextPath(name)))
    {
        return CommandReport::notRun(
            std::format("{}'s mission has its text already: Data/Missions/{}.", open.name, open.textName()));
    }

    if (!open.hasMission())
    {
        return CommandReport::notRun(std::format("{} has no mission to read.", open.name));
    }

    // Its script may include the map maker's by another map's name. With a text the map has it by its own name alone.
    const CommandResult<std::optional<std::vector<uint8_t>>> script =
        ownScriptFor(open, open.name, "the one the mission uses");

    if (!script)
    {
        return CommandReport::notRun(script.error());
    }

    CommandReport report;
    static_cast<void>(addProblems(report, open));
    const CString scriptPath = ownScriptPath(name);
    const bool isScriptNew = script->has_value() && !isThere(scriptPath);

    if (!copyOwnScript(*script, name))
    {
        return CommandReport::notRun(std::format("Couldn't write {}.", utf8(scriptPath)));
    }

    const std::optional<CString> keptOrders = open.document.map->keptOrdersPath(name);

    if (!open.document.map->keepUnreadOrders(name))
    {
        return CommandReport::notRun(std::format("Couldn't write {}.", utf8(*keptOrders)));
    }

    if (!writeMissionText(name, open.document.writtenText()))
    {
        return CommandReport::notRun(std::format("Couldn't write {}.", utf8(missionTextPath(name))));
    }

    SavedFiles saved = {.written = {std::format("Data/Missions/{}", open.textName())}, .notes = {}};

    if (keptOrders.has_value())
    {
        saved.written.push_back("Data/Missions/Warriors/" + utf8(keptOrders->Mid(keptOrders->ReverseFind('\\') + 1)));
    }

    if (isScriptNew)
    {
        saved.written.push_back(std::format("Data/Missions/{}{}", open.name, OWN_SCRIPT_SUFFIX));
    }

    addWritten(report, saved);
    return report;
}

CommandReport newCommand(const CommandOptions& options)
{
    const CommandResult<std::unique_ptr<CommandMap>> editor = startEditor();

    if (!editor)
    {
        return CommandReport::notRun(editor.error());
    }

    // Before its name is looked for: another command may be making a map called so.
    if (const CommandResult<void> turn = (*editor)->takeTurn(options.name); !turn)
    {
        return CommandReport::notRun(turn.error());
    }

    if (const std::optional<std::string> why = whyNotName(options.name, (*editor)->document.listMaps());
        why.has_value())
    {
        return CommandReport::notRun(*why);
    }

    const CString name(options.name.c_str());

    if (isThere(missionTextPath(name)))
    {
        return CommandReport::notRun(std::format("There is a mission's text called {}{} already, without a map. Move "
                                                 "it away first.",
                                                 options.name, MISSION_TEXT_SUFFIX));
    }

    const CommandResult<std::unique_ptr<CommandMap>> made = madeMap(options);

    if (!made)
    {
        return CommandReport::notRun(made.error());
    }

    CommandMap& open = **made;
    // A copy brings the map maker's own script, which isn't to go over another. A new map has none, but may take one that
    // was written for it.
    const CommandResult<std::optional<std::vector<uint8_t>>> ownScript =
        ownScriptFor(open, options.name, open.name + OWN_SCRIPT_SUFFIX);
    // All of the map it copies is read: others may have it.
    open.turn.reset();

    if (!ownScript)
    {
        return CommandReport::notRun(ownScript.error());
    }

    if (const std::optional<BriefingOwner> other =
            briefingOfAnother(open.document.database, name, open.map().isMatchMap());
        other.has_value())
    {
        return CommandReport::notRun(
            std::format("{}'s briefing would be {}, which is the briefing of {}. Choose another "
                        "name.",
                        options.name, utf8(other->file), utf8(other->mission)));
    }

    // A copy's mission comes with it, in its text's own words where it has one.
    const std::string text = open.document.writtenText();
    open.name = options.name;
    // All of it or nothing: a map left without its mission would keep the next try from the name.
    open.document.newMission = {.text = text, .script = *ownScript, .files = addedFilesOf(open.map())};
    // What the copy hasn't of the map it's made from, which a save forgets.
    std::vector<std::string> notes;
    std::ranges::transform(open.document.readBackNotes.value_or(std::vector<std::string>()), std::back_inserter(notes),
                           MCWindows1252::Utf8Of);
    CommandResult<SavedFiles> written = saveCommandMap(open, false);

    if (!written)
    {
        return CommandReport::notRun(written.error());
    }

    const EditorMap& map = open.map();
    CommandReport report;
    report.json["map"] = open.name;
    report.json["tiles"] = map.maxRow + 1;
    report.json["cells"] = map.maxRow * MAP_CELLS_PER_TILE;
    report.text =
        std::format("{}: a {} map of {} tiles, {} cells a side.\n", open.name,
                    map.isMatchMap() ? "match" : "single-player", map.maxRow + 1, map.maxRow * MAP_CELLS_PER_TILE);
    written->notes.insert(written->notes.begin(), notes.begin(), notes.end());
    addWritten(report, *written);
    report.text += std::format("Its mission is yours to write, in Data/Missions/{}.\n", open.textName());
    return report;
}
