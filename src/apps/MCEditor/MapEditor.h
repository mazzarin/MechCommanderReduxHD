#pragma once

#include "MapCommandParts.h"
#include "MapEditList.h"
#include "PieceCatalog.h"

class BrushTool;
class EditorMap;
struct ObjectFrame;

/// <summary>A kind of building in the library, by the name a list of changes uses.</summary>
struct PlaceableType
{
    std::string name;
    size_t group = 0;
    size_t type = 0;
};

/// <summary>The palette's pieces for the open map, by the names a list of changes uses.</summary>
struct EditPalette
{
    std::vector<Piece> terrains = piecesOf(PiecePage::Terrains, 0);
    std::vector<Piece> overlays = piecesOf(PiecePage::Overlays, 0);
    std::vector<PlaceableType> placeable;

    EditPalette();
    MapEditWords words() const;
};

/// <summary>
/// Makes the changes of the map command's list (MapEditList.h) on a map, each with the editor's own tool, and keeps the
/// mission's buildings, units and walls, its events' too: a change that would take one is refused.
/// </summary>
class MapEditor
{
public:
    MapEditor(CommandMap& open, const EditPalette& palette);

    /// <summary>Makes one change.</summary>
    /// <returns>What it did; or why it couldn't, and the map may then be part changed.</returns>
    CommandResult<std::string> make(const MapEdit& edit);

private:
    /// <summary>A building that a text with mistakes names, and that stands where it says.</summary>
    struct NamedBuilding
    {
        std::string name;
        uint32_t id = 0;
        MCMapCell at;
    };

    CommandResult<std::string> apply(const MapEdit& edit);

    // The ground, and what's laid on it (MapEditorGround.cpp).
    CommandResult<std::string> paint(const MapEdit& edit);
    CommandResult<std::string> layOver(const MapEdit& edit);
    CommandResult<std::string> layAlong(const MapEdit& edit);
    CommandResult<std::string> plantForest(const MapEdit& edit);
    CommandResult<std::string> shape(const MapEdit& edit);
    /// <summary>The palette's picture of <paramref name="name"/>: of a bridge, the one that goes the way asked.</summary>
    const Piece& overlayPiece(const std::string& name, bool across) const;

    // What stands on it.
    CommandResult<std::string> sprayTrees(const MapEdit& edit);
    CommandResult<std::string> place(const MapEdit& edit);
    CommandResult<std::string> remove(const MapEdit& edit);
    /// <summary>What stands where a building of <paramref name="frame"/> would, if something does.</summary>
    const EditorObject* inTheWay(const ObjectFrame& frame, const MCMapCell& at) const;
    std::string whyNotPlaced(const std::string& name, const ObjectFrame& frame, const MCMapCell& at) const;
    /// <summary>The end of a sentence about something that isn't where the change says: what is.</summary>
    std::string whatIsThere(const MapEdit& edit) const;

    EditorTile& tileAt(const POINT& tile) const;
    void select(const std::vector<POINT>& tiles);
    /// <summary>Uses a painting tool on the tiles, as the editor does on those selected.</summary>
    void use(BrushTool& tool, const std::vector<POINT>& tiles);

    EditorMap& _map;
    const EditPalette& _palette;
    /// <summary>The mission before the changes.</summary>
    MCMissionSource _mission;
    /// <summary>What was wrong with its events then: a wall they name that isn't there, say.</summary>
    std::vector<std::string> _eventMistakes;
    std::vector<NamedBuilding> _named;
};

/// <summary>The tile a cell is in, by its column (x) and row (y), and the tiles an area touches.</summary>
POINT tileOf(const MCMapCell& cell);
std::vector<POINT> tilesOf(const CellArea& area);
