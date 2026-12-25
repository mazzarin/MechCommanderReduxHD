#pragma once

// Port-only (Redux HD; the workspace's SPEC-editor.md): the walls and bridges of a map as a map maker sees them, each
// the tiles of one kind that join up, for the editor's Find. Only the standard library: the map editor builds it
// (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/// <summary>A wall or bridge: its tiles, by their index in the map's.</summary>
struct MCTileRun
{
    int32_t Kind = 0;
    /// <summary>In the map's order.</summary>
    std::vector<size_t> Tiles;
    /// <summary>The one of them nearest its middle.</summary>
    size_t Middle = 0;
};

/// <summary>
/// The runs of a map whose tiles hold <paramref name="kinds"/>, <paramref name="width"/> a row: tiles of one kind that
/// share a side or a corner are one run. Those of <paramref name="none"/> are in none. In the order of their first tiles.
/// </summary>
std::vector<MCTileRun> MCTileRunsOf(std::span<const int32_t> kinds, int32_t width, int32_t none);
