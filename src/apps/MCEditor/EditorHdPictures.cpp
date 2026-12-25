#include "stdafx.h"
#include "EditorHdPictures.h"
#include "EditorFiles.h"
#include "lib/packet.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <expected>
#include <format>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// Port-only (Redux HD): the map's own Redux HD pictures, drawn at each save (EditorHdPictures.h).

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

    /// <summary>How often the windows are drawn while the pictures are, and the most windows each time.</summary>
    inline constexpr std::chrono::milliseconds PAINT_INTERVAL{50};
    inline constexpr int32_t PAINTS_AT_ONCE = 50;

    /// <summary>
    /// What <paramref name="work"/> gives, done on another thread while this one keeps the windows drawn. Their other
    /// messages wait until it's done: the map stays as it was saved.
    /// </summary>
    template <typename Work> auto whileWindowsDraw(const Work& work)
    {
        auto result = std::async(std::launch::async, work);

        while (result.wait_for(PAINT_INTERVAL) != std::future_status::ready)
        {
            MSG message;

            for (int32_t i = 0;
                 i < PAINTS_AT_ONCE && PeekMessageA(&message, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE) != FALSE; i++)
            {
                DispatchMessageA(&message);
            }
        }

        return result.get();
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

    /// <summary>The pictures, drawn from <paramref name="inputs"/>; what went wrong otherwise.</summary>
    std::expected<MCMapPictures::MCOwnPictures, std::string> drawnPictures(const PictureInputs& inputs,
                                                                           const char* objectFile,
                                                                           const char* tilesFile)
    {
        const MCMapPictures::MCTileTable tiles = MCMapPictures::MCTileTable::Read(
            std::string_view(reinterpret_cast<const char*>(inputs.tilesCsv.data()), inputs.tilesCsv.size()));

        if (tiles.Empty())
        {
            return std::unexpected(std::format("{} lists no tiles", tilesFile));
        }

        const std::expected<MCMapPictures::MCMapData, std::string> read = mapDataOf(inputs.map, objectFile);

        if (!read)
        {
            return std::unexpected(read.error());
        }

        // The most of a save on an old computer.
        return whileWindowsDraw(
            [&]
            {
                return MCMapPictures::DrawOwnPictures(*read, tiles, inputs.briefingTga, inputs.tacticalTga,
                                                      inputs.marks);
            });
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

std::expected<std::vector<std::string>, std::string> writeOwnPictures(const char* base, const char* objectFile,
                                                                      const char* tilesFile, bool gTiles,
                                                                      std::span<const std::string> marks,
                                                                      std::optional<DrawnPictures>& last)
{
    const std::string path = base;
    // The briefing map, then the minimap.
    const std::array<std::string, 2> names = {MCMapPictures::OwnPictureFile(path + LOGISTIC_TGA_EXTENSION),
                                              MCMapPictures::OwnPictureFile(path + TGA_EXTENSION)};
    std::expected<PictureInputs, std::string> inputs = pictureInputs(path, tilesFile, gTiles, marks);

    if (inputs.has_value() && last.has_value() && last->base == path && last->inputs == *inputs &&
        std::ranges::equal(names, last->files, [](const std::string& name, const std::vector<uint8_t>& file)
                           { return fileBytes(name) == file; }))
    {
        return last->leftOut;
    }

    last.reset();
    std::expected<MCMapPictures::MCOwnPictures, std::string> pictures =
        inputs.has_value() ? drawnPictures(*inputs, objectFile, tilesFile) : std::unexpected(inputs.error());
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
        return std::unexpected(std::format("{}. {}", problem, withoutOldPictures(names)));
    }

    last = DrawnPictures{.base = path,
                         .inputs = std::move(*inputs),
                         .files = {std::move(pictures->BriefingMap), std::move(pictures->Minimap)},
                         .leftOut = pictures->Notes};
    return pictures->Notes;
}
