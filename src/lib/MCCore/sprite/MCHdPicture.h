#pragma once

// The map editor's precompiled header has none of these, which lib/MCZstd.h takes for granted.
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lib/MCZstd.h"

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
    /// <summary>RGBA, the colours multiplied by the alpha, <c>4 * Width</c> bytes a row from the top.</summary>
    std::vector<uint8_t> Rgba;
};

/// <summary>
/// Port-only (Redux HD): reads pictures (<see cref="MCHdPicture"/>) from a version 2 HD art pack (SPEC-pack-v2.md),
/// each from its own archive opened for it alone.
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

private:
    std::filesystem::path _Pack;
    std::shared_ptr<const MCZstd::Dictionaries> _Dictionaries;
};

/// <summary>
/// Port-only (Redux HD): the picture in the file at <paramref name="path"/>, one of a map's own
/// (terrain/MCMapPictures.h's PackedPicture); or why there is none: it isn't there, or it's damaged.
/// </summary>
std::expected<MCHdPicture, std::string> ReadHdPictureFile(const std::filesystem::path& path);
