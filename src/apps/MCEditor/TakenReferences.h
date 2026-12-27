#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <list>
#include <memory>
#include <vector>

class EditorMap;
class Objective;
class UnitBrain;
struct LostReferences;

/// <summary>Port-only (Redux HD): position <paramref name="place"/> of <paramref name="list"/>, its end when it is shorter.</summary>
template <typename Item> typename std::list<Item>::iterator positionOf(std::list<Item>& list, size_t place)
{
    return std::next(list.begin(), static_cast<ptrdiff_t>((std::min)(place, list.size())));
}

/// <summary>
/// Port-only (Redux HD): what referred to objects of a map and went as they were taken off it, or as a unit changed sides:
/// objectives, and the orders of other units. For an undo record, which brings them back.
/// </summary>
class TakenReferences
{
public:
    TakenReferences();
    ~TakenReferences();
    TakenReferences(TakenReferences&& other) noexcept;
    TakenReferences& operator=(TakenReferences&& other) noexcept;

    /// <summary>
    /// Takes the objectives of <paramref name="lost"/> off <paramref name="map"/> and gives its units new orders. It has those
    /// alone then.
    /// </summary>
    void take(EditorMap& map, const LostReferences& lost);
    /// <summary>
    /// Puts the objectives back in their places, and gives the units their orders again unless they have got others since. It
    /// has none then.
    /// </summary>
    void putBack(EditorMap& map);
    /// <summary>
    /// Whether each side of <paramref name="map"/> has room for its objectives of <paramref name="taken"/>, all together.
    /// </summary>
    /// <param name="leaving">The map's objectives that the same step takes off.</param>
    /// <param name="refusal">What is said of the first without room.</param>
    static bool haveRoom(const EditorMap& map, const std::vector<const TakenReferences*>& taken,
                         const std::vector<Objective*>& leaving, CString& refusal);

private:
    /// <summary>An objective, its place among the map's, and how many its side had.</summary>
    struct TakenObjective
    {
        size_t place;
        std::unique_ptr<Objective> objective;
        size_t ofSide;
    };

    /// <summary>The orders of a unit, which is found by its type and its cell.</summary>
    struct TakenOrders
    {
        uint32_t id;
        POINT cell;
        std::unique_ptr<UnitBrain> orders;
    };

    std::vector<TakenObjective> _objectives;
    std::vector<TakenOrders> _orders;
};
