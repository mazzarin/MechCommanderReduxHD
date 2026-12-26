#pragma once

#include "terrain/MCMapPictures.h"

#include <array>
#include <cstdint>
#include <deque>
#include <expected>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/// <summary>Port-only (Redux HD): what a map's files hold, as its HD pictures are drawn from them.</summary>
struct MapFileBytes
{
    /// <summary>Its movement map (.dat) and its terrain (.elv).</summary>
    std::vector<uint8_t> dat;
    std::vector<uint8_t> elv;
    /// <summary>Its objects (.obj), a map block's a packet.</summary>
    std::vector<std::vector<uint8_t>> objectBlocks;
    /// <summary>The map uses the GTiles terrain set, whose missions take the palettex palette.</summary>
    bool gTiles = false;

    bool operator==(const MapFileBytes&) const = default;
};

/// <summary>Port-only (Redux HD): what a map's own HD pictures are drawn from.</summary>
struct PictureInputs
{
    MapFileBytes map;
    /// <summary>Its 1998 pictures, and the editor's tile table.</summary>
    std::vector<uint8_t> briefingTga;
    std::vector<uint8_t> tacticalTga;
    std::vector<uint8_t> tilesCsv;
    /// <summary>The marks drawn on the 1998 briefing picture (EditorMap::briefingMarks).</summary>
    std::vector<std::string> marks;

    bool operator==(const PictureInputs&) const = default;
};

/// <summary>
/// Port-only (Redux HD): the map in <paramref name="files"/>, its objects placed by the game's object types in
/// <paramref name="objectFile"/> (object2.pak); what went wrong otherwise. For the editor's own thread.
/// </summary>
std::expected<MCMapPictures::MCMapData, std::string> mapDataOf(const MapFileBytes& files, const char* objectFile);

/// <summary>
/// Port-only (Redux HD): the editor's tile table (Teditor\Tiles.csv) of <paramref name="bytes"/>, the file
/// <paramref name="file"/>'s; what's wrong when it lists no tiles: a map drawn with none would be all plain grass.
/// </summary>
std::expected<MCMapPictures::MCTileTable, std::string> tileTableOf(std::span<const uint8_t> bytes, const char* file);
/// <summary>Port-only (Redux HD): the same of the file <paramref name="file"/>, which may not be readable either.</summary>
std::expected<MCMapPictures::MCTileTable, std::string> readTileTable(const char* file);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-editor.md, "The new-style briefing map and minimap"): draws a saved map's own
/// Redux HD briefing map and minimap and writes them beside its 1998 pictures (<c>NAME.log.hd</c>, <c>NAME.tga.hd</c>),
/// by the game's own code (terrain/MCMapPictures.h, MapOfFiles and DrawOwnPictures). They take an old computer 20 seconds
/// for a big map, so a save doesn't wait: they are drawn on a thread of their own, a map at a time. For the editor's own
/// thread.
/// </summary>
class OwnPictures
{
public:
    /// <summary>What the map maker should hear of a map's pictures.</summary>
    struct News
    {
        /// <summary>The map's path without its extension.</summary>
        std::string base;
        /// <summary>
        /// What went wrong and what the game shows for the map now, in sentences: the 1998 pictures, its own removed, or
        /// perhaps an earlier save's, naming those that couldn't be. Empty when both pictures were written.
        /// </summary>
        std::string failure;
        /// <summary>The marks the new briefing map leaves out, a line each.</summary>
        std::vector<std::string> leftOut;
    };

    OwnPictures();
    /// <summary>Waits for the drawings and writes them.</summary>
    ~OwnPictures();
    OwnPictures(const OwnPictures&) = delete;
    OwnPictures& operator=(const OwnPictures&) = delete;

    /// <summary>
    /// Has the pictures drawn of the map a save has just written at <paramref name="base"/> (its path without its
    /// extension: its .dat, .elv, .obj and 1998 pictures), unless those there are its own already. An earlier save's go at
    /// once: until the new ones are written the game shows the 1998 pictures.
    /// </summary>
    /// <param name="objectFile">The game's object types (object2.pak), as the object library reads them.</param>
    /// <param name="tilesFile">The editor's tile table (Teditor\Tiles.csv).</param>
    /// <param name="gTiles">The map uses the GTiles terrain set, whose missions take the palettex palette.</param>
    /// <param name="marks">The marks drawn on the 1998 briefing picture (EditorMap::briefingMarks).</param>
    void draw(const char* base, const char* objectFile, const char* tilesFile, bool gTiles,
              std::span<const std::string> marks);
    /// <summary>Whether a map's pictures are being drawn, or wait to be written.</summary>
    bool isBusy() const { return _drawing.valid(); }
    /// <summary>Writes the pictures drawn by now, if any, and starts the next map's.</summary>
    void writeDrawn();
    /// <summary>Waits until every map's pictures are drawn and written, keeping the windows drawn.</summary>
    void finish();
    /// <summary>What there is to tell since the last time.</summary>
    std::vector<News> takeNews() { return std::exchange(_news, {}); }

private:
    struct Job;
    /// <summary>The pictures last written, and from what.</summary>
    struct Written
    {
        std::string base;
        PictureInputs inputs;
        /// <summary>The briefing map's file and the minimap's: what is there now may be another program's.</summary>
        std::array<std::vector<uint8_t>, 2> files;
    };

    /// <summary>Whether <paramref name="inputs"/> are what the pictures there, or being drawn, are of.</summary>
    bool isDrawn(const std::string& base, const PictureInputs& inputs) const;
    /// <summary>Starts the next map's drawing, if none is under way.</summary>
    void startNext();

    std::deque<std::unique_ptr<Job>> _waiting;
    /// <summary>The map being drawn: the thread reads it until <see cref="_drawing"/> is ready.</summary>
    std::unique_ptr<Job> _current;
    std::future<std::expected<MCMapPictures::MCOwnPictures, std::string>> _drawing;
    std::optional<Written> _written;
    std::vector<News> _news;
};

/// <summary>What the status bar says while a saved map's Redux HD pictures are drawn.</summary>
inline constexpr char HD_PICTURES_DRAWING[] = "Drawing the Redux HD briefing map and minimap...";
/// <summary>What a message says of a saved map's Redux HD pictures: not drawn, or without some marks.</summary>
CString pictureNewsText(const OwnPictures::News& news);
