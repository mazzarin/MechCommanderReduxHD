#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "EditorAction.h"
#include "lib/MCOptionalRef.h"
#include "mission/MCMissionForce.h"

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

/// <summary>
/// A building's name for a player and its animation (BuildingLooks.h), and its salvage: those before, swapped in and out.
/// </summary>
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
    std::vector<MCNamedCount> _salvage;
    bool _isLeftAlone;
};

/// <summary>
/// Gives <paramref name="building"/> the name <paramref name="label"/>, the animation <paramref name="animation"/> and the
/// salvage <paramref name="salvage"/>: one step to undo, or none when it has them all. One left alone
/// (EditorObject::isLeftAlone) no longer is with new salvage, as it's the mission's script that gives it.
/// </summary>
std::unique_ptr<LooksAction> giveLooks(EditorMap& map, EditorObject& building, const std::string& label,
                                       int32_t animation, const std::vector<MCNamedCount>& salvage);

/// <summary>
/// Puts <paramref name="object"/> on <paramref name="side"/>, and what it controls with it. What a power station feeds keeps
/// its own side (ControlLink::givesSide). One step to undo, or none when all of them are on that side.
/// </summary>
std::unique_ptr<SideAction> giveSide(EditorMap& map, EditorObject& object, int32_t side);
