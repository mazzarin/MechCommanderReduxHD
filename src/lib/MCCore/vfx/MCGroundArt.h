#pragma once

// The map editor's precompiled header has none of these.
#include <cstdint>
#include <optional>
#include <span>
#include <string>

// Port-only: the ground's art as bytes, without the game around it: how far a terrain tile's and an overlay's data go,
// and the name the HD art pack gives their pictures. The map editor shares it (MCEditor.vcxproj). The formats are
// described where they are drawn: vfx/MCVfxTile.cpp and vfx/MCFastShape.cpp.

/// <summary>
/// Whether <paramref name="tile"/>'s row table lies in its data, its rows run forward through the data, and each
/// row's span stays inside the tile's width: what every tile reader relies on to stay inside the tile and its rows.
/// </summary>
/// <remarks>Issue #25: tiles come from the tile set's files; the original drew whatever the table said.</remarks>
bool VfxTileFits(std::span<const uint8_t> tile);

/// <summary>
/// Terrain tile <paramref name="tile"/>'s data up to its last row's end, which names its HD picture; empty for a tile
/// whose data doesn't fit its table (<see cref="VfxTileFits"/>).
/// </summary>
std::span<const uint8_t> MCGroundTileData(std::span<const uint8_t> tile);

/// <summary>The tag at the start of a fast-shape table ("DNAH" read as a little-endian int).</summary>
inline constexpr int32_t FastShapeTag = 'D' | ('N' << 8) | ('A' << 16) | ('H' << 24);

/// <summary>
/// Port-only: the bytes a fast-shape row's packets take to cover <paramref name="width"/> pixels, or none when they run
/// past <paramref name="row"/>.
/// </summary>
std::optional<size_t> FastShapeRowBytes(std::span<const uint8_t> row, int32_t width);

/// <summary>
/// Port-only: the bytes fast shape <paramref name="shape"/> (its header) takes: its header and row offsets, then its
/// rows, to the end of the row that starts last (a terrain overlay's data, as the HD art pack names it); none when a
/// row runs past <paramref name="shape"/>.
/// </summary>
std::optional<size_t> FastShapeSize(std::span<const uint8_t> shape);

/// <summary>
/// Port-only: shape <paramref name="shapeNum"/> of fast-shape table <paramref name="shapeTable"/> (its header on: the
/// bytes <see cref="FastShapeDraw"/> draws it from), or none for a table not tagged <see cref="FastShapeTag"/> or whose
/// shape or header lie outside the data.
/// </summary>
std::optional<std::span<const uint8_t>> FastShapeAt(std::span<const uint8_t> shapeTable, int32_t shapeNum);

/// <summary>
/// The key the HD art pack gives the picture of a terrain tile (<see cref="MCGroundTileData"/>) or an overlay
/// (<see cref="FastShapeSize"/>) of <paramref name="data"/>: its 64-bit FNV-1a hash.
/// </summary>
uint64_t MCGroundArtKey(std::span<const uint8_t> data);

/// <summary>The name of the picture of key <paramref name="key"/> in the pack: 16 hex digits.</summary>
std::string MCGroundArtName(uint64_t key);
