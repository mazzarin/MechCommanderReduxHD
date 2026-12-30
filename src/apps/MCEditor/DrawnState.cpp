#include "stdafx.h"
#include "DrawnState.h"
#include "ControlLink.h"
#include "EditorMap.h"
#include "EditorPalette.h"
#include "LinkTool.h"
#include "MapOverlay.h"
#include "MoverObject.h"
#include "Objective.h"
#include "Parameter.h"
#include "SelectTool.h"
#include "UnitBrain.h"
#include "ai/move.h"

#include <cstring>

namespace
{
    constexpr size_t PALETTE_COLORS = 256;

    /// <summary>Two numbers as one.</summary>
    int64_t both(int32_t first, int32_t second)
    {
        return static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(first)) << 32 |
                                    static_cast<uint32_t>(second));
    }

    void addObject(DrawnState& state, const EditorObject& object)
    {
        state.add(object.id, both(object.cellCol, object.cellRow), object.side, object.selected,
                  reinterpret_cast<uintptr_t>(object.shapeSlot), both(object.formation.Facing, object.formation.Square),
                  object.formation.Units);

        for (const MCDropZone::Offset& offset : object.formation.Rest.value_or(MCDropZone::Square{}))
        {
            state.add(both(offset.X, offset.Y));
        }
    }

    /// <summary>
    /// What a value of an objective or a unit's orders draws: a path its flags, a target the box round what stands there.
    /// </summary>
    void addValue(DrawnState& state, EditorMap& map, const Parameter& value)
    {
        if (const auto* path = dynamic_cast<const PathParameter*>(&value); path != nullptr)
        {
            state.add(PARAMETER_PATH, path->points.size());

            for (const LocationParameter& point : path->points)
            {
                state.add(both(point.x, point.y));
            }
        }
        else if (const auto* target = dynamic_cast<const TargetParameter*>(&value); target != nullptr)
        {
            state.add(PARAMETER_STRUCTURE, both(target->cellCol, target->cellRow), target->isWall());

            if (target->isWall())
            {
                state.add(target->wallStands(map));
            }
            else if (const EditorObject* object = map.objectAt(target->cellCol, target->cellRow); object != nullptr)
            {
                state.add(object->id, both(object->cellCol, object->cellRow));
            }
        }
    }
}

void DrawnState::addMap(EditorMap& map, bool links, bool cells)
{
    add(map.serial, tileWorldWidth, tileWorldHeight, elevationScale);
    addColors();
    addTiles(map);
    addObjects(map);
    addMarks(map);

    if (links)
    {
        addLinks(map);
    }

    if (cells)
    {
        addCells(map);
    }
}

void DrawnState::addBytes(const void* bytes, size_t size)
{
    const size_t first = _values.size();
    _values.resize(first + (size + sizeof(int64_t) - 1) / sizeof(int64_t));
    std::memcpy(&_values[first], bytes, size);
}

void DrawnState::addColors()
{
    addBytes(editorPalette->bitmapInfo->bmiColors, PALETTE_COLORS * sizeof(RGBQUAD));
    addBytes(editorPalette->amberTint, sizeof(editorPalette->amberTint));
    addBytes(editorPalette->brighter, sizeof(editorPalette->brighter));
    addBytes(PaintSchemes, sizeof(PaintSchemes));
    add(reinterpret_cast<uintptr_t>(editorPalette->fadeTable), gridLineColor, selectedTileColor, vertexMarkColor,
        showVertexHeights, linkLineColor);
}

void DrawnState::addTiles(const EditorMap& map)
{
    for (const EditorTile& tile : map.tiles)
    {
        const MapOverlay* overlay = tile.overlay;
        add(both(tile.tileId, overlay != nullptr ? overlay->tileId : 0), both(tile.elevations[0], tile.elevations[1]),
            both(tile.elevations[2], tile.elevations[3]),
            (tile.selected ? 1 : 0) | (tile.highlighted ? 2 : 0) | (tile.inCorner ? 4 : 0) |
                (overlay != nullptr ? 8 : 0) | (overlay != nullptr && overlay->tinted != 0 ? 16 : 0));
    }
}

void DrawnState::addObjects(EditorMap& map)
{
    for (const auto* objects : {&map.dropZones, &map.objects})
    {
        add(objects->size());

        for (const EditorObject* object : *objects)
        {
            addObject(*this, *object);
        }
    }

    add(map.movers.size());

    for (const EditorObject* object : map.movers)
    {
        const auto& mover = static_cast<const MoverObject&>(*object);
        addObject(*this, mover);
        add(mover.paintScheme);

        for (const OrderValue& each : mover.brain->values())
        {
            addValue(*this, map, each.value);
        }
    }

    add(map.objectives.size());

    for (const Objective* objective : map.objectives)
    {
        for (const Parameter* value : objective->parameters)
        {
            if (value != nullptr)
            {
                addValue(*this, map, *value);
            }
        }
    }
}

void DrawnState::addMarks(const EditorMap& map)
{
    add(map.marks.size());

    for (const MapMark& mark : map.marks)
    {
        add(both(mark.x, mark.y), reinterpret_cast<uintptr_t>(mark.marker));

        if (const auto* outline = dynamic_cast<const SelectionMarker*>(mark.marker); outline != nullptr)
        {
            add(both(outline->width, outline->height));
        }
        else if (const auto* link = dynamic_cast<const LinkMarker*>(mark.marker); link != nullptr)
        {
            add(both(link->dx, link->dy), link->color);
        }
    }

    add(map.selectedVertices.size());

    for (const POINT& vertex : map.selectedVertices)
    {
        add(both(vertex.x, vertex.y));
    }
}

void DrawnState::addLinks(const EditorMap& map)
{
    add(map.controlLinks.size());

    for (const ControlLink* link : map.controlLinks)
    {
        add(both(link->cellCol, link->cellRow), link->linked.size());

        for (const LinkedStructure& structure : link->linked)
        {
            add(both(structure.cellCol, structure.cellRow));
        }
    }
}

void DrawnState::addCells(const EditorMap& map)
{
    const ScenarioMap& movement = *map.scenarioMap;
    add(movement.map != nullptr);

    if (movement.map == nullptr)
    {
        return;
    }

    // The tiles that drawFootprints goes through.
    for (int32_t row = 0; row < map.maxRow; row++)
    {
        for (int32_t col = 0; col < map.maxRow; col++)
        {
            add(movement.map[movement.width * row + col].cells);
        }
    }

    add(map.globalMap->numDoors);

    for (int32_t i = 0; i < map.globalMap->numDoors; i++)
    {
        const GlobalMapDoor& door = map.globalMap->doors[i];
        add(door.row, door.col, door.cellR, door.cellC, door.length, door.direction[0]);
    }
}
