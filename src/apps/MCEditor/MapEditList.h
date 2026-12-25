#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MapCommandParts.h"
#include "lib/MCJsonText.h"

// The map command's list of changes (edit) as its file says it: a JSON list, // comments allowed, of
//   { "paint": "Concrete", "area": [120, 88, 140, 100] }       a ground, over an area of cells
//   { "lay": "Paved Road", "path": [[30, 40], [30, 70]] }      a road, wall, bridge or runway along cells; or an "area"
//   { "trees": "Forest", "area": [...] }                       or "Spray Trees", trees on their own
//   { "height": 4, "area": [...] }, { "raise": -1, "area": [...] }, { "flatten": [120, 88, 140, 100] }
//   { "place": "Hangar", "at": [130, 92], "look": 2 }          a building; its looks are its turns, from 1
//   { "remove": "Hangar", "at": [130, 92] }                    or an "area"; or "Trees", or "Everything"
// The names are the editor's palette's, in any case.

enum class MapEditKind : int32_t
{
    Paint,
    Lay,
    Trees,
    Height,
    Raise,
    Flatten,
    Place,
    Remove,
};

/// <summary>One change of a list.</summary>
struct MapEdit
{
    MapEditKind kind = MapEditKind::Paint;
    /// <summary>The palette's name of what it's about; empty for one about heights.</summary>
    std::string what;
    /// <summary>height's and raise's number.</summary>
    int32_t number = 0;
    /// <summary>place's look, from 1.</summary>
    int32_t look = 1;
    std::vector<MCMapCell> path;
    std::optional<MCMapCell> at;
    std::optional<CellArea> area;
    /// <summary>Where it stands in the text.</summary>
    MCTextPlace place;
};

/// <summary>The palette's names a list may use on a map.</summary>
struct MapEditWords
{
    std::vector<std::string> paint;
    std::vector<std::string> lay;
    std::vector<std::string> place;
};

/// <summary>What a change can say in place of one of the palette's names.</summary>
namespace MapEditWord
{
    inline constexpr std::string_view Forest = "Forest";
    inline constexpr std::string_view SprayTrees = "Spray Trees";
    inline constexpr std::string_view Trees = "Trees";
    inline constexpr std::string_view Everything = "Everything";
}

/// <summary>
/// The highest a list makes the ground; 0 is water. The game's own maps go to about 30. The editor's ground goes to 128,
/// but the nearer to that, the longer its height tool takes to slope the ground around: minutes, at the end.
/// </summary>
inline constexpr int32_t EDIT_HEIGHT_MOST = 60;

/// <summary>The longest list read, in bytes: one is made by a person or an assistant.</summary>
inline constexpr size_t EDIT_LIST_MOST = 1024 * 1024;

/// <summary>The changes of a list, and every mistake in its text.</summary>
struct MapEditList
{
    std::vector<MapEdit> edits;
    std::vector<MCTextMistake> mistakes;
};

/// <summary>
/// Reads the list <paramref name="text"/> for a map of <paramref name="cells"/> cells a side with
/// <paramref name="words"/>.
/// </summary>
MapEditList readEditList(std::string_view text, const MapEditWords& words, int32_t cells);

/// <summary>The name of a kind of change, as the list has it.</summary>
std::string_view editWord(MapEditKind kind);
