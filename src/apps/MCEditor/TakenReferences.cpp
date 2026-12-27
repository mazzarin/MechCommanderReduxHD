#include "stdafx.h"
#include "TakenReferences.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "Objective.h"
#include "UnitBrain.h"
#include "resource.h"

#include <map>
#include <utility>

namespace
{
    /// <summary>How many of <paramref name="map"/>'s objectives are <paramref name="side"/>'s.</summary>
    size_t objectivesOf(const EditorMap& map, int32_t side)
    {
        return static_cast<size_t>(
            std::ranges::count_if(map.objectives, [side](const Objective* other) { return other->side == side; }));
    }
}

TakenReferences::TakenReferences() = default;
TakenReferences::~TakenReferences() = default;
TakenReferences::TakenReferences(TakenReferences&& other) noexcept = default;
TakenReferences& TakenReferences::operator=(TakenReferences&& other) noexcept = default;

void TakenReferences::take(EditorMap& map, const LostReferences& lost)
{
    const NumberedObjectives numbered = numberedObjectives(map);
    _orders.clear();

    for (MoverObject* unit : lost.units)
    {
        _orders.push_back({unit->id, {unit->cellCol, unit->cellRow}, std::unique_ptr<UnitBrain>(unit->brain->clone())});
        unit->resetBrain();
    }

    // An objective that refers to an object has no area, whose flag it would have to let go of.
    _objectives.clear();
    std::map<int32_t, size_t> ofSide;

    for (const Objective* objective : lost.objectives)
    {
        ofSide[objective->side] = objectivesOf(map, objective->side);
    }

    size_t place = 0;

    for (auto objective = map.objectives.begin(); objective != map.objectives.end(); place++)
    {
        if (!std::ranges::contains(lost.objectives, *objective))
        {
            ++objective;
            continue;
        }

        _objectives.push_back({place, std::unique_ptr<Objective>(*objective), ofSide[(*objective)->side]});
        objective = map.objectives.erase(objective);
    }

    renumberObjectives(map, numbered);
}

void TakenReferences::putBack(EditorMap& map)
{
    for (TakenOrders& taken : _orders)
    {
        const auto unit = std::ranges::find_if(map.movers,
                                               [&taken](const EditorObject* other)
                                               {
                                                   return other->cellCol == taken.cell.x &&
                                                          other->cellRow == taken.cell.y &&
                                                          isSameObjectType(other->id, taken.id);
                                               });

        if (unit == map.movers.end())
        {
            continue;
        }

        UnitBrain*& orders = static_cast<MoverObject*>(*unit)->brain;

        // Else it has got others since.
        if (orders->equals(AttackBrain(BRAIN_ATTACK, DEFAULT_ENGAGE_RADIUS)))
        {
            delete orders;
            orders = taken.orders.release();
        }
    }

    _orders.clear();
    const NumberedObjectives numbered = numberedObjectives(map);

    for (TakenObjective& taken : _objectives)
    {
        map.objectives.insert(positionOf(map.objectives, taken.place), taken.objective.release());
    }

    _objectives.clear();
    renumberObjectives(map, numbered);
}

bool TakenReferences::haveRoom(const EditorMap& map, const std::vector<const TakenReferences*>& taken,
                               const std::vector<Objective*>& leaving, CString& refusal)
{
    const auto staying = [&map, &leaving](int32_t side)
    { return objectivesOf(map, side) - static_cast<size_t>(std::ranges::count(leaving, side, &Objective::side)); };

    std::map<int32_t, size_t> objectives;
    // A map can be opened with more than a side may have.
    std::map<int32_t, size_t> most;

    for (const TakenReferences* references : taken)
    {
        for (const TakenObjective& one : references->_objectives)
        {
            const int32_t side = one.objective->side;
            objectives.try_emplace(side, staying(side)).first->second++;
            size_t& limit = most.try_emplace(side, MAX_SIDE_OBJECTIVES).first->second;
            limit = (std::max)(limit, one.ofSide);
        }
    }

    for (const TakenReferences* references : taken)
    {
        for (const TakenObjective& one : references->_objectives)
        {
            if (const int32_t side = one.objective->side; objectives.at(side) > most.at(side))
            {
                refusal.Format(IDS_OBJECTIVE_NO_ROOM, static_cast<LPCTSTR>(one.objective->name),
                               static_cast<int>(MAX_SIDE_OBJECTIVES));
                return false;
            }
        }
    }

    return true;
}
