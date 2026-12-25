#include "stdafx.h"
#include "MapPickTool.h"
#include "EditorObject.h"
#include "ObjectLibrary.h"
#include "UnitBrain.h"
#include "network/MCMapUnits.h"

// What an order's or objective's target may be: the rules a pick on the map goes by, and the copies of units with orders
// (ObjectCopy.cpp). Apart from the tool (MapPickTool.cpp) and the orders' dialog box, whose windows mc_editor hasn't.

namespace
{
    /// <summary>The sides an object can be on.</summary>
    inline constexpr int32_t ENEMY_SIDE = 1;
    inline constexpr int32_t PLAYER_SIDE = 2;
    /// <summary>Port-only (Redux HD): a match map's third side (MCMapSide::Third).</summary>
    inline constexpr int32_t THIRD_SIDE = 3;
}

bool MapPickTool::accepts(const EditorObject* object, int32_t kind, int32_t filter)
{
    // A mine has no number in play for the target to be written by.
    if (object != nullptr && kind == PICK_STRUCTURE && MCIsPassedOverOnMap(objectFrame(object->id).fitId))
    {
        return false;
    }

    return passesFilter(object, filter);
}

bool MapPickTool::passesFilter(const EditorObject* object, int32_t filter)
{
    if (object == nullptr)
    {
        return false;
    }

    bool passes = true;

    if ((filter & PICK_CAPTURABLE) != 0 && !objectLibrary->isCapturable(object->id))
    {
        passes = false;
    }

    if ((filter & PICK_DESTROYABLE) != 0 && !objectLibrary->isDestroyable(object->id) &&
        !isMoverClass(objectIdClass(object->id)))
    {
        passes = false;
    }

    if ((filter & PICK_PLAYERS) != 0 && object->side != PLAYER_SIDE)
    {
        passes = false;
    }

    if ((filter & PICK_ENEMYS) != 0 && object->side != ENEMY_SIDE)
    {
        passes = false;
    }

    if ((filter & PICK_NOT_PLAYERS) != 0 && object->side == PLAYER_SIDE)
    {
        passes = false;
    }

    if ((filter & PICK_NOT_ENEMYS) != 0 && object->side == ENEMY_SIDE)
    {
        return false;
    }

    if ((filter & PICK_NOT_THIRD) != 0 && object->side == THIRD_SIDE)
    {
        return false;
    }

    return passes;
}

int32_t ordersTargetFilter(int32_t orders, int32_t side)
{
    switch (orders)
    {
        case BRAIN_GUARD:
        case BRAIN_ESCORT:
        {
            // A friend's own units. Port-only (Redux HD): none of a match map's third side's but its own.
            switch (side)
            {
                case PLAYER_SIDE:
                {
                    return PICK_NOT_ENEMYS | PICK_NOT_THIRD;
                }

                case THIRD_SIDE:
                {
                    return PICK_NOT_PLAYERS | PICK_NOT_ENEMYS;
                }

                default:
                {
                    return PICK_NOT_PLAYERS | PICK_NOT_THIRD;
                }
            }
        }

        case BRAIN_DESTROY:
        case BRAIN_KILL:
        {
            // Something of another side that can be destroyed. Port-only (Redux HD): to destroy, a wall or bridge too,
            // on no side.
            const int32_t destroyable = PICK_DESTROYABLE | (orders == BRAIN_DESTROY ? PICK_WALLS : 0);

            switch (side)
            {
                case PLAYER_SIDE:
                {
                    return PICK_NOT_PLAYERS | destroyable;
                }

                case THIRD_SIDE:
                {
                    return PICK_NOT_THIRD | destroyable;
                }

                default:
                {
                    return PICK_NOT_ENEMYS | destroyable;
                }
            }
        }

        default:
        {
            return 0;
        }
    }
}
