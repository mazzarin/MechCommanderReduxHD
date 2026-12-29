#pragma once

// Port-only (Redux HD; the workspace's SPEC-unit-ai.md, 3c): ground opened in the battle, for a group's routes
// (object/MCGroupMoves.h). A forest's and a wall's tiles are in none of the areas the map's file has (MCGlobalMap), so
// 1998's long routes go round them once burnt down or knocked down too, though a unit walks through. Here a sector's
// opened tiles are an area of their own, with a door wherever they meet open ground of another.
//
// Nothing of it is saved: an area and a door are worked out from the map's tiles as they stand, and numbered by their
// place, past the file's. So a route's numbers stay the same ground's as more of it opens, in a battle loaded again and
// in every player's game, and what 1998's search reads stays the file's. Which areas it joins is kept until the ground
// changes (MCGlobalMap::OpenedGroups).

class MCGlobalMap;
class MCScenarioMap;
struct MCGlobalMapArea;
struct MCGlobalMapDoor;
struct MCGlobalPathStep;

namespace MCOpenedGround
{
    /// <summary>The area of a tile: the file's (MCGlobalMap::CalcArea), or its sector's opened ground; -1 for none.</summary>
    [[nodiscard]] int32_t AreaOf(const MCGlobalMap& areas, const MCScenarioMap& map, int32_t tileR, int32_t tileC);

    /// <summary>Whether the map has any opened ground.</summary>
    [[nodiscard]] bool Any(MCGlobalMap& areas, const MCScenarioMap& map);

    /// <summary>Whether, some ground being opened (<see cref="Any"/>), there may be a way between two tiles (row, column):
    /// the file's open doors and opened ground's join their areas.</summary>
    [[nodiscard]] bool MayJoin(MCGlobalMap& areas, const MCScenarioMap& map, const std::array<int32_t, 2>& from,
                               const std::array<int32_t, 2>& to);

    /// <summary>Whether <paramref name="area"/> is opened ground's, not the file's.</summary>
    [[nodiscard]] bool IsOpenedArea(const MCGlobalMap& areas, int32_t area);

    /// <summary>The area a route's leg goes through.</summary>
    [[nodiscard]] MCGlobalMapArea LegArea(const MCGlobalMap& areas, int32_t area);

    /// <summary>The door a route's leg goes out by. One of opened ground is closed (Open 0) where its cells aren't open, or
    /// the area on either side is closed (a blown bridge's).</summary>
    [[nodiscard]] MCGlobalMapDoor LegDoor(const MCGlobalMap& areas, const MCScenarioMap& map, int32_t door);

    /// <summary>
    /// The open door that movement cell <paramref name="from"/> of one area (row and column on the map) and the cell beside
    /// it, <paramref name="to"/>, of another are the two sides of: the file's (MCGlobalMap::DoorBetween) or opened ground's;
    /// -1 for none.
    /// </summary>
    [[nodiscard]] int32_t DoorBetween(MCGlobalMap& areas, const MCScenarioMap& map, int32_t fromArea, int32_t toArea,
                                      const std::array<int32_t, 2>& from, const std::array<int32_t, 2>& to);

    /// <summary>Whether two of a route's doors are the same one: opened ground's has a number for each of its cells.</summary>
    [[nodiscard]] bool SameDoor(const MCGlobalMap& areas, const MCScenarioMap& map, int32_t one, int32_t other);

    /// <summary>Whether a saved route's <paramref name="leg"/> names an area and a door there can be.</summary>
    [[nodiscard]] bool Known(const MCGlobalMap& areas, const MCGlobalPathStep& leg);
}
