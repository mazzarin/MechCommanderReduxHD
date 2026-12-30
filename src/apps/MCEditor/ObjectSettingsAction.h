#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "EditorAction.h"
#include "lib/MCOptionalRef.h"

class EditorMap;
class EditorObject;

// Port-only (Redux HD): the undo records of what a map's objects are set to where they stand.

/// <summary>An object by its look and its cell, for an undo record: another step may have made it again since.</summary>
struct ObjectPlace
{
    explicit ObjectPlace(const EditorObject& object);

    MCOptionalRef<EditorObject> findOn(const EditorMap& map) const;

    uint32_t id;
    int32_t col;
    int32_t row;
};

/// <summary>A building's new side, and that of what it controls: those before, swapped in and out.</summary>
class SideAction : public EditorAction
{
public:
    /// <summary>An action that keeps the sides <paramref name="objects"/> have before the change.</summary>
    SideAction(EditorMap& map, const std::vector<EditorObject*>& objects);

    bool redo() override;
    bool undo() override;

private:
    struct Side
    {
        ObjectPlace of;
        int32_t side;
        bool isLeftAlone;
    };

    EditorMap& _map;
    std::vector<Side> _sides;
};

/// <summary>A building's name for a player and its animation (BuildingLooks.h): those before, swapped in and out.</summary>
class LooksAction : public EditorAction
{
public:
    /// <summary>An action that keeps what <paramref name="building"/> has before the change.</summary>
    LooksAction(EditorMap& map, const EditorObject& building);

    bool redo() override;
    bool undo() override;

private:
    EditorMap& _map;
    ObjectPlace _of;
    std::string _label;
    int32_t _animation;
};

/// <summary>
/// Gives <paramref name="building"/> the name <paramref name="label"/> and the animation <paramref name="animation"/>: one
/// step to undo, or none when it has both.
/// </summary>
std::unique_ptr<LooksAction> giveLooks(EditorMap& map, EditorObject& building, const std::string& label,
                                       int32_t animation);

/// <summary>
/// Puts <paramref name="object"/> on <paramref name="side"/>, and what it controls with it. What a power station feeds keeps
/// its own side (ControlLink::givesSide). One step to undo, or none when all of them are on that side.
/// </summary>
std::unique_ptr<SideAction> giveSide(EditorMap& map, EditorObject& object, int32_t side);
