#include "stdafx.h"
#include "StaticObject.h"
#include "EditorUtil.h"
#include "ObjectLibrary.h"

StaticObject noStaticObject(0xffffffff, -1, -1, -1);

StaticObject::StaticObject(uint32_t id, int32_t cellCol, int32_t cellRow, int32_t side)
{
    this->cellCol = cellCol;
    this->cellRow = cellRow;
    this->id = id;
    selected = false;
    this->side = side;
    shapeSlot = id != 0xffffffff ? objectLibrary->getShapeSlot(id) : nullptr;
}

StaticObject::StaticObject(const EditorObject& other)
{
    id = other.id;
    selected = other.selected;
    cellCol = other.cellCol;
    cellRow = other.cellRow;
    side = other.side;
    shapeSlot = other.shapeSlot;
    name = other.name;
    isNamedByAuthor = other.isNamedByAuthor;
    salvage = other.salvage;
    isLeftAlone = other.isLeftAlone;
    label = other.label;
    animation = other.animation;
    formation = other.formation;
    formedAt = other.formedAt;
    groundTile = other.groundTile;
}

void StaticObject::draw(uint8_t* buffer, int32_t width, int32_t height, int32_t x, int32_t y, int32_t size)
{
    const uint8_t* shape = objectLibrary->slotShape(*shapeSlot, size);
    drawShape(buffer, width, height, shape, 0, x, y);

    if (shapeSlot->delta && size != 2)
    {
        drawShape(buffer, width, height, shape, 1, x, y);
    }
}

EditorObject* StaticObject::clone()
{
    auto* copy = new StaticObject(*this);
    return copy;
}
