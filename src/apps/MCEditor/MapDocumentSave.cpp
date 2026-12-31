#include "stdafx.h"
#include "MapDocument.h"
#include "MapDocumentFiles.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorHdPictures.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorPalette.h"
#include "FitAbl.h"
#include "MapProblems.h"
#include "MissionEvents.h"
#include "MissionFile.h"
#include "MissionForce.h"
#include "MissionKind.h"
#include "MissionRecordSet.h"
#include "MissionWriteBack.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "QuietSave.h"
#include "ScriptMistake.h"
#include "TileLibrary.h"
#include "UnitBrain.h"
#include "WaysOut.h"
#include "MapOverlay.h"
#include "vfx/vfxtile.h"
#include "ai/move.h"
#include "platform/MCWindows1252.h"
#include "resource.h"

#ifndef MC_EDITOR_PORTABLE
#include <direct.h>
#endif
#include <format>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

// The saves of a map and its mission that need no window (0x0044a880-0x0044c990): the working files, the map's files, the
// pathfinding maps built from them, the mission's files and what's asked first. DreditorDocSave.cpp has the rest.

namespace
{
    /// <summary>"Couldn't open the %s file."</summary>
    inline constexpr UINT FILE_OPEN_FAILED = 0xe006;
    /// <summary>Port-only: what's said of a file that didn't open or wasn't all written.</summary>
    const char* const FILE_WRITE_FAILED = "Couldn't write %s.";
    /// <summary>Port-only (Redux HD): what's said of a file a save needs that is there and can't be read.</summary>
    const char* const FILE_READ_FAILED = "Couldn't read %s.";
    /// <summary>Port-only (Redux HD): what's said of a file that couldn't be kept as it was (SaveBackup::take).</summary>
    const char* const FILE_COPY_FAILED = "Couldn't copy %s before saving.";
    /// <summary>Port-only (Redux HD): what's said of a map that the map command writes.</summary>
    const char* const MAP_WRITTEN_BY_ANOTHER =
        "Another program is writing %s. Nothing was saved: save it again when that has finished.";
    /// <summary>Port-only (Redux HD): what's said of more than one unit that can't move, and the most it names.</summary>
    const char* const UNITS_CANNOT_MOVE =
        "The map is saved. These units cannot move in the game. Move them to ground that units can enter.\n";
    constexpr size_t MOST_UNITS_NAMED = 8;
    /// <summary>Port-only (Redux HD): what's said after a mistake in the map maker's own script, which stops a save.</summary>
    const char* const SCRIPT_MISTAKE_HELP =
        "\nCorrect the script, then save again. Save Map Only saves the map without it.";
    /// <summary>The working files without a document path, under the current folder.</summary>
    const char* const WORKING_FOLDER = "\\data\\terrain";
    const char* const WORKING_NAME = "\\Working";
    /// <summary>Added to the document's name for its working files, which no map's name can have in it.</summary>
    // Port: the original's is "~1", which Windows gives as a short name to a map with a longer one: forest's working files
    // were forestwinter's own.
    const char* const WORKING_SUFFIX = "~working";
    /// <summary>The map files' extensions.</summary>
    const char* const ELV_EXTENSION = ".elv";
    const char* const OBJ_EXTENSION = ".obj";
    const char* const PRE_EXTENSION = ".pre";
    const char* const BDG_EXTENSION = ".bdg";
    const char* const TGA_EXTENSION = ".tga";
    const char* const LOGISTIC_TGA_EXTENSION = ".log.tga";

    /// <summary>The packets of a packet file that holds them as they are, from the file's bytes.</summary>
    std::vector<std::vector<uint8_t>> packetsOf(std::span<const uint8_t> bytes)
    {
        // The magic and the table's end, then where each packet begins.
        constexpr size_t TABLE_START = 8;
        const auto offsetAt = [&](size_t at)
        {
            uint32_t offset = 0;
            std::memcpy(&offset, &bytes[at], sizeof(offset));
            return static_cast<size_t>(offset);
        };

        std::vector<std::vector<uint8_t>> packets;

        if (bytes.size() < TABLE_START)
        {
            return packets;
        }

        const size_t tableEnd = (std::min)(offsetAt(sizeof(uint32_t)), bytes.size());

        for (size_t at = TABLE_START; at + sizeof(uint32_t) <= tableEnd; at += sizeof(uint32_t))
        {
            const size_t next = at + sizeof(uint32_t);
            const size_t end = next < tableEnd ? (std::min)(offsetAt(next), bytes.size()) : bytes.size();
            const size_t begin = (std::min)(offsetAt(at), end);
            packets.emplace_back(bytes.begin() + static_cast<ptrdiff_t>(begin),
                                 bytes.begin() + static_cast<ptrdiff_t>(end));
        }

        return packets;
    }

    /// <summary>Port-only (Redux HD): one of the map's files, by its extension, and how a save writes it.</summary>
    struct MapFile
    {
        const char* extension;
        EditorFileWrite how;
    };

    /// <summary>
    /// Port-only (Redux HD): the map's files every save writes (saveMap), those a full save adds (saveAll), and its Redux HD
    /// pictures, drawn after it (drawHdPictures), whose suffixes' literals end in a null.
    /// </summary>
    const MapFile SAVED_MAP_FILES[] = {{ELV_EXTENSION, EditorFileWrite::Shared},
                                       {OBJ_EXTENSION, EditorFileWrite::Alone},
                                       {FIT_EXTENSION, EditorFileWrite::Alone}};
    const MapFile FULL_SAVE_MAP_FILES[] = {
        {BDG_EXTENSION, EditorFileWrite::Alone}, {DAT_EXTENSION, EditorFileWrite::Alone},
        {GMM_EXTENSION, EditorFileWrite::Alone}, {PRE_EXTENSION, EditorFileWrite::Alone},
        {TGA_EXTENSION, EditorFileWrite::Alone}, {LOGISTIC_TGA_EXTENSION, EditorFileWrite::Alone}};
    const char* const HD_PICTURES[] = {MCMapPictures::BriefingMapSuffix.data(), MCMapPictures::MinimapSuffix.data()};

    /// <summary>The folder under the game folder the mission's files go to, and the pilots' orders' in it.</summary>
    const char* const MISSIONS_FOLDER = "Data\\Missions";
    const char* const WARRIORS_FOLDER = "\\Warriors";
    /// <summary>The size of the buffer an exception's message is read into.</summary>
    inline constexpr UINT ERROR_TEXT_SIZE = 0x100;
    /// <summary>Port-only (Redux HD): what a text begins with whose mission was read from a finished map's files.</summary>
    inline constexpr const char* READ_BACK_COMMENT =
        "// The editor read this mission from a finished map's files. These parts are different:\n";
    /// <summary>The files the save writes: made, written only, other writers kept out.</summary>
    inline constexpr UINT SAVE_OPEN_FLAGS = CFile::modeCreate | CFile::shareDenyWrite | CFile::modeWrite;
    inline constexpr UINT PATH_MAP_OPEN_FLAGS = CFile::modeCreate | CFile::modeWrite;
    /// <summary>What a map's settings end with, and what goes before it for one whose movement is kept.</summary>
    const char* const FIT_END = "FITend";
    const char* const KEPT_MOVEMENT_BLOCK = "[MovementData]\r\n%s\r\n\r\n%s";
    /// <summary>Port-only (Redux HD): the editor's tile table under Teditor.</summary>
    const char* const TILES_TABLE = "\\Tiles.csv";

    /// <summary>
    /// Tells that <paramref name="fileName"/> didn't open or wasn't written, by the format string
    /// <paramref name="format"/>.
    /// </summary>
    /// <remarks>
    /// EB-099 fixed: the original never loads the format string for the path maps', the buildings' and the preload's
    /// files, whose box is empty, and writes to a path map that didn't open.
    /// </remarks>
    void reportOpenFailure(const CString& format, const CString& fileName)
    {
        CString message;
        message.Format(format, static_cast<LPCTSTR>(fileName));
        SayOfSave(message);
    }

    /// <summary>Deletes <paramref name="files"/>, which are there.</summary>
    /// <returns>Whether they all went; the first that didn't is said.</returns>
    bool deleteFiles(const std::vector<CString>& files)
    {
        const auto kept = std::ranges::find_if(files, [](const CString& file) { return DeleteFileA(file) == FALSE; });

        if (kept != files.end())
        {
            reportOpenFailure(FILE_WRITE_FAILED, *kept);
        }

        return kept == files.end();
    }

    /// <summary>
    /// Counts the use of every tile of <paramref name="map"/>, which 1998's editor did only of those its view had drawn: a
    /// save lists the tiles in use for the game to read ahead (EditorMap::writePreload).
    /// </summary>
    void useTiles(EditorMap& map)
    {
        // Drawn outside a picture of one pixel, which reads the tile and its overlay and draws nothing.
        constexpr int32_t SIDE = 1;
        constexpr int32_t OUTSIDE = 0x4000;
        uint8_t pixel = 0;

        for (EditorTile& tile : map.tiles)
        {
            tile.drawArt(&pixel, SIDE, SIDE, OUTSIDE, OUTSIDE, nullptr, VFX_NO_OUTLINE, 0);

            if (tile.overlay != nullptr)
            {
                tile.overlay->draw(&pixel, SIDE, SIDE, OUTSIDE, OUTSIDE, nullptr, 0);
            }
        }
    }
}

CString MapDocument::workingPath()
{
    const CString path = m_strPathName;
    char folder[MAX_PATH];
    _getcwd(folder, MAX_PATH);

    if (path.IsEmpty())
    {
        workingName = CString(folder) + WORKING_FOLDER;
        _mkdir(workingName);
        workingName += WORKING_NAME;
    }
    else
    {
        workingName = path.Left(path.ReverseFind('.'));
    }

    // Original behaviour: the name is compared with a one-character string of 0xfe, never it, so the suffix is always added.
    // The original's of a document without a path are called Working, as a map can be, whose files they went over.
    workingName += WORKING_SUFFIX;
    return workingName;
}

std::vector<EditorSaveFile> MapDocument::filesOfSave(const CString& path, bool withMission, MissionSave save)
{
    const CString base = withoutExtension(path);
    std::vector<EditorSaveFile> files;
    const auto addMapFiles = [&](std::span<const MapFile> mapFiles)
    {
        for (const MapFile& file : mapFiles)
        {
            files.push_back({base + file.extension, file.how});
        }
    };

    addMapFiles(SAVED_MAP_FILES);

    if (save == MissionSave::Full)
    {
        addMapFiles(FULL_SAVE_MAP_FILES);
    }
    else
    {
        const bool takesRoutes = takesRoutesAlong(base);

        if (takesRoutes || !map->keptMovement.isEmpty())
        {
            files.push_back({base + DAT_EXTENSION, EditorFileWrite::Alone});
        }

        if (takesRoutes)
        {
            files.push_back({base + GMM_EXTENSION, EditorFileWrite::Alone});
        }
    }

    if (withMission)
    {
        const CString name = mapNameOf(base);
        const std::vector<EditorSaveFile> missionFiles = map->missionFiles(database, name, save);
        files.insert(files.end(), missionFiles.begin(), missionFiles.end());
        files.push_back({missionTextPath(name) + NEW_FILE_SUFFIX, EditorFileWrite::Alone});
        files.push_back({missionTextPath(name), EditorFileWrite::Replaced});
        std::ranges::transform(filesOfOtherKind(database, name, map->isMatchMap()), std::back_inserter(files),
                               [](const CString& file)
                               { return EditorSaveFile{.path = file, .how = EditorFileWrite::Replaced}; });

        // The map maker's own script comes with the mission to another name, and to its own if it isn't there yet.
        if (const std::optional<std::vector<uint8_t>> script = ownScript().value_or(std::nullopt);
            script.has_value() && (missionName().CompareNoCase(name) != 0 || FileBytes(ownScriptPath(name)) != script))
        {
            files.push_back({ownScriptPath(name) + NEW_FILE_SUFFIX, EditorFileWrite::Alone});
            files.push_back({ownScriptPath(name), EditorFileWrite::Replaced});
        }

        // The mission's FIT and script, FitAbl's files.
        if (save == MissionSave::Full)
        {
            for (const char* suffix : EDITOR_MISSION_FILE_SUFFIXES)
            {
                files.push_back({dataPath + MISSIONS_FOLDER + "\\" + name + suffix, EditorFileWrite::Alone});
            }
        }
    }

    return files;
}

bool MapDocument::canWriteSave(const CString& path, bool withMission, MissionSave save)
{
    std::vector<EditorSaveFile> files = filesOfSave(path, withMission, save);

    if (save == MissionSave::Full)
    {
        for (const char* picture : HD_PICTURES)
        {
            files.push_back({withoutExtension(path) + picture, EditorFileWrite::Shared});
        }
    }

    if (withMission)
    {
        files.push_back({dataPath + TEDITOR_FOLDER + "\\" + FITABL_FILE, EditorFileWrite::Shared});

        // Taken for none, the map maker's own script would be left out of the mission's, or written over.
        for (const CString& script : {ownScriptPath(missionName()), ownScriptPath(mapNameOf(withoutExtension(path)))})
        {
            if (isFileUnread(script))
            {
                reportOpenFailure(FILE_READ_FAILED, script);
                return false;
            }
        }
    }

    if (const std::optional<CString> unwritable = FirstUnwritable(files); unwritable.has_value())
    {
        reportOpenFailure(FILE_WRITE_FAILED, *unwritable);
        return false;
    }

    return true;
}

bool MapDocument::mayBeSaved(const CString& path, bool withMission, MissionSave save)
{
    const CString name = mapNameOf(withoutExtension(path));
    return (missionName().CompareNoCase(name) != 0 || mayReplaceFiles(withMission)) &&
           (!withMission ||
            (mayTakeBriefings(name) && checkMission(name) && mayReplaceText(name) && mayTakeOwnScript(name) &&
             mayTakeLaunch(name) && (save != MissionSave::Full || mayWriteOrdersScript(name))));
}

bool MapDocument::saveMap(const CString& path, bool withMission, MissionSave save)
{
    const CString base = withoutExtension(path);
    CString name = mapNameOf(base);
    const bool isSaved =
        writeMap(base, save) && (!withMission || (writeMission(database, name, save) && saveText(name)));

    // What a save that failed part way wrote is no other program's change; what it didn't write still can be. A new name's
    // files aren't the open map's, nor are the working files (workingPath).
    if (missionName().CompareNoCase(mapNameOf(base)) == 0)
    {
        const FileStamp text = _stamps.back();
        noteFiles();

        if (!withMission)
        {
            _stamps.back() = text;
        }
    }

    return isSaved;
}

bool MapDocument::saveText(const CString& name)
{
    std::string text = writtenText();

    if (!writeText(name, text))
    {
        return false;
    }

    missionText = {.text = std::move(text)};
    readBackNotes.reset();
    isScriptLost = false;
    return true;
}

bool MapDocument::writeText(const CString& name, const std::string& text)
{
    if ((_backup.has_value() && !_backup->noteText(text)) || !writeMissionText(name, text))
    {
        reportOpenFailure(FILE_WRITE_FAILED, missionTextPath(name));
        return false;
    }

    return true;
}

std::string MapDocument::writtenText() const
{
    std::string comments;

    if (missionText.text.empty() && readBackNotes.has_value() && !readBackNotes->empty())
    {
        comments = READ_BACK_COMMENT;

        for (const std::string& note : *readBackNotes)
        {
            comments += "// " + MCWindows1252::Utf8Of(note) + "\n";
        }
    }

    return comments + MCMissionText(missionOf(*map), missionText.text);
}

bool MapDocument::writeMission(DaoDatabase& rows, CString& name, MissionSave save)
{
    findWaysOut();
    return map->saveMission(rows, name, save);
}

void MapDocument::findWaysOut()
{
    const ScenarioMap* movement = movementNow();
    map->waysOut = movement != nullptr ? waysOutOf(*map, *movement) : std::vector<MCScriptPlace>();
}

bool MapDocument::takesRoutesAlong(const CString& base)
{
    // Those that are there may be another ground's, of a save since the map was opened.
    return _routesAsOpened.has_value() && isMovementAsOpened() &&
           (FileStamp::of(base + GMM_EXTENSION) == FileStamp{} ||
            FileBytes(base + DAT_EXTENSION) != std::optional(_routesAsOpened->Movement));
}

bool MapDocument::writeRoutes(const CString& gmmName, const std::vector<uint8_t>& routes)
{
    CFile gmmFile;

    if (!gmmFile.Open(gmmName, PATH_MAP_OPEN_FLAGS))
    {
        reportOpenFailure(FILE_WRITE_FAILED, gmmName);
        return false;
    }

    gmmFile.Write(routes.data(), static_cast<UINT>(routes.size()));
    return true;
}

bool MapDocument::writeMovement(const CString& datName)
{
    const ScenarioMap* movement = movementNow();
    CFile datFile;

    if (movement == nullptr || !datFile.Open(datName, PATH_MAP_OPEN_FLAGS))
    {
        reportOpenFailure(FILE_WRITE_FAILED, datName);
        return false;
    }

    movement->write(&datFile);
    datFile.Close();
    return true;
}

bool MapDocument::writeMap(const CString& base, MissionSave save)
{
    CreateDirectoryA(base.Left(lastSeparator(base)), nullptr);
    const CString elvName = base + ELV_EXTENSION;
    const CString objName = base + OBJ_EXTENSION;
    const CString fitName = base + FIT_EXTENSION;
    CString openFailed;
    openFailed.LoadString(FILE_OPEN_FAILED);
    CFile elvFile;

    if (!elvFile.Open(elvName, SAVE_OPEN_FLAGS))
    {
        reportOpenFailure(openFailed, elvName);
        return false;
    }

    {
        CArchive archive(&elvFile, CArchive::store, ARCHIVE_BUFFER);
        map->writeElevations(archive);
        archive.Close();
    }

    elvFile.Close();
    CFile objFile;

    if (!objFile.Open(objName, CFile::modeCreate | CFile::modeWrite))
    {
        reportOpenFailure(openFailed, objName);
        return false;
    }

    {
        CArchive archive(&objFile, CArchive::store, ARCHIVE_BUFFER);
        map->writeObjects(archive, objFile);
        archive.Close();
    }

    // The terrain's settings: Template.txt with the block count, the elevations' range and the tile set.
    // Port: a document opened when another had loaded the libraries (openMap) hasn't read it yet.
    if (templateText == nullptr)
    {
        loadTemplate();
    }

    int32_t highest = 0;
    int32_t lowest = 0x7fffffff;

    for (int32_t col = 0; col < map->maxRow; col++)
    {
        for (int32_t row = 0; row < map->maxCol; row++)
        {
            const int32_t elevation = map->vertexElevation(col, row);
            highest = (std::max)(highest, elevation);
            lowest = (std::min)(lowest, elevation);
        }
    }

    const auto blocks = static_cast<int32_t>(static_cast<uint32_t>(map->maxRow + 1) / MAP_BLOCK_TILES);
    const char* const tileSet = objectLibrary->gTiles ? "GTiles" : "Tiles";

    // Original behaviour (EB-097): the lowest elevation goes in as HighestPoint and the highest as LowestPoint.
    CString settings;
    settings.Format(templateText, blocks, lowest + 1, highest + 1, tileSet);

    // Port-only (Redux HD): a map with movement of its own says so, and has its file with every save, a Quick Save's too:
    // what the editor would make of the ground alone is another (KeptMovement).
    const bool isMovementKept = !map->keptMovement.isEmpty();
    const bool takesRoutes = save == MissionSave::Quick && takesRoutesAlong(base);

    if (isMovementKept)
    {
        // A full save writes the routes too. A Quick Save leaves those that are there.
        const auto areRoutesThere = [&fitName]
        {
            const std::vector<uint8_t> there = FileBytes(fitName).value_or(std::vector<uint8_t>());
            return std::string_view(reinterpret_cast<const char*>(there.data()), there.size())
                .contains(KEPT_ROUTES_LINE);
        };

        CString lines = KEPT_MOVEMENT_LINE;

        if (save == MissionSave::Full || takesRoutes || (areRoutesThere() && isMovementAsOpened()))
        {
            lines += CString("\r\n") + KEPT_ROUTES_LINE;
        }

        CString end;
        end.Format(KEPT_MOVEMENT_BLOCK, static_cast<LPCTSTR>(lines), FIT_END);
        settings.Replace(FIT_END, end);
    }

    if ((isMovementKept || takesRoutes) && !writeMovement(base + DAT_EXTENSION))
    {
        return false;
    }

    if (takesRoutes && !writeRoutes(base + GMM_EXTENSION, _routesAsOpened->Routes))
    {
        return false;
    }

    FILE* fit = nullptr;
    fopen_s(&fit, fitName, "w+");
    const bool printed = fit != nullptr && fputs(settings, fit) >= 0;

    // Port: a file that didn't open (read-only) or isn't all written (a full disk) fails the save, as the two above do.
    if (fit == nullptr || fclose(fit) != 0 || !printed)
    {
        reportOpenFailure(FILE_WRITE_FAILED, fitName);
        return false;
    }

    return true;
}

void MovementMapDeleter::operator()(ScenarioMap* movement) const
{
    movement->destroy();
    delete movement;
}

MapState MapDocument::mapState() const
{
    return {.map = map, .changes = _edits, .action = undoActions.current};
}

const ScenarioMap* MapDocument::movementNow()
{
    if (_movement != nullptr && _movementState == mapState())
    {
        return _movement.get();
    }

    // What's said of a missing template.fit is for a save.
    const QuietSave quiet;
    std::vector<uint8_t> elevations =
        bytesWritten([this](CArchive& archive, CFile&) { return map->writeElevations(archive); });
    CMemFile elvFile(elevations.data(), static_cast<UINT>(elevations.size()));
    _movement.reset(new ScenarioMap());
    _movementState = mapState();

    if (_movement->buildFromTerrain(elvFile, map, dataPath, tileSetStringOffset == GTILES_OFFSET) == 0)
    {
        _movement.reset();
    }

    return _movement.get();
}

ProblemsState MapDocument::problemsState() const
{
    return {.map = mapState(),
            .mission = std::string(static_cast<LPCTSTR>(missionName())),
            .scripts =
                map != nullptr ? ownScriptFiles(*map, missionName(), _scriptLook.files) : std::vector<OwnScriptFile>()};
}

std::optional<std::string> MapDocument::scriptMistake()
{
    // It takes a mission written, and is asked for several times of one: once a change.
    if (_scriptsLookedAt != problemsState())
    {
        findWaysOut();
        const CString name = m_strPathName.IsEmpty() ? CString(WrittenMission::NAME) : missionName();

        if (_scriptAsOpened.has_value())
        {
            // A save has still to write it: a copy's units may have names of it in their scripts.
            _scriptLook = scriptMistakeWith(*map, std::string(_scriptAsOpened->begin(), _scriptAsOpened->end()),
                                            missionName().IsEmpty() ? GetTitle() : missionName());
        }
        else
        {
            _scriptLook = hasOwnScripts(*map, name) ? scriptMistakeIn(*map, name) : ScriptLook();
        }

        // The files it read count from here on, those that a script includes among them.
        _scriptsLookedAt = problemsState();
    }

    return _scriptLook.mistake;
}

MapProblems MapDocument::findProblems()
{
    if (map == nullptr)
    {
        return {};
    }

    const ScenarioMap* movement = movementNow();
    MCMapFacts facts = mapFactsOf(*map, movement);
    facts.MovementMissing = movement == nullptr;
    // A text that says little yet is a mission's all the same. One with mistakes isn't on the map, whatever that lacks.
    const bool hasMission = MCHasMission(facts) || (!missionText.text.empty() && missionText.mistakes.empty());
    std::vector<MCMapProblem> problems = MCProblemsToShow(MCMapProblemsOf(facts), hasMission);
    // The text's mistakes come first: the map isn't what it says until they're mended.
    std::vector<MCMapProblem> mistakes;
    std::ranges::transform(
        missionText.mistakes, std::back_inserter(mistakes),
        [this](const MCTextMistake& mistake)
        {
            return MCMapProblem{.Kind = MCMapProblemKind::TextMistake,
                                .Sentence = std::format("{}{}, line {}: {}", static_cast<LPCTSTR>(missionName()),
                                                        MISSION_TEXT_SUFFIX, mistake.At.Line,
                                                        MCWindows1252::BytesOf(mistake.What).value_or(mistake.What))};
        });
    problems.insert(problems.begin(), mistakes.begin(), mistakes.end());

    // Of a mission that a save would write: the game never loads another.
    if (hasMission && std::ranges::none_of(problems, MCStopsSave, &MCMapProblem::Kind))
    {
        if (const std::optional<std::string> mistake = scriptMistake(); mistake.has_value())
        {
            problems.insert(problems.begin(),
                            {.Kind = MCMapProblemKind::ScriptMistake, .Sentence = *mistake, .Piece = {}});
        }

        // Reading a finished mission back says so too.
        if (const std::optional<std::string>& unchecked = _scriptLook.unchecked;
            unchecked.has_value() &&
            !std::ranges::contains(readBackNotes.value_or(std::vector<std::string>()), *unchecked))
        {
            problems.push_back({.Kind = MCMapProblemKind::ScriptNotChecked, .Sentence = *unchecked, .Piece = {}});
        }
    }

    for (const std::string& note : readBackNotes.value_or(std::vector<std::string>()))
    {
        problems.push_back({.Kind = MCMapProblemKind::ReadBack, .Sentence = note, .Piece = {}});
    }

    return {.list = std::move(problems), .hasMission = hasMission || !mistakes.empty()};
}

bool MapDocument::checkMission(const CString& name)
{
    const bool passed = map->checkMission(database, name, _ordersToClear);

    if (!passed)
    {
        forgetOrdersToClear();
    }

    return passed;
}

std::vector<MapDocument::ClearedOrders> MapDocument::clearOrders()
{
    std::vector<ClearedOrders> cleared;

    for (MoverObject* const unit : std::exchange(_ordersToClear, {}))
    {
        cleared.push_back({.unit = unit, .orders = std::unique_ptr<UnitBrain>(std::exchange(unit->brain, nullptr))});
        unit->resetBrain();
        _edits++;
    }

    return cleared;
}

void MapDocument::forgetOrdersToClear()
{
    _ordersToClear.clear();
}

CString MapDocument::tileTablePath() const
{
    return dataPath + TEDITOR_FOLDER + TILES_TABLE;
}

std::expected<MCMapPictures::MCMapData, std::string> MapDocument::mapNow()
{
    // What's said of a missing template.fit is for a save.
    const QuietSave quiet;
    MapFileBytes files;
    files.gTiles = tileSetStringOffset == GTILES_OFFSET;
    files.elv = bytesWritten([this](CArchive& archive, CFile&) { return map->writeElevations(archive); });
    files.objectBlocks =
        packetsOf(bytesWritten([this](CArchive& archive, CFile& file) { return map->writeObjects(archive, file); }));

    if (movementNow() == nullptr)
    {
        return std::unexpected(std::string("the map's movement map can't be made"));
    }

    CMemFile datFile(MEMORY_FILE_GROWTH);
    _movement->write(&datFile);
    files.dat = bytesOf(datFile);
    return mapDataOf(files, objectTypesPath);
}

bool MapDocument::updatePathMaps(const CString& elvName)
{
    ScenarioMap*& scenarioMap = map->scenarioMap;
    GlobalMap*& globalMap = map->globalMap;
    std::unique_ptr<ScenarioMap, MovementMapDeleter> built(new ScenarioMap());

    // Port: the original writes one that wasn't made, without Teditor\template.fit, all the same.
    if (built->buildFromTerrain(elvName, map, dataPath, tileSetStringOffset == GTILES_OFFSET) == 0)
    {
        return false;
    }

    if (scenarioMap != nullptr && globalMap != nullptr && globalMap->areas != nullptr && built->isSameAs(*scenarioMap))
    {
        return true;
    }

    if (scenarioMap != nullptr)
    {
        scenarioMap->destroy();
        delete scenarioMap;
    }

    scenarioMap = built.release();

    if (globalMap != nullptr)
    {
        globalMap->destroy();
        delete globalMap;
    }

    globalMap = new GlobalMap();
    globalMap->init(scenarioMap);
    return true;
}

void MapDocument::buildPathMaps()
{
    const CString working = workingPath();
    saveMap(working, false, MissionSave::Full);
    const CString base = withoutExtension(working);
    const CString elvName = base + ELV_EXTENSION;
    const CString gmmName = base + GMM_EXTENSION;
    const CString datName = base + DAT_EXTENSION;

    if (!updatePathMaps(elvName))
    {
        return;
    }

    CFile datFile;

    if (datFile.Open(datName, PATH_MAP_OPEN_FLAGS))
    {
        map->scenarioMap->write(&datFile);
    }
    else
    {
        reportOpenFailure(FILE_WRITE_FAILED, datName);
    }

    CFile gmmFile;

    if (gmmFile.Open(gmmName, PATH_MAP_OPEN_FLAGS))
    {
        map->globalMap->write(&gmmFile);
    }
    else
    {
        reportOpenFailure(FILE_WRITE_FAILED, gmmName);
    }
}

bool MapDocument::saveWhole(const CString& path, bool withMission, MissionSave save)
{
    bool isSaved = false;
    isPutBack = true;

    try
    {
        // A file it couldn't write stops the save before the first is written, not halfway. The files are copied once every
        // question is answered: another program may write them while one waits, or while the save waits for its turn.
        const std::array<FileStamp, 3> asked = stampsOf(withoutExtension(path));
        isSaved = canWriteSave(path, withMission, save) && mayBeSaved(path, withMission, save) &&
                  SayAfter([&] { return writeWhole(path, withMission, save, asked); });
    }
    catch (CException* exception)
    {
        char error[ERROR_TEXT_SIZE];
        exception->GetErrorMessage(error, sizeof(error));
        exception->Delete();
        CString message;
        message.Format(IDS_FAILED_TO_SAVE_S, static_cast<const char*>(path), error);
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        showMessageBox(message, caption, MB_OK);
    }

    forgetOrdersToClear();
    return isSaved;
}

bool MapDocument::writeWhole(const CString& path, bool withMission, MissionSave save,
                             const std::array<FileStamp, 3>& asked)
{
    const CString name = mapNameOf(withoutExtension(path));
    const std::optional<MapTurn> turn = takeMapTurn(name, WINDOW_TURN_WAIT);

    if (!turn.has_value())
    {
        reportOpenFailure(MAP_WRITTEN_BY_ANOTHER, name);
        return false;
    }

    if (!putBackCutShort(name))
    {
        isPutBack = false;
        return false;
    }

    if (!isAsAsked(withoutExtension(path), asked, withMission))
    {
        return false;
    }

    std::vector<CString> files;
    std::ranges::transform(filesOfSave(path, withMission, save), std::back_inserter(files), &EditorSaveFile::path);
    _backup.emplace(name);

    if (const std::optional<CString> uncopied = _backup->take(files); uncopied.has_value())
    {
        reportOpenFailure(FILE_COPY_FAILED, *uncopied);
        _backup.reset();
        return false;
    }

    const OpenMissionText text = missionText;
    const std::optional<std::vector<std::string>> notes = readBackNotes;
    const bool wasScriptLost = isScriptLost;
    const std::array<FileStamp, 3> stamps = _stamps;
    std::vector<ClearedOrders> cleared = clearOrders();
    const auto putBack = [&]
    {
        isPutBack = _backup->putBack();
        _backup.reset();
        missionText = text;
        readBackNotes = notes;
        isScriptLost = wasScriptLost;
        // The files have the times they had: only another program's change is one.
        _stamps = stamps;

        for (ClearedOrders& each : cleared)
        {
            delete std::exchange(each.unit->brain, each.orders.release());
            _edits++;
        }
    };

    bool isWritten = false;

    try
    {
        // The rows are the save's too: they are kept once every file is written and is there to stay. Cut short between the
        // two, the save leaves its files with the rows before it, which the mission's text goes over as it opens.
        std::optional<DaoTransaction> rows;

        if (withMission)
        {
            rows.emplace(database);
        }

        isWritten = writeSave(path, withMission, save);

        if (isWritten && withMission)
        {
            map->keepOrders(save);
        }

        if (const std::optional<CString> list = isWritten ? _backup->settle() : std::nullopt; list.has_value())
        {
            reportOpenFailure(FILE_WRITE_FAILED, *list);
            isWritten = false;
        }

        if (isWritten && withMission)
        {
            rows->Commit();
        }
    }
    catch (...)
    {
        putBack();
        throw;
    }

    if (!isWritten)
    {
        putBack();
        return false;
    }

    _backup->drop();
    _backup.reset();

    // Nothing names those of the save before any more.
    if (withMission && save == MissionSave::Full)
    {
        map->finishedDropZones = {};
        deleteOwnFiles(name, map->ownFiles(name));
    }

    return true;
}

bool MapDocument::writeSave(const CString& path, bool withMission, MissionSave save)
{
    const CString name = mapNameOf(withoutExtension(path));

    if (!saveMap(path, withMission, save) || (withMission && !writeOwnScript(name)) ||
        (save == MissionSave::Full && !writeRest(path, withMission)))
    {
        return false;
    }

    if (!withMission)
    {
        return true;
    }

    // Last, once the mission that takes its place is whole.
    return deleteFiles(filesOfOtherKind(database, name, map->isMatchMap()));
}

bool MapDocument::writeOwnScript(const CString& name)
{
    // Read again, for a question may have waited: one that's gone unread since isn't one the mission hasn't.
    const std::expected<std::optional<std::vector<uint8_t>>, CString> script = ownScript();

    if (!script.has_value())
    {
        reportOpenFailure(FILE_READ_FAILED, script.error());
        return false;
    }

    if (!copyOwnScript(*script, name))
    {
        reportOpenFailure(FILE_WRITE_FAILED, ownScriptPath(name));
        return false;
    }

    return true;
}

bool MapDocument::writeRest(const CString& path, bool withMission)
{
    const CString base = withoutExtension(path);
    const CString name = mapNameOf(base);
    const CString elvName = base + ELV_EXTENSION;
    const CString preName = base + PRE_EXTENSION;
    const CString bdgName = base + BDG_EXTENSION;
    const CString gmmName = base + GMM_EXTENSION;
    const CString datName = base + DAT_EXTENSION;
    const CString tgaName = base + TGA_EXTENSION;
    const CString logisticName = base + LOGISTIC_TGA_EXTENSION;
    CFile bdgFile;

    if (!bdgFile.Open(bdgName, CFile::modeCreate | CFile::modeWrite))
    {
        reportOpenFailure(FILE_WRITE_FAILED, bdgName);
        return false;
    }

    {
        CArchive archive(&bdgFile, CArchive::store, ARCHIVE_BUFFER);

        if (!map->writeBuildings(archive, bdgFile))
        {
            return false;
        }

        archive.Close();
    }

    if (!updatePathMaps(elvName))
    {
        return false;
    }

    CFile datFile;

    if (!datFile.Open(datName, CFile::modeCreate | CFile::modeWrite))
    {
        reportOpenFailure(FILE_WRITE_FAILED, datName);
        return false;
    }

    CMemFile movement(MEMORY_FILE_GROWTH);
    map->scenarioMap->write(&movement);
    const std::vector<uint8_t> movementBytes = bytesOf(movement);
    datFile.Write(movementBytes.data(), static_cast<UINT>(movementBytes.size()));
    // Port: closed here, not at the end of the block, so the map's own Redux HD pictures (drawHdPictures, after the save)
    // can read it: the file is opened unshared.
    datFile.Close();

    CFile gmmFile;

    if (!gmmFile.Open(gmmName, CFile::modeCreate | CFile::modeWrite))
    {
        reportOpenFailure(FILE_WRITE_FAILED, gmmName);
        return false;
    }

    // Units go the ways they went in the original, on the ground it had.
    if (_routesAsOpened.has_value() && _routesAsOpened->Movement == movementBytes)
    {
        gmmFile.Write(_routesAsOpened->Routes.data(), static_cast<UINT>(_routesAsOpened->Routes.size()));
    }
    else
    {
        map->globalMap->write(&gmmFile);
    }

    // Port: closed here, as the ones below, for the last of it to be written, or the save to fail.
    gmmFile.Close();
    CFile preFile;

    if (!preFile.Open(preName, CFile::modeCreate | CFile::modeWrite))
    {
        reportOpenFailure(FILE_WRITE_FAILED, preName);
        return false;
    }

    useTiles(*map);
    map->writePreload(preFile);
    preFile.Close();
    map->writeTacticalImages(reinterpret_cast<const uint8_t*>(editorPalette->bitmapInfo->bmiColors), tgaName, nullptr,
                             logisticName);

    if (withMission)
    {
        const CString missionsFolder = dataPath + MISSIONS_FOLDER;
        const CString teditorFolder = dataPath + TEDITOR_FOLDER;

        MissionRecordSet missions(&database);
        missions.Open(dbOpenDynaset, nullptr, 0);
        CString filter;
        filter.Format("[MissionName] = '%s'", static_cast<const char*>(name));
        // Original behaviour: whether it was found isn't asked; a mission that isn't there takes the id of the
        // row the recordset is on.
        missions.FindFirst(filter);
        const auto missionId = static_cast<short>(missions.m_MissionID);

        // The original creates FitAbl.WriteFitAbl through COM from its registered class id ("GuidFromString
        // failed", "LoadFitAbl.dll failed" when it can't); the port's FitAbl is built in.
        FitAbl writer(database);
        const OwnProfiles own = unitProfilesOf(*map, name);
        writeOwnFiles(own.files);
        std::ranges::transform(map->unitsAsWritten, std::back_inserter(writer.ownProfiles),
                               [&own](const MoverObject* unit) { return own.of(unit); });
        writer.ownPilots = pilotFilesOf(*map);
        writer.ownBodies = bodiesOf(*map);

        tellWriter(writer, *map, ownScriptOf(name), namesUnitsKnow(*map));

        if (!writer.WriteMissionFITFile(missionsFolder, teditorFolder, FITABL_DATABASE, missionId) ||
            !writer.WriteMissionScript(missionsFolder, teditorFolder, FITABL_DATABASE, missionId))
        {
            return false;
        }

        return !hasOwnScripts(*map, name) || ownScriptsRun(name);
    }

    return true;
}

bool MapDocument::ownScriptsRun(const CString& name)
{
    // The files just written, as the game finds them.
    const std::optional<std::string> mistake =
        scriptMistakeOf(name, map->isMatchMap(), [](std::string_view) { return std::nullopt; }).mistake;

    if (mistake.has_value())
    {
        CString caption;
        caption.LoadString(IDS_MCEDITOR);
        showMessageBox(CString(mistake->c_str()) + SCRIPT_MISTAKE_HELP, caption, MB_OK);
    }

    return !mistake.has_value();
}

bool MapDocument::saveAll(const CString& path, bool withMission)
{
    const CString missionsFolder = dataPath + MISSIONS_FOLDER;
    CreateDirectoryA(missionsFolder, nullptr);
    CreateDirectoryA(missionsFolder + WARRIORS_FOLDER, nullptr);

    if (!saveWhole(path, withMission, MissionSave::Full))
    {
        return false;
    }

    areObjectsLost = false;
    // Drawn from the files written, some after this: not over those a save that failed put back.
    drawHdPictures(withoutExtension(path));

    // EB-138 fixed: the original empties the undo list and marks the document unmodified before it saves, so after a save
    // that was refused or failed, closing the editor lost the work without asking. Save Map Only keeps both, as it leaves
    // the mission's changes unsaved; the original's doesn't.
    // EB-165 fixed: the steps before a save can be undone after it. The original empties the list.
    if (withMission)
    {
        SetModifiedFlag(FALSE);
        forgetRecoveryCopies();
        map->takeOrdersScript(mapNameOf(withoutExtension(path)));
        // Once nothing waits for the answers.
        warnStuckMovers();
    }

    return true;
}

void MapDocument::warnStuckMovers()
{
    const std::vector<MCMapPiece> stuck = stuckUnits(*map, *map->scenarioMap);

    if (stuck.empty())
    {
        return;
    }

    CString message;

    if (stuck.size() == 1)
    {
        message.Format(IDS_THE_S_AT_LD, stuck.front().Name.c_str(), stuck.front().Col, stuck.front().Row);
    }
    else
    {
        std::string text = UNITS_CANNOT_MOVE;

        for (const MCMapPiece& mover : stuck | std::views::take(MOST_UNITS_NAMED))
        {
            text += std::format("\n{} at cell {}, {}", mover.Name, mover.Col, mover.Row);
        }

        if (stuck.size() > MOST_UNITS_NAMED)
        {
            text += std::format("\nand {} more. The Problems pane shows them all.", stuck.size() - MOST_UNITS_NAMED);
        }

        message = text.c_str();
    }

    AfxMessageBox(message, MB_OK, 0);
}

bool MapDocument::saveUnder(const CString& path)
{
    if (!saveAll(path, true))
    {
        return false;
    }

    // EB-140 fixed: the original names the document before it saves too, so after a save that was refused or failed the
    // next one went over the map of that name without asking.
    nameDocument(path);
    return true;
}

bool MapDocument::saveChecked(const AskPath& ask, bool asNew)
{
    if (!checkMission(CString()))
    {
        return false;
    }

    if (!asNew && !m_strPathName.IsEmpty())
    {
        return saveUnder(m_strPathName);
    }

    // Original behaviour: the mission of a map without a name is checked a second time.
    if (!asNew && !checkMission(CString()))
    {
        return false;
    }

    const std::optional<CString> path = ask();

    if (!path.has_value())
    {
        forgetOrdersToClear();
        return false;
    }

    return saveUnder(*path);
}

bool MapDocument::saveMapOnly(const AskPath& ask)
{
    const std::optional<CString> path = m_strPathName.IsEmpty() ? ask() : m_strPathName;

    if (!path.has_value())
    {
        return false;
    }

    if (!saveAll(*path, false))
    {
        CString message;
        message.LoadString(AFX_IDP_FAILED_TO_SAVE_DOC);
        CString caption;
        caption.LoadString(IDS_MCEDITOR);
        showMessageBox(message, caption, MB_OK);
        return false;
    }

    nameDocument(*path);
    return true;
}
