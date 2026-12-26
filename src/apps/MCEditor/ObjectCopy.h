#pragma once

#include <array>
#include <list>
#include <memory>
#include <optional>
#include <vector>

#include "ControlLink.h"
#include "EditorAction.h"
#include "terrain/MCGroundStamp.h"

class EditorMap;
class EditorObject;
class TargetParameter;

// Port-only (Redux HD): what Cut, Copy and Duplicate take of the map (the Edit menu's), and the group of objects a paste
// makes of it. 1998's editor had none of them.

/// <summary>
/// A copied tile: its ground, and the wall, road, bridge or forest on it. The two terrain sets have the same tiles, so it
/// says the same in each.
/// </summary>
struct CopiedTile
{
    /// <summary>Its column and row on the map it was copied from.</summary>
    POINT at = {};
    MCGroundTile ground;
    int32_t tileId = -1;
    /// <summary>The look of concrete or crops; -1 for neither.</summary>
    int32_t concIndex = -1;
    int32_t cropIndex = -1;
    /// <summary>The overlay on it (MapOverlay); no tile for none.</summary>
    std::array<int32_t, MCGroundTile::Corners> overlayKinds{};
    int32_t overlayTileId = -1;
    bool overlayDamaged = false;

    bool hasOverlay() const { return overlayTileId != -1; }
};

/// <summary>A copy's objects made for a place on a map, to put there.</summary>
struct CopiedGroup
{
    /// <summary>The buildings, units and drop zones, on the cells they go to.</summary>
    std::vector<std::unique_ptr<EditorObject>> objects;
    /// <summary>The control structures' links among them.</summary>
    std::list<ControlLink> links;
    /// <summary>The object ids of the units whose orders were cleared: what they aimed at isn't on the map.</summary>
    std::vector<uint32_t> unitsWithoutOrders;
};

/// <summary>
/// Buildings, units and drop zones as they were when copied, with their settings and what links them to each other, and
/// the tiles copied with them. It needs nothing of the map they came from, so it can be pasted on another.
/// </summary>
class ObjectCopy
{
public:
    /// <summary>What a copy's tiles do to the map where it is pasted.</summary>
    struct Changes
    {
        /// <summary>The map's tiles that change, as they are then.</summary>
        std::vector<TileAction::TileRecord> tiles;
        /// <summary>The map's objects that can't stay on them.</summary>
        std::vector<EditorObject*> stranded;
    };

    /// <summary>
    /// The buildings, units and drop zones selected on <paramref name="map"/>. An area's flag isn't among them: it is its
    /// objective's.
    /// </summary>
    static std::vector<EditorObject*> selectedOn(const EditorMap& map);
    /// <summary>Whether there is anything selected on <paramref name="map"/> to copy: those, or a tile.</summary>
    static bool anySelectedOn(const EditorMap& map);
    /// <summary>
    /// Whether there is anything selected on <paramref name="map"/> to cut: those, or something painted on a tile. The
    /// ground itself stays.
    /// </summary>
    static bool anyToCutOn(const EditorMap& map);

    /// <summary>
    /// A copy of <paramref name="chosen"/>, objects of <paramref name="map"/>, and of its selected tiles.
    /// </summary>
    ObjectCopy(EditorMap& map, const std::vector<EditorObject*>& chosen);
    ~ObjectCopy();
    ObjectCopy(const ObjectCopy&) = delete;
    ObjectCopy& operator=(const ObjectCopy&) = delete;

    /// <summary>Whether it was copied on a map of the terrain set loaded now.</summary>
    bool isOfSetLoaded() const;
    /// <summary>Whether there is nothing in it.</summary>
    bool isEmpty() const { return _objects.empty() && _tiles.empty(); }
    /// <summary>Whether there is anything in it but bare ground.</summary>
    bool hasMoreThanGround() const;
    /// <summary>The tiles, by row and then column.</summary>
    const std::vector<CopiedTile>& tiles() const { return _tiles; }
    /// <summary>The tile copied from (<paramref name="at"/>); null when it wasn't.</summary>
    const CopiedTile* tileAt(const POINT& at) const;

    /// <summary>
    /// The copy's objects made for <paramref name="map"/>, <paramref name="offset"/> cells from where they were copied.
    /// An order aimed at one of them aims at the new one; an order aimed at something else keeps it, or is cleared when
    /// it isn't on the map once <paramref name="changes"/> are made. On another map than the copied one it is kept only for
    /// what the orders could be given there.
    /// </summary>
    /// <returns>None when the map's object library lacks one of them.</returns>
    std::optional<CopiedGroup> groupFor(EditorMap& map, const POINT& offset, const Changes& changes) const;

private:
    /// <summary>An order of a copied unit that aims at another copied object.</summary>
    struct Aim
    {
        /// <summary>Which of the orders' values it is (UnitBrain::values).</summary>
        size_t parameter;
        /// <summary>The object it aims at, by its place in <see cref="_objects"/>.</summary>
        size_t object;
    };

    /// <summary>One copied object.</summary>
    struct CopiedObject
    {
        std::unique_ptr<EditorObject> object;
        /// <summary>Its FIT id, which names it whichever terrain set's library is loaded.</summary>
        int32_t fitId;
        std::vector<Aim> aims;
        /// <summary>Which of the orders' values aim at a wall that was copied too.</summary>
        std::vector<size_t> wallAims;
    };

    /// <summary>A copied control structure and the copied ones it controls, by their places in <see cref="_objects"/>.</summary>
    struct CopiedLink
    {
        size_t controller;
        std::vector<size_t> linked;
    };

    /// <summary>
    /// The id of <paramref name="copied"/> in the library loaded now; <c>NO_OBJECT_ID</c> when it has none.
    /// </summary>
    uint32_t idNow(const CopiedObject& copied) const;
    /// <summary>
    /// Aims the orders of the unit made of <paramref name="copied"/>, <paramref name="unit"/>, on
    /// <paramref name="map"/>, where <paramref name="group"/> goes.
    /// </summary>
    /// <returns>Whether all they aim at is there.</returns>
    bool aimOrders(const CopiedObject& copied, EditorObject& unit, const CopiedGroup& group, EditorMap& map,
                   const POINT& offset, const Changes& changes) const;
    /// <summary>Whether the wall <paramref name="target"/> aims at stands once <paramref name="changes"/> are made.</summary>
    static bool wallWillStand(const TargetParameter& target, EditorMap& map, const Changes& changes);

    std::vector<CopiedObject> _objects;
    std::vector<CopiedTile> _tiles;
    std::vector<CopiedLink> _links;
    /// <summary>The map they were copied from (EditorMap::serial).</summary>
    uint32_t _mapSerial;
    /// <summary>The terrain set whose library the objects' ids are of (ObjectLibrary::gTiles).</summary>
    bool _gTiles;
};
