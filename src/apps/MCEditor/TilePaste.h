#pragma once

#include <memory>
#include <vector>

#include "EditorAction.h"
#include "EditorTool.h"
#include "ObjectCopy.h"

class EditorMap;

/// <summary>
/// Port-only (Redux HD): the tiles of a copy on their way to a map: their walls, roads, bridges and forests, and with them
/// the ground they lie on, or the map's own ground. Says where they fit, draws them there, and works out what the map's
/// tiles become. Whole tiles only: an offset is in tiles.
/// </summary>
class TilePaste
{
public:
    /// <summary>The tiles of <paramref name="copy"/>, with their ground or, <paramref name="withGround"/> false, without.</summary>
    TilePaste(std::shared_ptr<const ObjectCopy> copy, bool withGround);
    ~TilePaste();

    /// <summary>Whether the copy has no tiles.</summary>
    bool isEmpty() const { return _copy->tiles().empty(); }
    /// <summary>Whether the tiles bring their ground.</summary>
    bool hasGround() const { return _withGround && !isEmpty(); }
    /// <summary>The tile nearest the middle of them all, where it was copied: the one under the pointer.</summary>
    const POINT& middle() const { return _middle; }

    /// <summary>The copied tile that goes to tile <paramref name="at"/>; null for none.</summary>
    const CopiedTile* goingTo(const POINT& at, const POINT& offset) const;
    /// <summary>Whether all the tiles are on <paramref name="map"/>.</summary>
    bool isOnMap(EditorMap& map, const POINT& offset) const;
    /// <summary>
    /// Whether what is on <paramref name="tile"/> can go on <paramref name="map"/>'s own ground: an overlay lies on no
    /// slope steeper than its looks show, and only a bridge or dock goes over water.
    /// </summary>
    bool fitsGround(EditorMap& map, const CopiedTile& tile, const POINT& offset) const;
    /// <summary>
    /// How much higher the copied ground goes than it was, so that the middle tile meets the ground it goes to: none when
    /// water is among it, which is always at elevation 0.
    /// </summary>
    int32_t liftAt(EditorMap& map, const POINT& offset) const;

    /// <summary>
    /// The tiles of <paramref name="map"/> the paste changes, as they are then: the pasted ones and, with their ground, those
    /// around that slope to it and blend into it.
    /// </summary>
    std::vector<TileAction::TileRecord> changesAt(EditorMap& map, const POINT& offset) const;
    /// <summary>
    /// Draws the tiles where they would go, through <paramref name="fits"/>, or <paramref name="doesNotFit"/> for each that
    /// is <paramref name="refused"/>.
    /// </summary>
    /// <returns>Whether any of it shows.</returns>
    bool draw(EditorMap& map, const POINT& offset, const ToolCanvas& canvas, const std::vector<bool>& refused,
              const uint8_t* fits, const uint8_t* doesNotFit);

private:
    std::shared_ptr<const ObjectCopy> _copy;
    bool _withGround;
    POINT _middle = {};
    /// <summary>The lowest corner of the middle tile, and the lowest and highest of all, as they were copied.</summary>
    int32_t _middleLowest = 0;
    int32_t _lowest = 0;
    int32_t _highest = 0;
    /// <summary>The copied tiles as the map has tiles, for their art; made when they are first drawn.</summary>
    std::vector<EditorTile> _drawn;
};
