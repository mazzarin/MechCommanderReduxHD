#include "stdafx.h"
#include "EditorHdPictures.h"
#include "EditorFiles.h"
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
    /// <summary>The map files' extensions the drawing reads.</summary>
    const char* const DAT_EXTENSION = ".dat";
    const char* const ELV_EXTENSION = ".elv";
    const char* const OBJ_EXTENSION = ".obj";
    const char* const TGA_EXTENSION = ".tga";
    const char* const LOGISTIC_TGA_EXTENSION = ".log.tga";
    /// <summary>The missions' palettes (their PaletteSystem): GTiles maps' and the rest's.</summary>
    const char* const GTILES_PALETTE = "palettex";
    const char* const TILES_PALETTE = "palette";
    /// <summary>The terrain's metres a tile, as Teditor\Template.txt gives every map's .fit.</summary>
    inline constexpr float METERS_PER_VERTEX = 128.0f;

    /// <summary>How often the windows are drawn while the pictures are waited for, and the most windows each time.</summary>
    inline constexpr std::chrono::milliseconds PAINT_INTERVAL{50};
    inline constexpr int32_t PAINTS_AT_ONCE = 50;

    /// <summary>Draws the windows that ask for it. Their other messages wait.</summary>
    void drawWindows()
    {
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
    }

    /// <summary>The bytes of the file at <paramref name="path"/>, or none when it can't be read.</summary>
    std::optional<std::vector<uint8_t>> fileBytes(const std::string& path)
    {
        std::ifstream file(path, std::ios::binary);

        if (!file)
        {
            return std::nullopt;
        }

        return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    /// <summary>Writes <paramref name="bytes"/> to <paramref name="path"/>; whether it was all written.</summary>
    bool writeBytes(const std::string& path, std::span<const uint8_t> bytes)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        // What's still buffered is written as it closes, which may be what doesn't fit on the disk.
        file.close();
        return file.good();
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
            std::optional<std::vector<uint8_t>> bytes = fileBytes(names[i]);

            if (!bytes.has_value())
            {
                return std::unexpected(std::format("{} can't be read", names[i]));
            }

            files[i] = std::move(*bytes);
        }

        auto& [dat, elv, briefingTga, tacticalTga, tilesCsv] = files;
        const std::string objName = base + OBJ_EXTENSION;
        PacketFile objects;

        if (objects.open(objName.c_str()) != NO_ERR)
        {
            return std::unexpected(std::format("{} can't be read", objName));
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
        return std::unexpected(std::format("{} can't be read", objectFile));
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
        return fileBytes(base + DAT_EXTENSION) == inputs.map.dat &&
               fileBytes(base + LOGISTIC_TGA_EXTENSION) == inputs.briefingTga &&
               fileBytes(base + TGA_EXTENSION) == inputs.tacticalTga;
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
                              { return fileBytes(name) == file; });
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

    MCMapPictures::MCTileTable tiles = MCMapPictures::MCTileTable::Read(
        std::string_view(reinterpret_cast<const char*>(inputs->tilesCsv.data()), inputs->tilesCsv.size()));

    if (tiles.Empty())
    {
        fail(std::format("{} lists no tiles", tilesFile));
        return;
    }

    std::expected<MCMapPictures::MCMapData, std::string> map = mapDataOf(inputs->map, objectFile);

    if (!map)
    {
        fail(map.error());
        return;
    }

    _waiting.push_back(std::make_unique<Job>(path, std::move(*inputs), std::move(*map), std::move(tiles)));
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
                              SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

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
        else if (!writeBytes(names[0], pictures->BriefingMap) || !writeBytes(names[1], pictures->Minimap))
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
