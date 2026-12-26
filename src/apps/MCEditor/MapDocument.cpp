#include "stdafx.h"
#include "MapDocument.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorMessage.h"
#include "EditorPalette.h"
#include "EditorPath.h"
#include "EditorUtil.h"
#include "GameFiles.h"
#include "MapDocumentFiles.h"
#include "MissionRecordSet.h"
#include "MissionRecovery.h"
#include "MultiMap.h"
#include "ObjectLibrary.h"
#include "OverlayTools.h"
#include "OwnScript.h"
#include "TileLibrary.h"
#include "VertexTool.h"
#include "ai/move.h"
#include "lib/ffile.h"
#include "lib/MCLz.h"
#include "resource.h"
#include "vfx/alphapalette.h"

#ifndef MC_EDITOR_PORTABLE
#include <direct.h>
#endif
#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
#include <sstream>
#include <utility>

// A map or mission opened or made, and the libraries, the palette and the database it needs (0x004476b0-0x0044d3d0):
// what of the document needs no window. DreditorDoc.cpp has the rest.

/// <summary>The editor's tile library (a static of DreditorDoc.cpp in the original; its name wasn't kept).</summary>
TileLibrary tileLibraryInstance;
/// <summary>The editor's object library (a static of DreditorDoc.cpp in the original; its name wasn't kept).</summary>
ObjectLibrary objectLibraryInstance;
/// <summary>The editor's palette (a static of DreditorDoc.cpp in the original; its name wasn't kept).</summary>
EditorPalette editorPaletteInstance;

namespace
{
    /// <summary>A word of System.cfg read by <see cref="MapDocument::readConfigPath"/>, and the line after the key.</summary>
    inline constexpr int32_t CONFIG_LINE_SIZE = 0x100;
    /// <summary>The bytes before the colours in a .pal file (two words).</summary>
    inline constexpr size_t PALETTE_HEADER_SIZE = 4;
    /// <summary>The colours of a .pal file: 256 RGB triples, 6 bits per component.</summary>
    inline constexpr UINT PALETTE_DATA_SIZE = 0x300;

    /// <summary>The first word of a packet file (.elv, .obj).</summary>
    inline constexpr uint32_t PACKET_FILE_MAGIC = 0xfeedface;
    /// <summary>The archive buffer the map files are read through.</summary>
    inline constexpr UINT MAP_ARCHIVE_BUFFER = 0x1000;
    /// <summary>Port-only (Redux HD): what a map maker is told of objects that a save stopped part way left out.</summary>
    inline constexpr const char* OBJECTS_CUT_SHORT =
        "%s is cut short, as its save was stopped. The map is open with the "
        "objects that are in it: the others are missing.";
    /// <summary>Port-only (Redux HD): what a map maker is told of the objects the editor doesn't know.</summary>
    inline constexpr const char* HIDDEN_OBJECTS = "The editor doesn't know %d of this map's objects, so they aren't "
                                                  "shown. They stay in the map when you save it.";
    /// <summary>Port-only (Redux HD): and of its mission's units (EB-169).</summary>
    inline constexpr const char* UNLISTED_UNITS = "The editor doesn't know %d of this mission's units, so they aren't "
                                                  "shown. If you save the mission, they are removed from it.";
    /// <summary>Port-only (Redux HD): and of a mission read from a finished map's files that a save changes.</summary>
    inline constexpr const char* READ_BACK_NOTES =
        "This mission comes from the finished map's own files. Not everything in "
        "them can be edited here, so a save changes some of it.\n\nThe "
        "Problems pane says what.";
    /// <summary>Port-only (Redux HD): and of units whose orders only the mission's text has.</summary>
    inline constexpr const char* UNREAD_ORDERS =
        "%d of this mission's units have orders that only its text file has, and "
        "it is missing or has mistakes. If you save the mission, they attack "
        "from where they stand instead.";
    /// <summary>The size of one tile's record in a .elv file.</summary>
    inline constexpr uint32_t ELV_RECORD_SIZE = 8;
    /// <summary>The size of one object record in a .obj file.</summary>
    inline constexpr uint32_t OBJ_RECORD_SIZE = 11;
    /// <summary>
    /// "Couldn't open the %s file." (0xe006; the resource extractor named it after MFC's id of the same value).
    /// </summary>
    inline constexpr UINT IDS_COULDNT_OPEN_FILE = AFX_IDS_APP_ID;
    /// <summary>The mission database, under the data path.</summary>
    inline constexpr char MISSION_DATABASE[] = "Teditor\\FitAbl.mdb";

    /// <summary>A new map's side in terrain blocks: this plus 3 for each step of its size.</summary>
    inline constexpr int32_t NEW_MAP_MIN_BLOCKS = 6;
    inline constexpr int32_t NEW_MAP_BLOCK_STEP = 3;
    /// <summary>The water coverage up to which a new map's ground starts raised.</summary>
    inline constexpr int32_t NEW_MAP_LOW_WATER = 60;
    /// <summary>The elevation a new map's ground starts at when it has little water, and when it has much.</summary>
    inline constexpr int32_t NEW_MAP_DRY_ELEVATION = 4;
    inline constexpr int32_t NEW_MAP_WET_ELEVATION = 0;
    /// <summary>The elevation generateMap gives its land patches on a map that starts under water.</summary>
    inline constexpr int32_t GENERATED_LAND_ELEVATION = 3;
    /// <summary>The coverages are percentages.</summary>
    inline constexpr int32_t PERCENT = 100;
    /// <summary>The longest side of a generated water or land patch's rectangle, in vertices.</summary>
    inline constexpr int32_t PATCH_MAX_SIDE = 20;
    /// <summary>How far a patch's top, bottom and sides may reach past its rectangle, plus one.</summary>
    inline constexpr int32_t PATCH_TOP_RAGGEDNESS = 3;
    inline constexpr int32_t PATCH_BOTTOM_RAGGEDNESS = 4;
    inline constexpr int32_t PATCH_SIDE_RAGGEDNESS = 3;
    /// <summary>The steps of generateMap's hills (0x004faed4 for the tool's own step).</summary>
    inline constexpr int32_t RAISE_STEP = 1;
    inline constexpr int32_t LOWER_STEP = -1;

    /// <summary>Opens a packet file in a load archive positioned at its first packet.</summary>
    /// <returns>The offset of the first packet.</returns>
    int32_t openPacketArchive(CFile& file, CArchive& archive, const CString& name)
    {
        int32_t magic = 0;
        archive >> magic;

        if (static_cast<uint32_t>(magic) != PACKET_FILE_MAGIC)
        {
            // Original behaviour: the warning is all; the file is read anyway.
            CString format;
            format.LoadString(IDS_THE_S_FILE_HAS);
            CString message;
            message.Format(format, static_cast<const char*>(name));
            AfxMessageBox(message);
        }

        int32_t first = 0;
        archive >> first;
        archive.Flush();
        file.Seek(first, CFile::begin);
        return first;
    }

    /// <summary>
    /// Port-only (Redux HD): what the map's file <paramref name="path"/> holds: the loose file's, or else, for one in the
    /// game folder of <paramref name="files"/>, the archived one's.
    /// </summary>
    std::optional<std::vector<uint8_t>> mapFile(const GameFiles& files, const CString& path)
    {
        // A recovery copy's folder is another than the game's.
        std::ifstream loose(filePath(path), std::ios::binary);

        if (loose.is_open())
        {
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(loose), std::istreambuf_iterator<char>());
        }

        const CString& folder = files.folder();
        return path.Left(folder.GetLength()).CompareNoCase(folder) == 0
                   ? files.read(static_cast<LPCTSTR>(path.Mid(folder.GetLength())))
                   : std::nullopt;
    }

    /// <summary>A vertex of <paramref name="map"/> at random, by its number, row by row.</summary>
    /// <remarks>
    /// Port-only (Redux HD): the original takes one number of rand's, which has no more than 0x8000, for the vertices of a
    /// map of 240 tiles too: no water and no hills began in its last 103 rows. A smaller map hasn't more, so the same numbers
    /// still make the same one.
    /// </remarks>
    int32_t randomVertex(const EditorMap& map)
    {
        const int32_t vertices = (map.maxCol + 1) * (map.maxRow + 1);
        const int32_t number = nextRandom();
        return (vertices > RANDOM_NUMBERS ? number * RANDOM_NUMBERS + nextRandom() : number) % vertices;
    }

    /// <summary>
    /// Whether the save of a map's objects <paramref name="file"/> came to its end: it writes where each block's records
    /// begin once they're all there. The first are at <paramref name="first"/>, after that table.
    /// </summary>
    /// <remarks>The game's own files have how a packet is stored in an entry's top bits: a block without objects as none.</remarks>
    bool isWholeObjectFile(std::span<const uint8_t> file, int32_t first)
    {
        constexpr size_t TABLE_START = 8;
        constexpr uint32_t OFFSET_MASK = 0x1fffffff;
        const auto isRecordsStart = [&](size_t at)
        { return at >= static_cast<size_t>(first) && (at - first) % OBJ_RECORD_SIZE == 0; };
        size_t last = first;

        for (size_t entry = TABLE_START; entry + sizeof(uint32_t) <= static_cast<size_t>(first);
             entry += sizeof(uint32_t))
        {
            uint32_t at = 0;
            std::memcpy(&at, file.data() + entry, sizeof(at));
            at &= OFFSET_MASK;

            if (!isRecordsStart(at) || at < last)
            {
                return false;
            }

            last = at;
        }

        return file.size() >= last && isRecordsStart(file.size());
    }

    /// <summary>Shows "Couldn't open the <paramref name="name"/> file." in a plain message box.</summary>
    void reportOpenFailure(const CString& name)
    {
        CString format;
        format.LoadString(IDS_COULDNT_OPEN_FILE);
        CString message;
        message.Format(format, static_cast<const char*>(name));
        CString title;
        title.LoadString(IDS_MCEDITOR);
        showMessageBox(message, title, MB_OK);
    }
}

MapDocument::MapDocument()
{
    dataPath = EditorDataPath();

    if (dataPath.IsEmpty() || dataPath[dataPath.GetLength() - 1] != '\\')
    {
        dataPath += '\\';
    }
}

MapDocument::~MapDocument()
{
    if (_copyKept)
    {
        ForgetRecoveryCopies();
    }

    // Made from the map, before it goes.
    _movement.reset();
    delete map;
    delete[] templateText;
}

void MapDocument::letGoOfMap()
{
    // The next map may lie where this one did.
    _edits++;
    _movement.reset();
}

void MapDocument::forgetRecoveryCopies()
{
}

void MapDocument::showEditor([[maybe_unused]] bool multiplayer)
{
}

void MapDocument::drawHdPictures([[maybe_unused]] const CString& base)
{
}

void MapDocument::nameDocument(const CString& path)
{
    const bool isNamed = missionName().CompareNoCase(mapNameOf(withoutExtension(path))) == 0;
    SetPathName(path, FALSE);

    // A save under the name it has notes what it wrote itself (saveMap): another program may have changed the rest.
    if (!isNamed)
    {
        noteFiles();
    }

    // Once a save has written its script, it's the file's from here on: one deleted later isn't brought back.
    if (_scriptAsOpened.has_value() && FileBytes(ownScriptPath(missionName())) == _scriptAsOpened)
    {
        _scriptAsOpened.reset();
    }
}

void MapDocument::SetModifiedFlag(BOOL bModified)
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

std::unique_ptr<MissionRecordSet> MapDocument::openMissions()
{
    const CString databasePath = dataPath + MISSION_DATABASE;
    _chdir(dataPath);
    putBackAllCutShort();

    try
    {
        if (!database.IsOpen())
        {
            database.Open(databasePath, FALSE, FALSE, "");
        }

        auto missions = std::make_unique<MissionRecordSet>(&database);
        missions->Open(dbOpenDynaset, nullptr, 0);
        return missions;
    }
    catch (DaoException* e)
    {
        CString format;
        format.LoadString(IDS_COULDNT_OPEN_THE_DATABASE);
        CString message;
        message.Format(format, static_cast<const char*>(e->m_strDescription));
        CString title;
        title.LoadString(IDS_MCEDITOR);
        showMessageBox(message, title, MB_OK);
        e->Delete();
        return nullptr;
    }
}

std::optional<bool> MapDocument::makeMap(bool multiplayer, const NewMapSettings& settings)
{
    defaultElevation = settings.water <= NEW_MAP_LOW_WATER ? NEW_MAP_DRY_ELEVATION : NEW_MAP_WET_ELEVATION;
    defaultTexture = settings.texture;
    const int32_t size = MAP_BLOCK_TILES * (settings.size * NEW_MAP_BLOCK_STEP + NEW_MAP_MIN_BLOCKS) - 1;
    letGoOfMap();
    // The text, the notes and the script were the old map's.
    missionText = {};
    readBackNotes.reset();
    _scriptAsOpened.reset();
    // Original behaviour (EB-056): the old map is deleted but kept in map until a new one is made.
    delete map;
    map = nullptr;

    if (!loadLibraries())
    {
        return std::nullopt;
    }

    if (multiplayer)
    {
        map = new MultiMap(size, size);
    }
    else
    {
        map = new SingleMap(size, size);
    }

    forgetRecoveryCopies();
    return map != nullptr && generateMap(size, size, settings.water, settings.forest, settings.hill);
}

void MapDocument::tellOfHiddenObjects() const
{
    const auto hidden = map != nullptr ? std::ranges::count_if(map->keptObjects, [](const EditorMap::KeptObject& kept)
                                                               { return !kept.id.has_value(); })
                                       : ptrdiff_t{0};

    if (hidden > 0)
    {
        CString message;
        message.Format(HIDDEN_OBJECTS, static_cast<int>(hidden));
        AfxMessageBox(message, MB_OK | MB_ICONINFORMATION);
    }

    if (map != nullptr && map->unlistedUnits > 0)
    {
        CString message;
        message.Format(UNLISTED_UNITS, map->unlistedUnits);
        AfxMessageBox(message, MB_OK | MB_ICONWARNING);
    }

    // The map command lists its problems itself.
    if (readBackNotes.has_value() && !readBackNotes->empty() && !areEditorMessagesCollected())
    {
        AfxMessageBox(READ_BACK_NOTES, MB_OK | MB_ICONINFORMATION);
    }

    if (map != nullptr && map->unreadOrders > 0)
    {
        CString message;
        message.Format(UNREAD_ORDERS, map->unreadOrders);
        AfxMessageBox(message, MB_OK | MB_ICONWARNING);
    }
}

bool MapDocument::generateMap(int32_t maxRow, int32_t maxCol, int32_t water, int32_t forest, int32_t hill)
{
    const uint8_t savedTexture = TileLibrary::getDefaultTexture();
    EditorMap& editorMap = *map;
    VertexTool heights(RAISE_STEP, TEXTURE_NONE, false, 0);
    int32_t elevation = NEW_MAP_WET_ELEVATION;
    heights.begin(editorMap);
    int32_t target = editorMap.maxCol * editorMap.maxRow * water / PERCENT;

    // With much water the map starts under water and the patches are land instead.
    if (water > NEW_MAP_LOW_WATER)
    {
        target = editorMap.maxCol * editorMap.maxRow - target;
        elevation = GENERATED_LAND_ELEVATION;
    }

    // Each patch is a rectangle of vertices with ragged sides; the count adds every vertex selected, even twice.
    for (int32_t count = 0; count < target;)
    {
        const int32_t cell = randomVertex(editorMap);
        const int32_t top = cell / (editorMap.maxCol + 1);
        const int32_t left = cell % (editorMap.maxCol + 1);
        const int32_t rows = nextRandom() % PATCH_MAX_SIDE + 1;
        const int32_t cols = nextRandom() % PATCH_MAX_SIDE + 1;

        for (int32_t i = 0; i < rows; i++)
        {
            for (int32_t j = 0; j < cols; j++)
            {
                editorMap.setVertexSelected(left + j, top + i, true);
            }

            count += cols;
        }

        for (int32_t col = left; col < left + cols; col++)
        {
            const int32_t first = top - nextRandom() % PATCH_TOP_RAGGEDNESS;

            for (int32_t row = first; row < top; row++)
            {
                editorMap.setVertexSelected(col, row, true);
                count++;
            }

            const int32_t bottom = top + rows - 1;

            for (int32_t row = nextRandom() % PATCH_BOTTOM_RAGGEDNESS + rows + top; row > bottom; row--)
            {
                editorMap.setVertexSelected(col, row, true);
                count++;
            }
        }

        for (int32_t row = top; row < top + rows; row++)
        {
            for (int32_t col = left - nextRandom() % PATCH_SIDE_RAGGEDNESS; col < left; col++)
            {
                editorMap.setVertexSelected(col, row, true);
                count++;
            }

            const int32_t last = nextRandom() % PATCH_SIDE_RAGGEDNESS + cols + left;

            for (int32_t col = cols + left; col < last; col++)
            {
                editorMap.setVertexSelected(col, row, true);
                count++;
            }
        }

        heights.setSelectedElevation(editorMap, elevation);
        editorMap.selectedVertices.clear();
    }

    // As many single vertices raised as lowered, but none in the water.
    const int32_t bumps = editorMap.maxCol * editorMap.maxRow * hill / PERCENT >> 1;

    for (const int32_t step : {RAISE_STEP, LOWER_STEP})
    {
        for (int32_t i = 0; i < bumps; i++)
        {
            const int32_t cell = randomVertex(editorMap);
            const int32_t row = cell / (editorMap.maxCol + 1);
            const int32_t col = cell % (editorMap.maxCol + 1);

            if (editorMap.vertexElevation(col, row) != 0)
            {
                editorMap.setVertexSelected(col, row, true);
            }

            heights.applyToSelection(editorMap, step);
            editorMap.selectedVertices.clear();
        }
    }

    delete heights.end();
    ForestTool trees;
    trees.begin(editorMap);
    const int32_t forestTiles = editorMap.maxRow * editorMap.maxCol * forest / PERCENT;

    // Each tree drop covers one to four tiles in the play area or on its edge (the odd column and row grow it).
    if (forestTiles > 0)
    {
        for (uint32_t drops = static_cast<uint32_t>(forestTiles + 1) >> 1; drops != 0; drops--)
        {
            const int32_t left = nextRandom() % editorMap.maxRow;
            const int32_t top = nextRandom() % editorMap.maxCol;

            for (int32_t row = top; row < top + (top & 1) + 1; row++)
            {
                for (int32_t col = left; col < left + (left & 1) + 1; col++)
                {
                    if (ForestTool::canPlant(editorMap, col, row) && editorMap.regionOf(col, row) != REGION_OUTSIDE)
                    {
                        trees.plant(editorMap, col, row, true);
                    }
                }
            }
        }
    }

    delete trees.end();
    defaultTexture = savedTexture;
    return true;
}

bool MapDocument::openMap(const char* path, bool multiplayer)
{
    putBackAllCutShort();
    const CString name = withoutExtension(path);
    const CString elvName = name + ".elv";
    const CString objName = name + ".obj";
    // Port-only (Redux HD): a map of the game's own is in its archives; the original opened loose files alone, so an
    // install had none of the game's maps to open.
    const GameFiles files(dataPath);
    const std::optional<std::vector<uint8_t>> fitBytes = mapFile(files, name + FIT_EXTENSION);
    std::optional<std::vector<uint8_t>> elvBytes = mapFile(files, elvName);
    std::optional<std::vector<uint8_t>> objBytes = mapFile(files, objName);

    if (!fitBytes.has_value() || !elvBytes.has_value() || !objBytes.has_value())
    {
        reportOpenFailure(!fitBytes.has_value() ? CString(path) : !elvBytes.has_value() ? elvName : objName);
        return false;
    }

    // With buffers of their own, as files on the disk are read.
    std::array<std::vector<uint8_t>, 2> buffers = {std::vector<uint8_t>(MAP_ARCHIVE_BUFFER),
                                                   std::vector<uint8_t>(MAP_ARCHIVE_BUFFER)};
    CMemFile elvFile(elvBytes->data(), static_cast<UINT>(elvBytes->size()));
    CArchive elvArchive(&elvFile, CArchive::load, MAP_ARCHIVE_BUFFER, buffers[0].data());
    const int32_t first = openPacketArchive(elvFile, elvArchive, elvName);
    const auto blocks = static_cast<int32_t>(std::sqrt(static_cast<double>(first / 4 - 2)));

    // Port: the movement map has room for no more, and the tactical map draws from it as soon as a map opens. A file cut
    // short is refused too.
    if (blocks < 1 || blocks * MAP_BLOCK_TILES > MAX_MAP_TILE_WIDTH ||
        elvFile.GetLength() < static_cast<ULONGLONG>(first) + static_cast<ULONGLONG>(blocks) * blocks *
                                                                  MAP_BLOCK_TILES * MAP_BLOCK_TILES * ELV_RECORD_SIZE)
    {
        reportOpenFailure(elvName);
        return false;
    }

    CMemFile objFile(objBytes->data(), static_cast<UINT>(objBytes->size()));
    CArchive objArchive(&objFile, CArchive::load, MAP_ARCHIVE_BUFFER, buffers[1].data());
    const int32_t firstObject = openPacketArchive(objFile, objArchive, objName);

    if (firstObject < 0 || static_cast<ULONGLONG>(firstObject) > objFile.GetLength())
    {
        reportOpenFailure(objName);
        return false;
    }

    // EB-139 fixed: the original keeps the name of the mission open before, so a map opened without its mission data was
    // saved over that mission without asking. A mission's name comes once its map is open (openMission).
    m_strPathName.Empty();
    missionText = {};
    readBackNotes.reset();
    _scriptAsOpened.reset();
    SetModifiedFlag(FALSE);
    letGoOfMap();
    delete map;
    map = nullptr;
    undoList->reset();

    // The terrain set the map's .fit names: the TerrainTileFile line, "GTiles" or not. The original loads it first (and
    // twice for a mission), so a map that then didn't open left the one before with another set's objects.
    bool gTiles = tileSetStringOffset != 0;
    std::istringstream fit(std::string(fitBytes->begin(), fitBytes->end()));

    // The original reads into a buffer of 256, and loops for ever on a longer line.
    for (std::string line; std::getline(fit, line);)
    {
        if (line.contains("TerrainTileFile"))
        {
            gTiles = line.contains("GTiles");
            break;
        }
    }

    // The original goes on with nothing loaded when a file of the game's isn't there, or the .fit names no set and this is
    // the first map opened. The libraries are every document's, but the object types' path is this one's.
    if (gTiles != (tileSetStringOffset != 0) || !tileLibrary->initialized || editorPalette->bitmapInfo == nullptr ||
        objectTypesPath.IsEmpty())
    {
        useTileSet(gTiles);

        if (!loadLibraries())
        {
            return false;
        }
    }

    const int32_t tiles = MAP_BLOCK_TILES * blocks - 1;

    if (multiplayer)
    {
        map = new MultiMap(tiles, tiles);
    }
    else
    {
        map = new SingleMap(tiles, tiles);
    }

    const bool result = map->readElevations(elvArchive);
    const auto length = static_cast<uint32_t>(objFile.GetLength());
    map->readObjects(static_cast<int32_t>((length - static_cast<uint32_t>(firstObject)) / OBJ_RECORD_SIZE), blocks,
                     objArchive);

    // Port-only (Redux HD): the ground is whole, so it opens, but not without a word: a save writes only what is here.
    if (!isWholeObjectFile(*objBytes, firstObject))
    {
        CString message;
        message.Format(OBJECTS_CUT_SHORT, static_cast<LPCTSTR>(mapNameOf(name) + ".obj"));
        AfxMessageBox(message, MB_OK | MB_ICONWARNING);
    }

    keepMovement(name, elvName, std::string_view(reinterpret_cast<const char*>(fitBytes->data()), fitBytes->size()));
    return result;
}

void MapDocument::keepMovement(const CString& name, const CString& elvName, std::string_view fit)
{
    // The game's own maps are whole in its archives. A loose map's file may be older than its ground, which a Quick Save
    // of 1998's editor left so: only one that says its movement is kept has some to keep.
    if (std::ifstream(filePath(elvName), std::ios::binary).is_open() && !fit.contains(KEPT_MOVEMENT_LINE))
    {
        return;
    }

    const std::optional<std::vector<uint8_t>> file = mapFile(GameFiles(dataPath), name + DAT_EXTENSION);
    const ScenarioMap* made = file.has_value() ? movementNow() : nullptr;

    if (made != nullptr)
    {
        map->keptMovement.take(*file, *made);
        // It was made without them.
        _movement.reset();
    }
}

bool MapDocument::loadLibraries()
{
    const bool isLoaded = loadEachLibrary();

    // Some may be of the set asked for and some of the one before: the next map loads them all, whichever its set is.
    if (!isLoaded)
    {
        objectTypesPath.Empty();
        tileLibrary->reloadNeeded = true;
        objectLibrary->reloadNeeded = true;
    }

    return isLoaded;
}

bool MapDocument::loadEachLibrary()
{
    if (dataPath.IsEmpty() || dataPath[dataPath.GetLength() - 1] != '\\')
    {
        dataPath += '\\';
    }

    if (systemConfig.m_hFile == CFile::hFileNull &&
        !systemConfig.Open(dataPath + "system.cfg", CFile::modeRead | CFile::shareDenyNone))
    {
        CString message;
        AfxFormatString1(message, IDS_COULDNT_OPEN_THE_SYSTEM, dataPath);
        CString title;
        title.LoadString(IDS_MCEDITOR);
        showMessageBox(message, title, MB_OK);
        return false;
    }

    const auto isFound = [&](const char* key, const char* fileName, CString& path, bool searchCD)
    {
        const bool found = findDataFile(systemConfig, key, fileName, path, searchCD);

        if (!found && !path.IsEmpty())
        {
            reportOpenFailure(path);
        }

        return found;
    };

    CString spritePath;

    if (!isFound("spritePath", "Sprites.pak", spritePath, true))
    {
        return false;
    }

    CString shapes90Path;

    if (!isFound("spritePath", "Shapes90.pak", shapes90Path, true))
    {
        return false;
    }

    // EB-172 (fixed): Shapes.pak was Shapes90.pak's path cut at the first "90" in it, so a game folder with one in its path
    // had none.
    CString shapesPath = shapes90Path;
    shapesPath = shapesPath.Left(shapesPath.GetLength() - static_cast<int>(std::strlen("90.pak"))) + ".pak";
    CString tile90Path;

    if (!isFound("tile90Path", objectLibrary->gTiles ? "GTiles90.pak" : "Tiles90.pak", tile90Path, true))
    {
        return false;
    }

    CString tilePath;

    if (!isFound("tilePath", objectLibrary->gTiles ? "GTiles.pak" : "Tiles.pak", tilePath, true))
    {
        return false;
    }

    CString objectPath;

    if (!isFound("objectPath", "Object2.pak", objectPath, false))
    {
        return false;
    }

    objectTypesPath = objectPath;
    const CString tilesFile = dataPath + "Teditor\\Tiles.csv";
    const CString idsFile = dataPath + "Teditor\\TedIds.csv";

    // EB-202 (fixed): each of the editor's files was opened for itself alone, so one that another copy of the editor was
    // reading didn't open; without a word there were then no tiles, and the next save crashed. They're shared now, and
    // one that doesn't open is named.
    if (!tileLibraryInstance.init(tile90Path, tilePath, tilesFile))
    {
        reportOpenFailure(tilesFile);
        return false;
    }

    objectLibraryInstance.init(idsFile, objectPath, spritePath, shapes90Path, shapesPath);

    if (objectLibraryInstance.moverGroups.empty())
    {
        reportOpenFailure(idsFile);
        return false;
    }

    if (!loadPalette(systemConfig))
    {
        return false;
    }

    loadTemplate();
    return true;
}

void MapDocument::loadTemplate()
{
    // Original behaviour (EB-042): the editor opens "Teditor\Template.txt" in the current folder (the data path once
    // OnNewDocument has changed to it), ignores the result, and reads every later load into the first load's buffer.
    CFile templateFile;
    templateFile.Open(dataPath + "Teditor\\Template.txt", CFile::modeRead | CFile::shareDenyNone);
    const auto length = static_cast<UINT>(templateFile.GetLength());

    if (templateText == nullptr || length > templateCapacity)
    {
        delete[] templateText;
        // EB-098: the map save prints the text as a format string, which the original doesn't end.
        templateText = new char[length + 1];
        templateCapacity = length;
    }

    templateFile.Read(templateText, length);
    templateText[length] = '\0';
}

bool MapDocument::findDataFile(CFile& config, const char* key, const CString& fileName, CString& path, bool searchCD)
{
    const auto isThere = [&](const CString& folder)
    {
        path = (folder.Find(':') == -1 ? dataPath + folder : folder) + fileName;
        return GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES;
    };

    CString folder;

    if (!readConfigPath(config, key, folder))
    {
        return false;
    }

    // EB-038 (fixed): a path with a drive was taken for the game's CD-ROM, whose disc the editor waited for, for ever
    // where that drive was no CD-ROM.
    CString discFolder;

    if (isThere(folder) ||
        (searchCD && readConfigPath(config, CString("CD") + key, discFolder, false) && isThere(discFolder)))
    {
        return true;
    }

    return isThere(folder);
}

bool MapDocument::readConfigPath(CFile& config, const char* key, CString& value, bool saysMissing)
{
    config.Seek(0, CFile::begin);
    const auto length = static_cast<UINT>(config.GetLength());
    std::vector<char> text(length);
    config.Read(text.data(), length);
    std::istringstream stream(std::string(text.data(), length));
    // Original behaviour (EB-039): the first comparison is with an uninitialised buffer, which the port starts empty;
    // the words are read into it without a limit.
    std::string word;

    while (_stricmp(word.c_str(), key) != 0)
    {
        stream >> word;

        if (_stricmp(word.c_str(), "fitend") == 0 || stream.fail() || stream.bad())
        {
            if (!saysMissing)
            {
                return false;
            }

            CString format;
            format.LoadString(IDS_COULDNT_FIND_S_IN);
            CString message;
            message.Format(format, key, config.GetFilePath().GetString());
            CString title;
            title.LoadString(IDS_MCEDITOR);
            showMessageBox(message, title, MB_OK);
            return false;
        }
    }

    char line[CONFIG_LINE_SIZE] = {};
    stream.getline(line, CONFIG_LINE_SIZE);
    const auto lineLength = static_cast<int32_t>(std::strlen(line));
    int32_t start = lineLength - 1;
    int32_t quotes = 0;

    for (; start > -1; start--)
    {
        if (line[start] == '"')
        {
            quotes++;
        }

        if (quotes == 2)
        {
            break;
        }
    }

    // Drops the line's last character: the '\r' of a CRLF line, else the closing quote. Original behaviour (EB-039):
    // an empty line has the byte before the buffer cleared.
    if (lineLength > 0)
    {
        line[lineLength - 1] = '\0';
    }

    value = &line[start + 1];
    value.Remove('"');
    return true;
}

bool MapDocument::loadPalette(CFile& config)
{
    ColorCacheReady = false;
    CString palettePath;
    CFile file;
    std::vector<uint8_t> paletteData;
    CString fadePath;
    const bool fadeFound =
        findDataFile(config, "PalettePath", objectLibrary->gTiles ? "gfade.tbl" : "fade.tbl", fadePath, false);

    if (fadeFound)
    {
        file.Open(fadePath, CFile::modeRead | CFile::shareDenyNone);
        auto table = new uint8_t[static_cast<size_t>(file.GetLength())];
        file.Read(table, static_cast<UINT>(file.GetLength()));
        editorPaletteInstance.setFadeTable(database, table, static_cast<int32_t>(file.GetLength()));
        file.Close();
    }

    if (findDataFile(config, "PalettePath", objectLibrary->gTiles ? "ghb.pal" : "hb.pal", palettePath, false))
    {
        // EB-041 (fixed): findDataFile's path is already complete, and the original puts the data path before it a second
        // time, so a loose palette never opens and the reads throw.
        paletteData = FileBytes(palettePath).value_or(std::vector<uint8_t>());
    }

    // misc.fst names its entries relative to the game folder.
    fadePath.Replace(dataPath, "");
    // Of a loose palette cut short, the archive's is taken.
    bool paletteLoaded = paletteData.size() >= PALETTE_HEADER_SIZE + PALETTE_DATA_SIZE;
    const uint8_t* rgb = paletteLoaded ? paletteData.data() + PALETTE_HEADER_SIZE : nullptr;

    // The archive has what isn't loose: with a loose palette alone the fade table is still its own, which the units' paint
    // schemes and tonnages are read with.
    if (!paletteLoaded || !fadeFound)
    {
        if (!file.Open(dataPath + "misc.fst", CFile::modeRead | CFile::shareDenyNone))
        {
            CString message;
            message.LoadString(IDS_YOU_CANNOT_OPEN_MECHCOMMANDER);
            CString title;
            title.LoadString(IDS_MCEDITOR);
            showMessageBox(message, title, MB_OK);
            return false;
        }

        palettePath.Replace(dataPath, "");
        int32_t count = 0;
        file.Read(&count, sizeof(count));
        bool fadeLoaded = fadeFound;

        for (int32_t i = 0; i < count; i++)
        {
            FILEENTRY entry;
            file.Read(&entry, sizeof(entry));

            if (!paletteLoaded && _stricmp(entry.name, palettePath) == 0)
            {
                const ULONGLONG position = file.GetPosition();
                file.Seek(entry.offset, CFile::begin);

                if (entry.size != entry.realSize)
                {
                    // The original unpacks into a stack buffer of 0x30c bytes.
                    std::vector<uint8_t> packed(entry.size);
                    file.Read(packed.data(), entry.size);
                    paletteData.resize(std::max<size_t>(entry.realSize, PALETTE_HEADER_SIZE + PALETTE_DATA_SIZE));
                    LZDecomp(paletteData, packed);
                    rgb = paletteData.data() + PALETTE_HEADER_SIZE;
                }
                else
                {
                    uint16_t header[2];
                    file.Read(&header[0], sizeof(header[0]));
                    file.Read(&header[1], sizeof(header[1]));
                    paletteData.resize(PALETTE_DATA_SIZE);
                    file.Read(paletteData.data(), PALETTE_DATA_SIZE);
                    rgb = paletteData.data();
                }

                file.Seek(static_cast<LONGLONG>(position), CFile::begin);
                paletteLoaded = true;
            }
            else if (!fadeLoaded && _stricmp(entry.name, fadePath) == 0)
            {
                const ULONGLONG position = file.GetPosition();
                file.Seek(entry.offset, CFile::begin);
                // The original reads the unpacked size into this buffer of the stored size (EB-040).
                auto stored = new uint8_t[entry.size];
                file.Read(stored, entry.size);

                if (entry.size != entry.realSize)
                {
                    auto table = new uint8_t[entry.realSize];
                    LZDecomp({table, static_cast<size_t>(entry.realSize)}, {stored, static_cast<size_t>(entry.size)});
                    editorPaletteInstance.setFadeTable(database, table, entry.realSize);
                    delete[] stored;
                }
                else
                {
                    editorPaletteInstance.setFadeTable(database, stored, entry.realSize);
                }

                file.Seek(static_cast<LONGLONG>(position), CFile::begin);
                fadeLoaded = true;
            }

            if (paletteLoaded && fadeLoaded)
            {
                break;
            }
        }

        if (!paletteLoaded)
        {
            return false;
        }

        file.Close();
    }

    if (!InitAlphaLookup(rgb, dataPath))
    {
        return false;
    }

    const bool initialized = editorPaletteInstance.init(rgb);
    CFileException exception;
    file.Open(dataPath + "teditor\\logistic.pal", CFile::modeRead | CFile::shareDenyNone, &exception);
    uint16_t header[2];
    file.Read(&header[0], sizeof(header[0]));
    file.Read(&header[1], sizeof(header[1]));
    uint8_t logistic[PALETTE_DATA_SIZE];
    file.Read(logistic, PALETTE_DATA_SIZE);
    return editorPaletteInstance.setLogisticPalette(logistic) && initialized;
}
