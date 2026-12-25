#pragma once

// The map editor's precompiled header has none of these, which lib/MCZstd.h takes for granted.
#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lib/MCPackArchive.h"

/// <summary>
/// Port-only (Redux HD): a frame of the HD art pack as a plain picture, its see-through edges cut off, for the map
/// editor's lists (the game draws the pack on the GPU: sprite/MCHdArt.h).
/// </summary>
struct MCHdPicture
{
    int32_t Width = 0;
    int32_t Height = 0;
    /// <summary>How many of its pixels one of the original's takes, each way.</summary>
    int32_t Scale = 1;
    /// <summary>Where its corner lies in its frame, in its pixels: how much was cut off at the left and the top.</summary>
    int32_t Left = 0;
    int32_t Top = 0;
    /// <summary>RGBA, the colours multiplied by the alpha, <c>4 * Width</c> bytes a row from the top.</summary>
    std::vector<uint8_t> Rgba;
};

/// <summary>
/// Port-only (Redux HD): lays <paramref name="over"/> on <paramref name="under"/>, which grows to hold both: a shape the
/// game draws over another (a power station's energy over the station). The corner of its frame lies
/// <paramref name="x"/> and <paramref name="y"/> of the original's pixels from the other's. Both are of one scale; else
/// <paramref name="under"/> stays as it was.
/// </summary>
void LayPictureOver(MCHdPicture& under, const MCHdPicture& over, int32_t x, int32_t y);

/// <summary>
/// Port-only (Redux HD): reads pictures (<see cref="MCHdPicture"/>) from a version 2 HD art pack (SPEC-pack-v2.md). The
/// tables of the ground's two archives are kept once read, as a list of the ground's art reads many of their pictures.
/// </summary>
class MCHdPictureReader
{
public:
    /// <summary>Reads from the pack in folder <paramref name="pack"/>, its <c>dicts.hdd</c> now.</summary>
    explicit MCHdPictureReader(std::filesystem::path pack);

    /// <summary>
    /// Frame <paramref name="frame"/> of packet <paramref name="packet"/> of the shapes in archive
    /// <paramref name="archive"/> (a path in the pack without its extension: <c>objects/shapes/12</c>); or why there is
    /// none: the pack hasn't it, or its file is damaged or empty.
    /// </summary>
    std::expected<MCHdPicture, std::string> Read(std::string_view archive, int32_t packet, int32_t frame = 0) const;
    /// <summary>
    /// The ground of terrain tile <paramref name="tile"/> (its packet of the tile set): the largest square within the
    /// diamond it covers; or why there is none.
    /// </summary>
    std::expected<MCHdPicture, std::string> ReadGround(std::span<const uint8_t> tile);
    /// <summary>
    /// The first shape of overlay <paramref name="shapes"/> (its packet of the tile set: a road's, a wall's); or why
    /// there is none.
    /// </summary>
    std::expected<MCHdPicture, std::string> ReadOverlay(std::span<const uint8_t> shapes);

private:
    /// <summary>The table of <paramref name="file"/>, archive <paramref name="archive"/>.</summary>
    std::expected<MCPackArchive::Table, std::string> TableOf(std::ifstream& file, std::string_view archive) const;
    /// <summary>The picture in entry <paramref name="name"/> of archive <paramref name="archive"/>.</summary>
    std::expected<MCHdPicture, std::string> PictureIn(std::ifstream& file, const MCPackArchive::Table& table,
                                                      std::string_view archive, std::string_view name) const;
    /// <summary>The picture of ground art <paramref name="data"/> in archive <paramref name="archive"/>.</summary>
    std::expected<MCHdPicture, std::string> ReadNamed(const std::string& archive, std::span<const uint8_t> data);

    std::filesystem::path _Pack;
    std::shared_ptr<const MCZstd::Dictionaries> _Dictionaries;
    std::map<std::string, MCPackArchive::Table> _GroundTables;
};

/// <summary>
/// Port-only (Redux HD): the picture in the file at <paramref name="path"/>, one of a map's own
/// (terrain/MCMapPictures.h's PackedPicture); or why there is none: it isn't there, or it's damaged.
/// </summary>
std::expected<MCHdPicture, std::string> ReadHdPictureFile(const std::filesystem::path& path);
