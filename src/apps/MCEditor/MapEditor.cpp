#include "stdafx.h"
#include "MapEditor.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "MapOverlay.h"
#include "MissionEvents.h"
#include "MissionFile.h"
#include "ObjectLibrary.h"
#include "OverlayTools.h"
#include "SprayTreesTool.h"
#include "TileLibrary.h"

#include <format>
#include <ranges>
#include <tuple>

namespace
{
    /// <summary>
    /// The most tiles one change goes over with a tool that looks through all of them, or all that stands on the map, for
    /// each.
    /// </summary>
    constexpr size_t SLOW_TILES_MOST = 6400;

    bool isSlow(const MapEdit& edit)
    {
        switch (edit.kind)
        {
            case MapEditKind::Height:
            case MapEditKind::Raise:
            case MapEditKind::Flatten:
                return true;
            case MapEditKind::Trees:
                return edit.what == MapEditWord::SprayTrees;
            case MapEditKind::Paint:
                return isSameName(edit.what, groundName(TEXTURE_WATER));
            default:
                return false;
        }
    }

    /// <summary>What stands on a map: its id, column and row.</summary>
    using Standing = std::tuple<uint32_t, int32_t, int32_t>;

    /// <summary>All that stands on <paramref name="map"/>, in order.</summary>
    std::vector<Standing> standingOn(const EditorMap& map)
    {
        std::vector<Standing> standing;
        std::ranges::transform(map.objects, std::back_inserter(standing), [](const EditorObject* object)
                               { return Standing(object->id, object->cellCol, object->cellRow); });
        std::ranges::sort(standing);
        return standing;
    }

    /// <summary>What was there and isn't now, as a sentence names it; empty when nothing went.</summary>
    std::string goneFrom(const std::vector<Standing>& before, const std::vector<Standing>& after)
    {
        constexpr size_t NAMED_MOST = 6;
        std::vector<Standing> gone;
        std::ranges::set_difference(before, after, std::back_inserter(gone));
        std::string names;

        for (const auto& [id, col, row] : gone | std::views::take(NAMED_MOST))
        {
            names += std::format("{}{} {}", names.empty() ? "" : ", ", typeName(id), cellText(col, row));
        }

        return gone.size() > NAMED_MOST ? names + std::format(" and {} more", gone.size() - NAMED_MOST) : names;
    }

    /// <summary>What a mission has that an edit took: a part of a sentence, or nothing.</summary>
    std::optional<std::string> lostOf(const MCMissionSource& before, const MCMissionSource& after)
    {
        for (const MCMissionBuilding& building : before.Buildings)
        {
            if (const auto still = after.FindBuilding(building.Name);
                !still.has_value() || still->get().At != building.At || still->get().Type != building.Type)
            {
                return std::format("the mission's building \"{}\" ({} {})", building.Name, building.Type,
                                   cellText(building.At.Col, building.At.Row));
            }
        }

        for (const MCMissionUnitSource& unit : before.Units)
        {
            const auto still = after.FindUnit(unit.Name);

            if (!still.has_value() || still->get().At != unit.At)
            {
                return std::format("the mission's unit \"{}\" ({} {})", unit.Name, unit.Type,
                                   cellText(unit.At.Col, unit.At.Row));
            }

            if (unit.Orders.Wall.has_value() && still->get().Orders.Wall != unit.Orders.Wall)
            {
                return std::format("the wall {} that \"{}\" is ordered to destroy",
                                   cellText(unit.Orders.Wall->Col, unit.Orders.Wall->Row), unit.Name);
            }
        }

        for (size_t team = 0; team < before.DropZones.size(); team++)
        {
            for (const MCMissionDropZone& zone : before.DropZones[team])
            {
                if (!std::ranges::contains(after.DropZones[team], zone))
                {
                    return std::format("the mission's drop zone {}", cellText(zone.At.Col, zone.At.Row));
                }
            }
        }

        for (const MCMapCell& marker : before.Markers)
        {
            if (!std::ranges::contains(after.Markers, marker))
            {
                return std::format("the mission's marker {}", cellText(marker.Col, marker.Row));
            }
        }

        return before == after ? std::nullopt : std::optional<std::string>("something the mission names");
    }

    std::string describe(const EditorObject& object)
    {
        const bool isUnit = isMoverClass(objectIdClass(object.id));
        const std::string type = objectIdClass(object.id) == OBJECT_CLASS_DROPZONE ? "Drop Zone"
                                 : isUnit ? utf8(objectLibrary->moverName(object.id))
                                          : typeName(object.id);
        return std::format("{} {}", type, cellText(object.cellCol, object.cellRow));
    }
}

EditPalette::EditPalette()
{
    for (size_t group = 0; group < objectLibrary->objectGroups.size(); group++)
    {
        const std::vector<ObjectType>& types = objectLibrary->objectGroups[group].types;
        const std::string groupName = trimmedName(objectLibrary->objectGroups[group].name.c_str());

        for (size_t type = 0; type < types.size(); type++)
        {
            // Drop zones are the mission's.
            if (types[type].objectClass != OBJECT_CLASS_DROPZONE && !types[type].frames.empty())
            {
                std::string name = trimmedName(types[type].name.c_str());
                const size_t mark = groupName.rfind(" (");

                // The map's own come first. The other tile set's of the same name has the set after it, as its
                // page has: "Hangar (Cermak)".
                if (std::ranges::contains(placeable, name, &PlaceableType::name) && mark != std::string::npos)
                {
                    name += groupName.substr(mark);
                }

                placeable.push_back({.name = std::move(name), .group = group, .type = type});
            }
        }
    }
}

MapEditWords EditPalette::words() const
{
    MapEditWords words;
    const auto nameOf = [](const Piece& piece) { return trimmedName(piece.name); };
    std::ranges::transform(terrains, std::back_inserter(words.paint), nameOf);
    // The bridge's way follows from its path; its two pictures' names say it for an area.
    words.lay.push_back(laidName(OVERLAY_BRIDGE));
    std::ranges::transform(overlays, std::back_inserter(words.lay), nameOf);
    std::ranges::transform(placeable, std::back_inserter(words.place), &PlaceableType::name);
    return words;
}

MapEditor::MapEditor(CommandMap& open, const EditPalette& palette)
    : _map(open.map()), _palette(palette), _mission(missionOf(open.map())), _eventMistakes(eventMistakes(open.map()))
{
    if (open.document.missionText.mistakes.empty())
    {
        return;
    }

    // Its mission isn't on the map, but what it names is still to stay.
    for (const MCMissionBuilding& building : MCReadMission(open.document.missionText.text).Mission.Buildings)
    {
        if (const EditorObject* object = _map.objectStandingAt(building.At.Col, building.At.Row);
            object != nullptr && isSameName(typeName(object->id), building.Type))
        {
            _named.push_back({.name = building.Name, .id = object->id, .at = building.At});
        }
    }
}

CommandResult<std::string> MapEditor::make(const MapEdit& edit)
{
    if (const size_t tiles = edit.area.has_value() ? tilesOf(*edit.area).size() : 0;
        isSlow(edit) && tiles > SLOW_TILES_MOST)
    {
        return std::unexpected(
            std::format("this is {} tiles, and one change of the heights, water or trees goes over {} at "
                        "most: 240 by 240 cells. Make it more than one.",
                        tiles, SLOW_TILES_MOST));
    }

    // Changed ground takes off what can't stand on it any more: that is said, not only done.
    const bool changesGround = edit.kind != MapEditKind::Place && edit.kind != MapEditKind::Remove;
    const std::vector<Standing> before = changesGround ? standingOn(_map) : std::vector<Standing>{};
    CommandResult<std::string> done = apply(edit);
    _map.deselectAll();

    if (!done)
    {
        return done;
    }

    if (const std::optional<std::string> lost = lostOf(_mission, missionOf(_map)); lost.has_value())
    {
        return std::unexpected(std::format("it would take away {}. Change the mission's text first.", *lost));
    }

    // The walls and bridges that events name are only on the ground.
    for (const std::string& mistake : eventMistakes(_map))
    {
        if (!std::ranges::contains(_eventMistakes, mistake))
        {
            return std::unexpected(
                std::format("it would take away what an event names. {} Change the mission's text first.", mistake));
        }
    }

    for (const NamedBuilding& building : _named)
    {
        const EditorObject* object = _map.objectStandingAt(building.at.Col, building.at.Row);

        if (object == nullptr || object->id != building.id)
        {
            return std::unexpected(std::format("it would take away \"{}\" {}, which the mission's text names. "
                                               "Change the text first.",
                                               building.name, cellText(building.at.Col, building.at.Row)));
        }
    }

    if (const std::string gone = goneFrom(before, standingOn(_map)); !gone.empty())
    {
        *done += std::format("; gone, as it can't stand there now: {}", gone);
    }

    return done;
}

CommandResult<std::string> MapEditor::apply(const MapEdit& edit)
{
    switch (edit.kind)
    {
        case MapEditKind::Paint:
            return paint(edit);
        case MapEditKind::Lay:
            return isSameName(edit.what, MapEditWord::Forest) && edit.area.has_value() ? plantForest(edit)
                   : edit.area.has_value()                                             ? layOver(edit)
                                                                                       : layAlong(edit);
        case MapEditKind::Trees:
            return edit.what == MapEditWord::Forest ? plantForest(edit) : sprayTrees(edit);
        case MapEditKind::Height:
        case MapEditKind::Raise:
        case MapEditKind::Flatten:
            return shape(edit);
        case MapEditKind::Place:
            return place(edit);
        case MapEditKind::Remove:
            return remove(edit);
    }

    return std::unexpected("it isn't a change this version makes.");
}

void MapEditor::select(const std::vector<POINT>& tiles)
{
    _map.deselectAll();
    _map.selectTiles(tiles);
}

void MapEditor::use(BrushTool& tool, const std::vector<POINT>& tiles)
{
    select(tiles);
    tool.begin(_map);
    static_cast<void>(tool.applyToSelection(_map, 0));
    const std::unique_ptr<EditorAction> undo(tool.end());
}

EditorTile& MapEditor::tileAt(const POINT& tile) const
{
    return *_map.getTile(tile.x, tile.y);
}

CommandResult<std::string> MapEditor::sprayTrees(const MapEdit& edit)
{
    const auto tool = std::make_unique<SprayTreesTool>();
    const size_t before = _map.objects.size();
    select(tilesOf(*edit.area));
    tool->begin(_map);
    tool->spraySelection(_map);
    const std::unique_ptr<EditorAction> undo(tool->end());

    if (_map.objects.size() == before)
    {
        return std::unexpected("no tree found a place there.");
    }

    return counted(_map.objects.size() - before, "tree", "trees");
}

CommandResult<std::string> MapEditor::place(const MapEdit& edit)
{
    const auto type = std::ranges::find(_palette.placeable, edit.what, &PlaceableType::name);
    const ObjectType& kind = objectLibrary->objectGroups[type->group].types[type->type];
    const auto look = static_cast<size_t>(edit.look - 1);

    if (look >= kind.frames.size())
    {
        return std::unexpected(std::format("{} has {}, and this is number {}.", edit.what,
                                           counted(kind.frames.size(), "look", "looks"), edit.look));
    }

    const uint32_t id = makeObjectId(static_cast<uint32_t>(type->group), static_cast<uint32_t>(type->type),
                                     static_cast<uint32_t>(look), static_cast<uint32_t>(kind.objectClass));
    const auto tool = std::make_unique<PlaceObjectTool>(id, MCMapSide::Neutral, false);
    static_cast<void>(takeSaid());
    tool->begin(_map);
    const bool placed =
        tool->canPlaceAt(_map, edit.at->Col, edit.at->Row) && tool->placeAt(_map, edit.at->Col, edit.at->Row);
    const std::unique_ptr<EditorAction> undo(tool->end());

    if (!placed)
    {
        // The tool itself says when the map has as many turrets as it takes.
        const std::vector<SaidMessage> said = takeSaid();
        return std::unexpected(said.empty() ? whyNotPlaced(edit.what, kind.frames[look], *edit.at) : said.front().text);
    }

    return std::format("{} {}", edit.what, cellText(edit.at->Col, edit.at->Row));
}

CommandResult<std::string> MapEditor::remove(const MapEdit& edit)
{
    const bool everything = edit.what == MapEditWord::Everything;
    const bool trees = edit.what == MapEditWord::Trees;
    const auto type = std::ranges::find(_palette.placeable, edit.what, &PlaceableType::name);
    const auto isObject = [&](const EditorObject& object)
    {
        return everything || (trees ? isSingleTree(object)
                                    : type != _palette.placeable.end() && objectIdGroup(object.id) == type->group &&
                                          objectIdType(object.id) == type->type);
    };

    const auto isLaid = [&](int32_t kind)
    {
        const std::string name = laidName(kind);
        return everything || (trees ? kind == OVERLAY_FOREST
                                    : name == edit.what || edit.what == name + " 1" || edit.what == name + " 2");
    };

    std::vector<EditorObject*> objects;
    std::vector<POINT> tiles;

    if (edit.at.has_value())
    {
        if (EditorObject* object = _map.objectCoveringCell(edit.at->Col, edit.at->Row);
            object != nullptr && objectIdClass(object->id) != OBJECT_CLASS_DROPZONE && isObject(*object))
        {
            objects.push_back(object);
        }

        tiles.push_back(tileOf(*edit.at));
    }
    else
    {
        std::ranges::copy_if(_map.objects, std::back_inserter(objects), [&](const EditorObject* object)
                             { return edit.area->contains(object->cellCol, object->cellRow) && isObject(*object); });
        tiles = tilesOf(*edit.area);
    }

    // At one cell, the thing on it goes and what's laid under it stays.
    if (edit.at.has_value() && !objects.empty())
    {
        tiles.clear();
    }

    std::erase_if(tiles,
                  [&](const POINT& tile)
                  {
                      const int32_t kind = laidOn(tileAt(tile));
                      return kind == OVERLAY_NONE || !isLaid(kind);
                  });

    if (objects.empty() && tiles.empty())
    {
        const std::string there = whatIsThere(edit);
        return std::unexpected(
            std::format("there's no {} there{}", everything ? "building, tree, road or wall" : edit.what, there));
    }

    select(tiles);
    std::ranges::for_each(objects, [](EditorObject* object) { object->selected = true; });
    EraseTool tool(IDB_ERASE_CURSOR, 0, 0, OVERLAY_NONE);
    tool.begin(_map);
    tool.applyToSelection(_map, 0);
    const std::unique_ptr<EditorAction> undo(tool.end());
    // The questions about what referred to them: the mission's own are kept, whatever was answered.
    static_cast<void>(takeSaid());
    std::string text = objects.empty() ? "" : counted(objects.size(), "thing", "things");

    if (!tiles.empty())
    {
        text +=
            std::format("{}what was laid on {}", text.empty() ? "" : " and ", counted(tiles.size(), "tile", "tiles"));
    }

    return text + " removed";
}

const EditorObject* MapEditor::inTheWay(const ObjectFrame& frame, const MCMapCell& at) const
{
    for (const POINT& cell : footprintCells(frame, at.Col, at.Row))
    {
        if (const EditorObject* object = _map.objectAt(cell.x, cell.y); object != nullptr)
        {
            return object;
        }
    }

    return nullptr;
}

std::string MapEditor::whyNotPlaced(const std::string& name, const ObjectFrame& frame, const MCMapCell& at) const
{
    if (!_map.isClearOfEdge(at.Col, at.Row))
    {
        return std::format("{} is too near the map's edge.", cellText(at.Col, at.Row));
    }

    if (const EditorObject* object = inTheWay(frame, at); object != nullptr)
    {
        return std::format("{} is in the way.", describe(*object));
    }

    const EditorTile& tile = tileAt(tileOf(at));

    if (hasWater(tile) && !frame.airTerrain)
    {
        return std::format("there's water at {}.", cellText(at.Col, at.Row));
    }

    if (const int32_t kind = laidOn(tile); kind != OVERLAY_NONE)
    {
        return std::format("{} is laid there, or the ground is too steep for {}.", laidName(kind), name);
    }

    return std::format("the ground there doesn't take {}. Flatten it first.", name);
}

std::string MapEditor::whatIsThere(const MapEdit& edit) const
{
    if (!edit.at.has_value())
    {
        return ".";
    }

    if (const EditorObject* object = _map.objectAt(edit.at->Col, edit.at->Row); object != nullptr)
    {
        return std::format(": {} is.", describe(*object));
    }

    const int32_t kind = laidOn(tileAt(tileOf(*edit.at)));
    return kind != OVERLAY_NONE ? std::format(": {} is.", laidName(kind)) : ".";
}

POINT tileOf(const MCMapCell& cell)
{
    return {cell.Col / MAP_CELLS_PER_TILE, cell.Row / MAP_CELLS_PER_TILE};
}

std::vector<POINT> tilesOf(const CellArea& area)
{
    std::vector<POINT> tiles;
    const POINT first = tileOf({.Col = area.left, .Row = area.top});
    const POINT last = tileOf({.Col = area.right, .Row = area.bottom});

    for (LONG row = first.y; row <= last.y; row++)
    {
        for (LONG col = first.x; col <= last.x; col++)
        {
            tiles.push_back({col, row});
        }
    }

    return tiles;
}
