#include "stdafx.h"
#include "EditorHdPictures.h"
#include "EditorFiles.h"
#include "MapDocumentFiles.h"
#include "lib/packet.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// Port-only (Redux HD): the map's own Redux HD pictures, drawn after each save (EditorHdPictures.h).

namespace
{
    /// <summary>What a message says of a saved map's pictures.</summary>
    const char* const HD_PICTURES_FAILED = "The Redux HD briefing map and minimap of %s weren't drawn: %s";
    const char* const HD_MARKS_LEFT_OUT = "The Redux HD briefing map of %s was saved without these marks. Marks that "
                                          "overlap or pass the map's edge can't "
                                          "be drawn.\n%s";

    /// <summary>What's said of a file that can't be read, and of a tile table without tiles.</summary>
    constexpr const char UNREADABLE[] = "{} can't be read";
    constexpr const char NO_TILES[] = "{} lists no tiles";

    /// <summary>The map files' extensions the drawing reads.</summary>
    const char* const ELV_EXTENSION = ".elv";
    const char* const OBJ_EXTENSION = ".obj";
    const char* const TGA_EXTENSION = ".tga";
    const char* const LOGISTIC_TGA_EXTENSION = ".log.tga";
    /// <summary>The missions' palettes (their PaletteSystem): GTiles maps' and the rest's.</summary>
    const char* const GTILES_PALETTE = "palettex";
    const char* const TILES_PALETTE = "palette";
    /// <summary>The terrain's metres a tile, as Teditor\Template.txt gives every map's .fit.</summary>
    inline constexpr float METERS_PER_VERTEX = 128.0f;

    /// <summary>How often the windows are drawn while the pictures are waited for.</summary>
    inline constexpr std::chrono::milliseconds PAINT_INTERVAL{50};

    /// <summary>Draws the windows that ask for it. Their other messages wait.</summary>
    void drawWindows()
    {
#ifndef MC_EDITOR_PORTABLE
        // The most windows each time.
        constexpr int32_t PAINTS_AT_ONCE = 50;
        MSG message;

        for (int32_t i = 0;
             i < PAINTS_AT_ONCE && PeekMessageA(&message, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE) != FALSE; i++)
        {
            // The end of the program comes whatever is asked for: it goes on to the message loop.
            if (message.message == WM_QUIT)
            {
                PostQuitMessage(static_cast<int>(message.wParam));
                return;
            }

            DispatchMessageA(&message);
        }
#endif
    }

    /// <summary>
    /// Deletes the map's own pictures <paramref name="files"/>, which may be an earlier save's, of a map that has changed
    /// since, and says what Redux HD shows for the map now: the 1998 pictures, or those of the files that couldn't be deleted.
    /// </summary>
    std::string withoutOldPictures(std::span<const std::string> files)
    {
        std::string left;

        for (const std::string& file : files)
        {
            if (DeleteFileA(file.c_str()) == FALSE && GetLastError() != ERROR_FILE_NOT_FOUND)
            {
                left += (left.empty() ? "" : " and ") + file;
            }
        }

        return left.empty() ? "Redux HD shows the 1998 pictures for this map."
                            : std::format("Redux HD may show an earlier save's picture, as {} can't be deleted.", left);
    }

    /// <summary>The files of the map at <paramref name="base"/>; what went wrong otherwise.</summary>
    std::expected<PictureInputs, std::string> pictureInputs(const std::string& base, const char* tilesFile, bool gTiles,
                                                            std::span<const std::string> marks)
    {
        constexpr size_t MAP_FILES = 5;
        const std::array<std::string, MAP_FILES> names = {
            base + DAT_EXTENSION, base + ELV_EXTENSION, base + LOGISTIC_TGA_EXTENSION, base + TGA_EXTENSION, tilesFile};
        std::array<std::vector<uint8_t>, MAP_FILES> files;

        for (size_t i = 0; i < MAP_FILES; i++)
        {
            std::optional<std::vector<uint8_t>> bytes = FileBytes(names[i].c_str());

            if (!bytes.has_value())
            {
                return std::unexpected(std::format(UNREADABLE, names[i]));
            }

            files[i] = std::move(*bytes);
        }

        auto& [dat, elv, briefingTga, tacticalTga, tilesCsv] = files;
        const std::string objName = base + OBJ_EXTENSION;
        PacketFile objects;

        if (objects.open(objName.c_str()) != NO_ERR)
        {
            return std::unexpected(std::format(UNREADABLE, objName));
        }

        std::vector<std::vector<uint8_t>> blocks;

        for (int32_t block = 0; block < objects.getNumPackets(); block++)
        {
            blocks.push_back(PacketBytes(objects, block));
        }

        objects.close();
        return PictureInputs{
            .map = {.dat = std::move(dat), .elv = std::move(elv), .objectBlocks = std::move(blocks), .gTiles = gTiles},
            .briefingTga = std::move(briefingTga),
            .tacticalTga = std::move(tacticalTga),
            .tilesCsv = std::move(tilesCsv),
            .marks = {marks.begin(), marks.end()}};
    }

    /// <summary>The map's own pictures' files: the briefing map's, then the minimap's.</summary>
    std::array<std::string, 2> pictureFiles(const std::string& base)
    {
        return {MCMapPictures::OwnPictureFile(base + LOGISTIC_TGA_EXTENSION),
                MCMapPictures::OwnPictureFile(base + TGA_EXTENSION)};
    }
}

std::expected<MCMapPictures::MCTileTable, std::string> tileTableOf(std::span<const uint8_t> bytes, const char* file)
{
    MCMapPictures::MCTileTable tiles =
        MCMapPictures::MCTileTable::Read(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));

    if (tiles.Empty())
    {
        return std::unexpected(std::format(NO_TILES, file));
    }

    return tiles;
}

std::expected<MCMapPictures::MCTileTable, std::string> readTileTable(const char* file)
{
    const std::optional<std::vector<uint8_t>> bytes = FileBytes(file);

    if (!bytes.has_value())
    {
        return std::unexpected(std::format(UNREADABLE, file));
    }

    return tileTableOf(*bytes, file);
}

std::expected<MCMapPictures::MCMapData, std::string> mapDataOf(const MapFileBytes& files, const char* objectFile)
{
    using Placing = std::optional<MCMapPictures::MCObjectPlacing>;
    // The placings of the types met so far: reading one takes unpacking and reading its text, and every map has many of
    // each.
    static std::unordered_map<int32_t, Placing> placings;
    static std::string placingsFile;

    if (placingsFile != objectFile)
    {
        placings.clear();
        placingsFile = objectFile;
    }

    PacketFile types;
    bool typesOpened = false;
    bool typesFailed = false;
    MCMapPictures::MCMapFiles map;
    map.Dat = files.dat;
    map.Elv = files.elv;
    map.ObjectBlocks.assign(files.objectBlocks.begin(), files.objectBlocks.end());
    map.Palette = files.gTiles ? GTILES_PALETTE : TILES_PALETTE;
    map.MetersPerVertex = METERS_PER_VERTEX;
    map.ObjectType = [&](int32_t typeNum) -> Placing
    {
        if (const auto found = placings.find(typeNum); found != placings.end())
        {
            return found->second;
        }

        if (!typesOpened)
        {
            typesOpened = true;
            typesFailed = types.open(objectFile) != NO_ERR;
        }

        if (typesFailed)
        {
            return std::nullopt;
        }

        const std::vector<uint8_t> packet =
            typeNum >= 0 && typeNum < types.getNumPackets() ? PacketBytes(types, typeNum) : std::vector<uint8_t>{};
        const Placing placing = MCMapPictures::ObjectPlacingOf(
            std::string_view(reinterpret_cast<const char*>(packet.data()), packet.size()));
        placings.emplace(typeNum, placing);
        return placing;
    };

    std::expected<MCMapPictures::MCMapData, std::string> read = MCMapPictures::MapOfFiles(map);

    if (typesOpened && !typesFailed)
    {
        types.close();
    }

    if (typesFailed)
    {
        return std::unexpected(std::format(UNREADABLE, objectFile));
    }

    if (!read)
    {
        return std::unexpected(std::format("the map's files: {}", read.error()));
    }

    return read;
}

/// <summary>A map whose pictures are to be drawn.</summary>
struct OwnPictures::Job
{
    std::string base;
    PictureInputs inputs;
    MCMapPictures::MCMapData map;
    MCMapPictures::MCTileTable tiles;
    /// <summary>The map was saved again since, and shows something else.</summary>
    bool superseded = false;

    /// <summary>
    /// Whether the map's files that a full save alone writes are still those the pictures were drawn from: not when it
    /// was deleted since, or replaced by another program.
    /// </summary>
    bool isStillThere() const
    {
        return FileBytes((base + DAT_EXTENSION).c_str()) == inputs.map.dat &&
               FileBytes((base + LOGISTIC_TGA_EXTENSION).c_str()) == inputs.briefingTga &&
               FileBytes((base + TGA_EXTENSION).c_str()) == inputs.tacticalTga;
    }
};

OwnPictures::OwnPictures() = default;

OwnPictures::~OwnPictures()
{
    finish();
}

bool OwnPictures::isDrawn(const std::string& base, const PictureInputs& inputs) const
{
    if (_current != nullptr && _current->base == base && !_current->superseded)
    {
        return true;
    }

    return _written.has_value() && _written->base == base && _written->inputs == inputs &&
           std::ranges::equal(pictureFiles(base), _written->files,
                              [](const std::string& name, const std::vector<uint8_t>& file)
                              { return FileBytes(name.c_str()) == file; });
}

void OwnPictures::draw(const char* base, const char* objectFile, const char* tilesFile, bool gTiles,
                       std::span<const std::string> marks)
{
    // The folder worked in may be another by the time they're written.
    const std::string path = std::filesystem::absolute(base).string();
    std::expected<PictureInputs, std::string> inputs = pictureInputs(path, tilesFile, gTiles, marks);
    std::erase_if(_waiting, [&path](const std::unique_ptr<Job>& job) { return job->base == path; });

    if (_current != nullptr && _current->base == path)
    {
        _current->superseded = !inputs.has_value() || _current->inputs != *inputs;
    }

    if (inputs.has_value() && isDrawn(path, *inputs))
    {
        return;
    }

    const std::string now = withoutOldPictures(pictureFiles(path));
    const auto fail = [&](const std::string& problem)
    { _news.push_back({.base = path, .failure = std::format("{}. {}", problem, now)}); };

    if (!inputs)
    {
        fail(inputs.error());
        return;
    }

    std::expected<MCMapPictures::MCTileTable, std::string> tiles = tileTableOf(inputs->tilesCsv, tilesFile);

    if (!tiles)
    {
        fail(tiles.error());
        return;
    }

    std::expected<MCMapPictures::MCMapData, std::string> map = mapDataOf(inputs->map, objectFile);

    if (!map)
    {
        fail(map.error());
        return;
    }

    _waiting.push_back(std::make_unique<Job>(path, std::move(*inputs), std::move(*map), std::move(*tiles)));
    startNext();
}

void OwnPictures::startNext()
{
    if (_drawing.valid() || _waiting.empty())
    {
        return;
    }

    _current = std::move(_waiting.front());
    _waiting.pop_front();
    _drawing = std::async(std::launch::async,
                          [&job = *_current]() -> std::expected<MCMapPictures::MCOwnPictures, std::string>
                          {
#ifndef MC_EDITOR_PORTABLE
                              SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif

                              try
                              {
                                  return MCMapPictures::DrawOwnPictures(job.map, job.tiles, job.inputs.briefingTga,
                                                                        job.inputs.tacticalTga, job.inputs.marks);
                              }
                              catch (const std::exception& error)
                              {
                                  // Too little memory, say.
                                  return std::unexpected(std::string(error.what()));
                              }
                          });
}

void OwnPictures::writeDrawn()
{
    if (!_drawing.valid() || _drawing.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return;
    }

    std::expected<MCMapPictures::MCOwnPictures, std::string> pictures = _drawing.get();
    const std::unique_ptr<Job> job = std::move(_current);

    if (!job->superseded && job->isStillThere())
    {
        const std::array<std::string, 2> names = pictureFiles(job->base);
        std::string problem;

        if (!pictures)
        {
            problem = pictures.error();
        }
        else if (!WriteFileBytes(names[0].c_str(), pictures->BriefingMap) ||
                 !WriteFileBytes(names[1].c_str(), pictures->Minimap))
        {
            problem = std::format("{} or {} can't be written", names[0], names[1]);
        }

        if (!problem.empty())
        {
            _written.reset();
            _news.push_back({.base = job->base, .failure = std::format("{}. {}", problem, withoutOldPictures(names))});
        }
        else
        {
            if (!pictures->Notes.empty())
            {
                _news.push_back({.base = job->base, .leftOut = std::move(pictures->Notes)});
            }

            _written = Written{.base = job->base,
                               .inputs = std::move(job->inputs),
                               .files = {std::move(pictures->BriefingMap), std::move(pictures->Minimap)}};
        }
    }

    startNext();
}

void OwnPictures::finish()
{
    while (_drawing.valid())
    {
        if (_drawing.wait_for(PAINT_INTERVAL) == std::future_status::ready)
        {
            writeDrawn();
        }

        drawWindows();
    }
}

CString pictureNewsText(const OwnPictures::News& news)
{
    const CString name = mapNameOf(news.base.c_str());
    CString message;

    if (!news.failure.empty())
    {
        message.Format(HD_PICTURES_FAILED, static_cast<LPCTSTR>(name), news.failure.c_str());
        return message;
    }

    CString marks;

    for (const std::string& mark : news.leftOut)
    {
        marks += "\n";
        marks += mark.c_str();
    }

    message.Format(HD_MARKS_LEFT_OUT, static_cast<LPCTSTR>(name), static_cast<LPCTSTR>(marks));
    return message;
}
