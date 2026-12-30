#pragma once

#include "mission/MCDropZone.h"
#include "mission/MCMissionForce.h"

#include <array>
#include <string>
#include <vector>

struct ShapeSlot;

// The base of the objects placed on the editor's map (its virtual table at 0x004fa9c8, methods 0x00403200-0x00403360).
// Its source file name wasn't kept; the names are the port's.

/// <summary>Port-only (Redux HD): cell (<paramref name="col"/>, <paramref name="row"/>) as one number, to look things up by.</summary>
inline int64_t cellKey(int32_t col, int32_t row)
{
    constexpr int64_t ROW = int64_t{1} << 32;
    return ROW * row + static_cast<uint32_t>(col);
}

/// <summary>An object placed on the map: its look (an object id) and the cell it stands on.</summary>
/// <remarks>0x1c bytes with the virtual table.</remarks>
class EditorObject
{
public:
    /// <summary>The base part of a placed object (the derived constructors set the fields).</summary>
    EditorObject() = default;
    virtual ~EditorObject() = default;

    /// <summary>
    /// Draws the object's shape at (<paramref name="x"/>, <paramref name="y"/>) into the 8-bit bitmap
    /// <paramref name="buffer"/>: full size, half size or as its palette icon (<paramref name="size"/> 0, 1, 2).
    /// </summary>
    virtual void draw(uint8_t* buffer, int32_t width, int32_t height, int32_t x, int32_t y, int32_t size) = 0;
    /// <summary>
    /// Moves to the frame <paramref name="delta"/> away in the object's type, wrapping around; drop zones don't change.
    /// </summary>
    virtual void cycleFrame(int32_t delta);
    /// <summary>Whether the next frame of the type (wrapping around) looks different from this one.</summary>
    virtual bool hasOtherFrame();
    /// <summary>Switches to the destroyed (or intact) look.</summary>
    virtual void setDestroyed(bool destroyed);
    /// <summary>A copy of the object.</summary>
    virtual EditorObject* clone() = 0;

    /// <summary>
    /// Whether cell (<paramref name="col"/>, <paramref name="row"/>) is the object's own or one of its footprint's.
    /// </summary>
    /// <remarks>0x0046ec10.</remarks>
    bool coversCell(int32_t col, int32_t row) const;
    /// <summary>Whether <paramref name="other"/> stands on the same cell with the same id.</summary>
    /// <remarks>0x0046ed40.</remarks>
    bool isSameAs(const EditorObject& other) const;
    /// <summary>
    /// Port-only (Redux HD): whether <paramref name="other"/> stands on the same cell and is of the same type, whichever way
    /// it is turned.
    /// </summary>
    bool isLike(const EditorObject& other) const;

    /// <summary>The object id (<c>makeObjectId</c>): the library group, type, frame and class, and the look.</summary>
    uint32_t id = 0;
    /// <summary>The object is selected (the select tool's).</summary>
    bool selected = false;
    /// <summary>The cell column the object stands on.</summary>
    int32_t cellCol = 0;
    /// <summary>The cell row the object stands on.</summary>
    int32_t cellRow = 0;
    /// <summary>
    /// The side the object is on (0 none, 1 Clan, 2 the player's; Redux HD: 3 a match map's third side, MCMapSide); 0
    /// for an object read from a map.
    /// </summary>
    int32_t side = 0;
    /// <summary>Which of its type's ground tiles the game draws under a building: none of them, as the editor writes.</summary>
    static constexpr uint8_t NO_GROUND_TILE = 10;
    /// <summary>
    /// Port-only (Redux HD): the ground tile the game draws under a building (a hangar's apron, the tracks round it), by its
    /// number in the building's type. The map's file has it; the editor neither shows nor changes it.
    /// </summary>
    uint8_t groundTile = NO_GROUND_TILE;
    /// <summary>The shape slot of <see cref="id"/> in the object library.</summary>
    ShapeSlot* shapeSlot = nullptr;
    /// <summary>
    /// Port-only (Redux HD): the name of a building or a unit in the mission's text (MissionFile.h), in UTF-8; empty until it
    /// is given one.
    /// </summary>
    std::string name;
    /// <summary>
    /// Port-only (Redux HD): the mission's text names the building though nothing in the mission is about it: the name is its
    /// author's, and stays however like one of the editor's own it is ("Processing Plant 7").
    /// </summary>
    bool isNamedByAuthor = false;
    /// <summary>
    /// Port-only (Redux HD): the parts a solo mission's player gets for capturing it, a building's, by the names
    /// MCPartNamed knows. In the mission's text alone: a save writes the database's rows from it.
    /// </summary>
    std::vector<MCNamedCount> salvage;
    /// <summary>
    /// Port-only (Redux HD): the script of a solo mission says nothing of the building, which is as the game has it (a turret
    /// is the enemy's), or all it says is in the map's own part (OwnScript.h): 1998's campaigns have many. A save writes no
    /// row for it nor for what it controls. Its links and its side are no longer left alone once they change in the editor.
    /// </summary>
    bool isLeftAlone = false;
    /// <summary>
    /// Port-only (Redux HD): a building's name for the player who points at it, in UTF-8, in place of its type's; empty for
    /// that. In the mission's text alone too (BuildingLooks.h).
    /// </summary>
    std::string label;
    /// <summary>
    /// Port-only (Redux HD): which of its type's animations (ObjectLibrary::animationsOf) a building plays from the start,
    /// from 1; 0 for none. In the mission's text alone too (BuildingLooks.h).
    /// </summary>
    int32_t animation = 0;
    /// <summary>Port-only (Redux HD): how the units of a drop zone stand (DropZoneEdit.h changes it).</summary>
    MCDropZoneFormation formation;
    /// <summary>The cell the zone had when its formation's First was set.</summary>
    std::array<int32_t, 2> formedAt{};

    /// <summary>
    /// Port-only (Redux HD): gives a drop zone <paramref name="standing"/>, whose First is from the middle of the cell it has.
    /// </summary>
    void form(const MCDropZoneFormation& standing)
    {
        formation = standing;
        formedAt = {cellCol, cellRow};
    }

    /// <summary>
    /// Port-only (Redux HD): how a drop zone's units stand now: the first of one that was moved is in the middle of its cell.
    /// </summary>
    MCDropZoneFormation standing() const
    {
        MCDropZoneFormation now = formation;
        now.First = formedAt == std::array{cellCol, cellRow} ? now.First : MCDropZone::Offset{};
        return now;
    }
};
