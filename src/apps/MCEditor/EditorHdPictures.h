#pragma once

#include "terrain/MCMapPictures.h"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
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
/// Port-only (Redux HD): the pictures a save last drew, and from what: the next save leaves them as they are when
/// nothing they show has changed (only a unit's orders, say).
/// </summary>
struct DrawnPictures
{
    /// <summary>The map's path without its extension.</summary>
    std::string base;
    PictureInputs inputs;
    /// <summary>The files written, the briefing map's and the minimap's: what is there now may be another program's.</summary>
    std::array<std::vector<uint8_t>, 2> files;
    /// <summary>The marks left out, as <see cref="writeOwnPictures"/> gives them.</summary>
    std::vector<std::string> leftOut;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-editor.md, "The new-style briefing map and minimap"): draws the map's own
/// Redux HD briefing map and minimap at a save, from the files the save has just written beside
/// <paramref name="base"/> (the map's path without its extension: its .dat, .elv, .obj and 1998 pictures), and writes
/// them beside the 1998 pictures (<c>NAME.log.hd</c>, <c>NAME.tga.hd</c>), drawn by the game's own code
/// (terrain/MCMapPictures.h, MapOfFiles and DrawOwnPictures).
/// </summary>
/// <param name="objectFile">The game's object types (object2.pak), as the object library reads them.</param>
/// <param name="tilesFile">The editor's tile table (Teditor\Tiles.csv).</param>
/// <param name="gTiles">The map uses the GTiles terrain set, whose missions take the palettex palette.</param>
/// <param name="marks">The marks drawn on the 1998 briefing picture (EditorMap::briefingMarks).</param>
/// <param name="last">
/// The pictures this last drew: not drawn again when they are there and would come out the same. Becomes these.
/// </param>
/// <returns>
/// Those of <paramref name="marks"/> the new briefing map leaves out, a line each (none: all drawn), when both pictures
/// were written; otherwise what went wrong and what the game shows for the map now, in sentences: the 1998 pictures, its
/// own removed, or perhaps an earlier save's, naming those that couldn't be.
/// </returns>
std::expected<std::vector<std::string>, std::string> writeOwnPictures(const char* base, const char* objectFile,
                                                                      const char* tilesFile, bool gTiles,
                                                                      std::span<const std::string> marks,
                                                                      std::optional<DrawnPictures>& last);
