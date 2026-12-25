#include "stdafx.h"
#include "DreditorDoc.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorHdPictures.h"
#include "EditorPalette.h"
#include "FitAbl.h"
#include "MapProblems.h"
#include "MissionRecordSet.h"
#include "MissionRecovery.h"
#include "ObjectLibrary.h"
#include "SaveDialog.h"
#include "TileLibrary.h"
#include "ai/move.h"
#include "resource.h"

#include <direct.h>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// The document's saves (0x00448670, 0x0044a700-0x0044c990, 0x0044d110-0x0044d950): the save commands, the working
// files, the map's files, the pathfinding maps built from them and the mission's files.

namespace
{
    /// <summary>"Couldn't open the %s file."</summary>
    inline constexpr UINT FILE_OPEN_FAILED = 0xe006;
    /// <summary>Port-only: what's said of a file that didn't open or wasn't all written.</summary>
    const char* const FILE_WRITE_FAILED = "Couldn't write %s.";
    /// <summary>The caption of the editor's message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = 2;
    /// <summary>The working files without a document path, under the current folder.</summary>
    const char* const WORKING_FOLDER = "\\data\\terrain";
    const char* const WORKING_NAME = "\\Working";
    /// <summary>Added to the document's name for its working files.</summary>
    const char* const WORKING_SUFFIX = "~1";
    /// <summary>Port-only (Redux HD): what the recovery copy of a mission never saved is called.</summary>
    const char* const UNTITLED_MISSION = "Untitled";
    /// <summary>The map files' extensions.</summary>
    const char* const ELV_EXTENSION = ".elv";
    const char* const OBJ_EXTENSION = ".obj";
    const char* const FIT_EXTENSION = ".fit";
    const char* const GMM_EXTENSION = ".gmm";
    const char* const DAT_EXTENSION = ".dat";
    const char* const PRE_EXTENSION = ".pre";
    const char* const BDG_EXTENSION = ".bdg";
    const char* const TGA_EXTENSION = ".tga";
    const char* const LOGISTIC_TGA_EXTENSION = ".log.tga";

    /// <summary>Port-only (Redux HD): one of the map's files, by its extension, and how a save writes it.</summary>
    struct MapFile
    {
        const char* extension;
        EditorFileWrite how;
    };

    /// <summary>
    /// Port-only (Redux HD): the map's files every save writes (saveMap), and those a full save adds (saveAll). Its Redux
    /// HD pictures' suffixes' literals end in a null.
    /// </summary>
    const MapFile SAVED_MAP_FILES[] = {{ELV_EXTENSION, EditorFileWrite::Shared},
                                       {OBJ_EXTENSION, EditorFileWrite::Alone},
                                       {FIT_EXTENSION, EditorFileWrite::Alone}};
    const MapFile FULL_SAVE_MAP_FILES[] = {{BDG_EXTENSION, EditorFileWrite::Alone},
                                           {DAT_EXTENSION, EditorFileWrite::Alone},
                                           {GMM_EXTENSION, EditorFileWrite::Alone},
                                           {PRE_EXTENSION, EditorFileWrite::Alone},
                                           {TGA_EXTENSION, EditorFileWrite::Alone},
                                           {LOGISTIC_TGA_EXTENSION, EditorFileWrite::Alone},
                                           {MCMapPictures::BriefingMapSuffix.data(), EditorFileWrite::Shared},
                                           {MCMapPictures::MinimapSuffix.data(), EditorFileWrite::Shared}};

    /// <summary>The folders under the game folder the mission's files go to, and FitAbl's database.</summary>
    const char* const MISSIONS_FOLDER = "Data\\Missions";
    const char* const TEDITOR_FOLDER = "Teditor";
    const char* const WARRIORS_FOLDER = "\\WARRIORS";
    const char* const FITABL_DATABASE = "FitAbl.mdb";
    /// <summary>The size of the buffer an exception's message is read into.</summary>
    inline constexpr UINT ERROR_TEXT_SIZE = 0x100;
    /// <summary>A path's extension with its dot, as the save drops it.</summary>
    inline constexpr int EXTENSION_LENGTH = 4;
    /// <summary>The tile set string offset of the GTiles set.</summary>
    inline constexpr int32_t GTILES_OFFSET = 0x32;
    /// <summary>The files the save writes: made, written only, other writers kept out.</summary>
    inline constexpr UINT SAVE_OPEN_FLAGS = CFile::modeCreate | CFile::shareDenyWrite | CFile::modeWrite;
    inline constexpr UINT PATH_MAP_OPEN_FLAGS = CFile::modeCreate | CFile::modeWrite;
    /// <summary>The archive buffer the save uses.</summary>
    inline constexpr int ARCHIVE_BUFFER = 0x1000;
    /// <summary>Port-only (Redux HD): how much a map file kept in memory grows by.</summary>
    inline constexpr UINT MEMORY_FILE_GROWTH = 0x40000;
    /// <summary>Port-only (Redux HD): the editor's tile table under Teditor, and what the status bar and a message
    /// say of a saved map's Redux HD pictures.</summary>
    const char* const TILES_TABLE = "\\Tiles.csv";
    const char* const HD_PICTURES_DRAWING = "Drawing the Redux HD briefing map and minimap...";
    const char* const HD_PICTURES_FAILED = "The Redux HD briefing map and minimap of %s weren't drawn: %s";
    const char* const HD_MARKS_LEFT_OUT = "The Redux HD briefing map of %s was saved without these marks. Marks that "
                                          "overlap or pass the map's edge can't "
                                          "be drawn.\n%s";

    /// <summary>Shows <paramref name="text"/> in the status bar.</summary>
    void showStatus(const char* text)
    {
        if (CFrameWnd* frame = dynamic_cast<CFrameWnd*>(AfxGetMainWnd()); frame != nullptr)
        {
            frame->SetMessageText(text);
        }
    }

    /// <summary>Shows what the status bar says when nothing goes on.</summary>
    void showIdleStatus()
    {
        if (CFrameWnd* frame = dynamic_cast<CFrameWnd*>(AfxGetMainWnd()); frame != nullptr)
        {
            frame->SetMessageText(AFX_IDS_IDLEMESSAGE);
        }
    }

    /// <summary><paramref name="path"/> without a 3-letter extension.</summary>
    CString withoutExtension(const CString& path)
    {
        const int length = path.GetLength();
        return length >= EXTENSION_LENGTH && path[length - EXTENSION_LENGTH] == '.'
                   ? path.Left(length - EXTENSION_LENGTH)
                   : path;
    }

    /// <summary>The map's name: <paramref name="base"/> (its path without an extension) without its folder.</summary>
    CString mapNameOf(const CString& base)
    {
        return base.Right(base.GetLength() - base.ReverseFind('\\') - 1);
    }

    /// <summary>What <paramref name="file"/> holds.</summary>
    std::vector<uint8_t> bytesOf(CMemFile& file)
    {
        std::vector<uint8_t> bytes(static_cast<size_t>(file.GetLength()));
        file.SeekToBegin();
        bytes.resize(file.Read(bytes.data(), static_cast<UINT>(bytes.size())));
        return bytes;
    }

    /// <summary>What <paramref name="write"/>, one of the map's writers, puts in its file.</summary>
    template <typename Write> std::vector<uint8_t> bytesWritten(const Write& write)
    {
        CMemFile file(MEMORY_FILE_GROWTH);
        // With no buffer of its own the archive would write straight into the file's memory, and go on at its end after
        // the writer has moved back to the file's table.
        std::vector<uint8_t> buffer(ARCHIVE_BUFFER);
        CArchive archive(&file, CArchive::store, ARCHIVE_BUFFER, buffer.data());
        write(archive, file);
        archive.Close();
        return bytesOf(file);
    }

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
}

CString DreditorDoc::workingPath()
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
        // Original behaviour: the name is compared with a one-character string of 0xfe, never it, so "~1" is always
        // added.
        workingName += WORKING_SUFFIX;
    }

    return workingName;
}

bool DreditorDoc::canWriteSave(const CString& path, bool withMission, MissionSave save)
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

    if (withMission)
    {
        const CString name = mapNameOf(base);
        const std::vector<EditorSaveFile> missionFiles = map->missionFiles(database, name, save);
        files.insert(files.end(), missionFiles.begin(), missionFiles.end());

        // The mission's FIT and script, FitAbl's files.
        if (save == MissionSave::Full)
        {
            for (const char* suffix : EDITOR_MISSION_FILE_SUFFIXES)
            {
                files.push_back({dataPath + MISSIONS_FOLDER + "\\" + name + suffix, EditorFileWrite::Alone});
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

bool DreditorDoc::saveMap(const CString& path, bool withMission, MissionSave save)
{
    const CString base = withoutExtension(path);
    CString name = mapNameOf(base);

    if ((withMission && !checkMission(name)) || !writeMap(base))
    {
        return false;
    }

    return !withMission || writeMission(database, name, save);
}

bool DreditorDoc::writeMission(DaoDatabase& rows, CString& name, MissionSave save)
{
    // Port: the mission's rows in one transaction (DaoTransaction).
    DaoTransaction transaction(rows);

    if (!map->saveMission(rows, name, save))
    {
        return false;
    }

    transaction.Commit();
    map->keepOrders(save);
    return true;
}

bool DreditorDoc::writeMap(const CString& base)
{
    CreateDirectoryA(base.Left(base.ReverseFind('\\')), nullptr);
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
    FILE* fit = nullptr;
    fopen_s(&fit, fitName, "w+");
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
    const bool printed = fit != nullptr && fprintf(fit, templateText, blocks, lowest + 1, highest + 1, tileSet) >= 0;

    // Port: a file that didn't open (read-only) or isn't all written (a full disk) fails the save, as the two above do.
    if (fit == nullptr || fclose(fit) != 0 || !printed)
    {
        reportOpenFailure(FILE_WRITE_FAILED, fitName);
        return false;
    }

    return true;
}

std::expected<MCMapPictures::MCMapData, std::string> DreditorDoc::mapNow()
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

void MovementMapDeleter::operator()(ScenarioMap* movement) const
{
    movement->destroy();
    delete movement;
}

MapState DreditorDoc::mapState() const
{
    return {.map = map, .changes = _edits, .action = undoActions.current};
}

const ScenarioMap* DreditorDoc::movementNow()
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

MapProblems DreditorDoc::findProblems()
{
    if (map == nullptr)
    {
        return {};
    }

    const ScenarioMap* movement = movementNow();
    MCMapFacts facts = mapFactsOf(*map, movement);
    facts.MovementMissing = movement == nullptr;
    const bool hasMission = MCHasMission(facts);
    return {.list = MCProblemsToShow(MCMapProblemsOf(facts), hasMission), .hasMission = hasMission};
}

bool DreditorDoc::checkMission(const CString& name)
{
    const bool passed = map->checkMission(database, name);
    // An answer to it may have cleared a unit's orders, also where the save then stops.
    _edits++;
    return passed;
}

CString DreditorDoc::tileTablePath() const
{
    return dataPath + TEDITOR_FOLDER + TILES_TABLE;
}

void DreditorDoc::updatePathMaps(const CString& elvName)
{
    ScenarioMap*& scenarioMap = map->scenarioMap;
    GlobalMap*& globalMap = map->globalMap;
    auto built = std::make_unique<ScenarioMap>();
    built->buildFromTerrain(elvName, map, dataPath, tileSetStringOffset == GTILES_OFFSET);

    if (scenarioMap != nullptr && globalMap != nullptr && globalMap->areas != nullptr && built->isSameAs(*scenarioMap))
    {
        built->destroy();
        return;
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
}

void DreditorDoc::buildPathMaps()
{
    const CString working = workingPath();
    saveMap(working, false, MissionSave::Full);
    const CString base = withoutExtension(working);
    const CString elvName = base + ELV_EXTENSION;
    const CString gmmName = base + GMM_EXTENSION;
    const CString datName = base + DAT_EXTENSION;

    updatePathMaps(elvName);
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

bool DreditorDoc::changedSinceRecoveryCopy() const
{
    return map != nullptr && _changes != 0 && (_changes != _changesInCopy || undoActions.current != _actionInCopy);
}

bool DreditorDoc::keepRecoveryCopy()
{
    RecoveryCopy copy;
    copy.slot = NextRecoverySlot();
    copy.name = m_strPathName.IsEmpty() ? CString(UNTITLED_MISSION) : mapNameOf(withoutExtension(m_strPathName));
    copy.path = m_strPathName;
    copy.multiplayer = map->isMatchMap();
    const QuietSave quiet;
    RecoveryFolder folder(copy.slot);

    try
    {
        if (!folder.prepare())
        {
            return false;
        }

        // The mission as it is, without a full save's checks: one half made is what a crash would lose.
        DaoDatabase rows;
        rows.Open(EditorDataPath() + "\\" + TEDITOR_FOLDER + "\\" + FITABL_DATABASE);

        if (!writeMap(EditorDataPath() + "\\Data\\Terrain\\" + copy.name) ||
            !writeMission(rows, copy.name, MissionSave::Quick) || !folder.complete(copy))
        {
            return false;
        }
    }
    catch (CException* exception)
    {
        // Said in the status bar by the main window, which tries again.
        exception->Delete();
        return false;
    }

    _changesInCopy = _changes;
    _actionInCopy = undoActions.current;
    _copyKept = true;
    return true;
}

bool DreditorDoc::offerRecoveryCopy()
{
    std::vector<int32_t> notOpened;

    for (const RecoveryCopy& copy : RecoveryCopies())
    {
        CString question;
        question.Format(IDS_RECOVERY_OFFER, static_cast<LPCTSTR>(copy.name), static_cast<LPCTSTR>(RecoveryTime(copy)));

        if (AfxMessageBox(question, MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            if (notOpened.empty())
            {
                ForgetRecoveryCopies();
            }

            return false;
        }

        if (openRecoveryCopy(copy))
        {
            // The next copy goes in the place of the one that didn't open, not over this one.
            std::ranges::for_each(notOpened, ForgetRecoveryCopy);
            return true;
        }

        // The copy stays until another mission opens: what kept it from opening may be gone at the next start. The one
        // before it is offered now.
        notOpened.push_back(copy.slot);
        CString message;
        message.Format(IDS_RECOVERY_NOT_OPENED, static_cast<LPCTSTR>(copy.name));
        AfxMessageBox(message, MB_OK | MB_ICONEXCLAMATION);
    }

    return false;
}

bool DreditorDoc::openRecoveryCopy(const RecoveryCopy& copy)
{
    const CWaitCursor wait;

    {
        const RecoveryFolder folder(copy.slot);

        try
        {
            DaoDatabase rows;
            rows.Open(EditorDataPath() + "\\" + TEDITOR_FOLDER + "\\" + FITABL_DATABASE);

            if (!openMap(EditorDataPath() + "\\Data\\Terrain\\" + copy.name + FIT_EXTENSION, copy.multiplayer) ||
                !map->loadMission(rows, copy.name))
            {
                return false;
            }
        }
        catch (CException* exception)
        {
            // Said by the caller, as a copy that didn't open.
            exception->Delete();
            return false;
        }
    }

    // Under the name it was open by, with its changes not saved yet.
    if (copy.path.IsEmpty())
    {
        CString title;
        title.LoadString(AFX_IDS_UNTITLED);
        SetTitle(title);
    }
    else
    {
        SetTitle(copy.name);

        // A copy of a game folder has its recovery copies too, whose missions are the first folder's: a save asks where.
        if (const CString game = EditorDataPath() + "\\"; copy.path.Left(game.GetLength()).CompareNoCase(game) == 0)
        {
            nameDocument(copy.path);
        }
    }

    SetModifiedFlag(TRUE);
    _copyKept = true;
    return true;
}

void DreditorDoc::SetModifiedFlag(BOOL bModified)
{
    CDocument::SetModifiedFlag(bModified);
    _edits++;
    _changes = bModified != FALSE ? _changes + 1 : 0;

    // The count starts again, so the last copy's says nothing of it.
    if (bModified == FALSE)
    {
        _changesInCopy = 0;
        _actionInCopy = -1;
    }
}

bool DreditorDoc::saveAll(const CString& path, bool withMission)
{
    // Original behaviour (EB-113): the wait cursor is ended only when the save succeeds.
    BeginWaitCursor();
    // The save before's pictures may still be drawing: nothing says "Saved" once a later one is refused.
    _savedText.Empty();
    const CString missionsFolder = dataPath + MISSIONS_FOLDER;
    const CString teditorFolder = dataPath + TEDITOR_FOLDER;
    CreateDirectoryA(missionsFolder, nullptr);
    CreateDirectoryA(missionsFolder + WARRIORS_FOLDER, nullptr);

    try
    {
        // Port-only (Redux HD): a file it couldn't write stops the save before the first is written, not halfway.
        if (!canWriteSave(path, withMission, MissionSave::Full) || !saveMap(path, withMission, MissionSave::Full))
        {
            return false;
        }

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

        updatePathMaps(elvName);
        CFile datFile;

        if (!datFile.Open(datName, CFile::modeCreate | CFile::modeWrite))
        {
            reportOpenFailure(FILE_WRITE_FAILED, datName);
            return false;
        }

        map->scenarioMap->write(&datFile);
        // Port: closed here, not at the end of the block, so the map's own Redux HD pictures (drawHdPictures, below)
        // can read it: the file is opened unshared.
        datFile.Close();

        CFile gmmFile;

        if (!gmmFile.Open(gmmName, CFile::modeCreate | CFile::modeWrite))
        {
            reportOpenFailure(FILE_WRITE_FAILED, gmmName);
            return false;
        }

        map->globalMap->write(&gmmFile);
        CFile preFile;

        if (!preFile.Open(preName, CFile::modeCreate | CFile::modeWrite))
        {
            reportOpenFailure(FILE_WRITE_FAILED, preName);
            return false;
        }

        map->writePreload(preFile);
        map->writeTacticalImages(reinterpret_cast<const uint8_t*>(editorPalette->bitmapInfo->bmiColors), tgaName,
                                 nullptr, logisticName);
        drawHdPictures(base);

        if (withMission)
        {
            warnStuckMovers();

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
            FitAbl writer;

            if (!writer.WriteMissionFITFile(missionsFolder, teditorFolder, FITABL_DATABASE, missionId) ||
                !writer.WriteMissionScript(missionsFolder, teditorFolder, FITABL_DATABASE, missionId))
            {
                return false;
            }
        }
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
        return false;
    }

    // EB-138 fixed: the original empties the undo list and marks the document unmodified before it saves, so after a save
    // that was refused or failed, closing the editor lost the work without asking. Save Map Only keeps both, as it leaves
    // the mission's changes unsaved; the original's doesn't.
    // EB-165 fixed: the steps before a save can be undone after it. The original empties the list.
    if (withMission)
    {
        SetModifiedFlag(FALSE);
        ForgetRecoveryCopies();
    }

    // Port-only (Redux HD): said in the status bar, where the original's message box had to be answered after every save.
    _savedText.Format(IDS_MISSION_SUCCESSFULLY_SAVED, static_cast<LPCTSTR>(mapNameOf(withoutExtension(path))));
    showStatus(_ownPictures.isBusy() ? _savedText + " " + HD_PICTURES_DRAWING : _savedText);
    EndWaitCursor();
    return true;
}

void DreditorDoc::drawHdPictures(const CString& base)
{
    // Port-only (Redux HD): drawn from the files just written; a map they can't be drawn for still saves.
    _ownPictures.draw(base, objectTypesPath, tileTablePath(), tileSetStringOffset == GTILES_OFFSET, map->briefingMarks);
}

void DreditorDoc::writeHdPictures()
{
    if (!_ownPictures.isBusy())
    {
        return;
    }

    _ownPictures.writeDrawn();

    if (_ownPictures.isBusy())
    {
        return;
    }

    if (_savedText.IsEmpty())
    {
        showIdleStatus();
    }
    else
    {
        showStatus(_savedText);
    }
}

void DreditorDoc::finishHdPictures()
{
    if (!_ownPictures.isBusy())
    {
        return;
    }

    const CWaitCursor wait;
    showStatus(HD_PICTURES_DRAWING);
    _ownPictures.finish();
    showIdleStatus();
}

void DreditorDoc::OnCloseDocument()
{
    finishHdPictures();
    tellHdPictures();
    CDocument::OnCloseDocument();
}

void DreditorDoc::tellHdPictures()
{
    for (const OwnPictures::News& news : _ownPictures.takeNews())
    {
        const CString name = mapNameOf(news.base.c_str());
        CString message;

        if (!news.failure.empty())
        {
            message.Format(HD_PICTURES_FAILED, static_cast<LPCTSTR>(name), news.failure.c_str());
        }
        else
        {
            CString marks;

            for (const std::string& mark : news.leftOut)
            {
                marks += "\n";
                marks += mark.c_str();
            }

            message.Format(HD_MARKS_LEFT_OUT, static_cast<LPCTSTR>(name), static_cast<LPCTSTR>(marks));
        }

        AfxMessageBox(message, MB_OK | MB_ICONWARNING, 0);
    }
}

void DreditorDoc::warnStuckMovers()
{
    for (const MCMapPiece& mover : stuckUnits(*map, *map->scenarioMap))
    {
        int32_t x = 0;
        int32_t y = 0;
        map->cellToWorld(mover.Col, mover.Row, &x, &y);
        CString message;
        message.Format(IDS_THE_S_AT_LD, mover.Name.c_str(), static_cast<long>(x), static_cast<long>(y));
        AfxMessageBox(message, MB_OK, 0);
    }
}

void DreditorDoc::nameDocument(const CString& path)
{
    SetPathName(path, FALSE);

    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
    {
        AfxGetApp()->AddToRecentFileList(path);
    }
}

BOOL DreditorDoc::OnSaveDocument(LPCTSTR lpszPathName)
{
    const CString path = lpszPathName;

    if (!saveAll(path, true))
    {
        return FALSE;
    }

    // EB-140 fixed: the original names the document before it saves too, so after a save that was refused or failed the
    // next one went over the map of that name without asking.
    nameDocument(path);
    return TRUE;
}

BOOL DreditorDoc::DoSave(LPCTSTR lpszPathName, BOOL bReplace)
{
    CString newName = lpszPathName;

    if (newName.IsEmpty())
    {
        // MFC's DoSave proposes a name from the title; the editor's dialog doesn't take it.
        CDocTemplate* docTemplate = GetDocTemplate();
        newName = m_strPathName;

        if (bReplace && newName.IsEmpty())
        {
            newName = m_strTitle;

            if (const int bad = newName.FindOneOf(" #%;/\\"); bad != -1)
            {
                newName.ReleaseBuffer(bad);
            }

            CString extension;

            if (docTemplate->GetDocString(extension, CDocTemplate::filterExt) && !extension.IsEmpty())
            {
                newName += extension;
            }
        }

        SaveDialog dialog(&database, true);

        if (dialog.DoModal() != IDOK)
        {
            return FALSE;
        }

        newName = dialog.mapPath;
    }

    CWaitCursor wait;
    const bool isNewFile = GetFileAttributesA(newName) == INVALID_FILE_ATTRIBUTES;

    if (!OnSaveDocument(newName))
    {
        if (lpszPathName == nullptr && isNewFile)
        {
            // MFC's DoSave: a new file that failed to save is deleted. EB-140 fixed: the original deletes the map it was
            // told to save over too, even when the mission was refused before anything was written.
            try
            {
                CFile::Remove(newName);
            }
            catch (CException* exception)
            {
                exception->Delete();
            }
        }

        return FALSE;
    }

    if (bReplace)
    {
        nameDocument(newName);
    }

    return TRUE;
}

void DreditorDoc::OnQuickSave()
{
    CString path = m_strPathName;

    if (path.IsEmpty())
    {
        SaveDialog dialog(&database, true);

        if (dialog.DoModal() == IDCANCEL)
        {
            return;
        }

        path = dialog.mapPath;
    }

    // Port-only (Redux HD): a Quick Save, which writes no mission FIT; a match map's save keeps the needs its last full
    // save wrote, so its match plays the mission saved, not looking there for units it hasn't (MultiMap::writeSave).
    // Checked first as a full save is, which also makes a new map's folders.
    if (canWriteSave(path, true, MissionSave::Quick) && saveMap(path, true, MissionSave::Quick))
    {
        nameDocument(path);
        // EB-138 fixed: the original does this after a refused or failed save too (saveAll).
        SetModifiedFlag(FALSE);
        ForgetRecoveryCopies();
    }
}

bool DreditorDoc::saveChecked()
{
    if (!checkMission(CString()))
    {
        return false;
    }

    if (!m_strPathName.IsEmpty())
    {
        return OnSaveDocument(m_strPathName) != FALSE;
    }

    // Original behaviour: the mission is checked a second time.
    if (!checkMission(CString()))
    {
        return false;
    }

    SaveDialog dialog(&database, true);

    if (dialog.DoModal() != IDOK)
    {
        return false;
    }

    return OnSaveDocument(dialog.mapPath) != FALSE;
}

void DreditorDoc::OnFileSave()
{
    saveChecked();
}

void DreditorDoc::OnFileSaveAs()
{
    if (!checkMission(CString()))
    {
        return;
    }

    SaveDialog dialog(&database, true);

    if (dialog.DoModal() == IDOK)
    {
        OnSaveDocument(dialog.mapPath);
    }
}

void DreditorDoc::OnFileSaveMapOnly()
{
    CString path = m_strPathName;

    if (path.IsEmpty())
    {
        SaveDialog dialog(&database, true);

        if (dialog.DoModal() != IDOK)
        {
            return;
        }

        path = dialog.mapPath;
    }

    if (saveAll(path, false))
    {
        nameDocument(path);
    }
    else
    {
        CString message;
        message.LoadString(AFX_IDP_FAILED_TO_SAVE_DOC);
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        showMessageBox(message, caption, MB_OK);
    }
}
