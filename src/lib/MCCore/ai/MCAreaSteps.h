#pragma once

// Port-only (Redux HD; the workspace's SPEC-editor.md): the steps between a map's areas, the table at the end of its global
// map file (.gmm), worked out for every two areas when the map editor saves a map. Only the standard library: the map
// editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

/// <summary>A map's areas and the doors between them, as the search for a way from area to area takes them.</summary>
struct MCAreaDoors
{
    static constexpr size_t Sides = 2;

    /// <summary>The way from a side of a door across its area to another door.</summary>
    struct Link
    {
        int32_t Door = 0;
        int32_t Cost = 0;
    };

    /// <summary>A door between two areas.</summary>
    struct Door
    {
        std::array<int32_t, Sides> Area{};
        bool Open = true;
        /// <summary>The links across each side's area.</summary>
        std::array<std::vector<Link>, Sides> Links;
    };

    /// <summary>Each area's sector: its row and column.</summary>
    std::vector<std::array<int32_t, 2>> Sectors;
    std::vector<Door> Doors;
};

/// <summary>
/// The search for the way from an area to another with the fewest steps' cost: GlobalMap::calcPath's (the map editor's
/// ai\move.cpp), step for step, its ties and its faults with it, so the table is byte for byte the one it makes.
/// </summary>
/// <remarks>
/// That search goes from one area to one other, and which way it takes of two that cost the same hangs on the order it
/// comes to them. Where only one number of steps is cheapest there is nothing to hang on it: one sweep out from the start
/// (<see cref="Sweep"/>) finds those for all the areas at once, and only the others are searched for. A copy works on its
/// own, for a thread each.
/// </remarks>
class MCAreaSteps
{
public:
    /// <summary>The most steps the table tells: a longer way is as far.</summary>
    static constexpr int32_t Most = 0xff;

    explicit MCAreaSteps(const MCAreaDoors& map);

    /// <summary>
    /// Sets <paramref name="steps"/>, one for each area, to the steps of the way there from <paramref name="start"/>: 0
    /// when there is none, and to itself.
    /// </summary>
    void From(int32_t start, std::span<uint8_t> steps);

private:
    /// <summary>A link and the side of its door it leads to.</summary>
    struct Link
    {
        int32_t Door;
        int32_t Cost;
        int32_t Side;
    };

    /// <summary>What the searches read of a door's side.</summary>
    struct Side
    {
        size_t FirstLink = 0;
        size_t LastLink = 0;
        /// <summary>The area it is on when the area has the door on this side; -1 when it has it on the other.</summary>
        int32_t Area = -1;
    };

    /// <summary>What a search knows of a door.</summary>
    struct Reached
    {
        /// <summary>The search that reached it: what another left counts for nothing.</summary>
        uint32_t Search = 0;
        bool Queued = false;
        /// <summary>The side it was reached from.</summary>
        int32_t From = 0;
        int32_t Parent = 0;
        int32_t Cost = 0;
        /// <summary>The least it is from here to the goal, as the search guesses.</summary>
        int32_t Left = 0;
        /// <summary>Its slot in the queue.</summary>
        size_t Slot = 0;
    };

    /// <summary>A door in the queue.</summary>
    struct Queued
    {
        int32_t Key = 0;
        int32_t Door = 0;
    };

    /// <summary>What a sweep knows of a door or an area it goes to.</summary>
    struct Swept
    {
        static constexpr int32_t Unreached = INT32_MAX;

        /// <summary>The cost of the cheapest way whose every door is sure to be gone through as the sweep does.</summary>
        int32_t Cost = Unreached;
        /// <summary>The least another way may cost.</summary>
        int32_t UnsureCost = Unreached;
        /// <summary>The steps of the cheapest way; <see cref="StepsTied"/> when two have not as many.</summary>
        int32_t Steps = 0;
        bool StepsTied = false;
        /// <summary>The side it is reached from; <see cref="SidesTied"/> when it is from both for the same.</summary>
        int32_t From = 0;
        bool SidesTied = false;
        bool Done = false;

        /// <summary>Whether the search goes there at this cost whatever its order, and through the same side.</summary>
        bool IsSure() const { return Cost < UnsureCost && !SidesTied; }
        /// <summary>Counts a way there of <paramref name="cost"/> on from <paramref name="before"/>.</summary>
        void Reach(int32_t cost, int32_t side, const Swept& before);
    };

    /// <summary>
    /// Whether the search's guesses never pass a link's cost, which makes it find the cheapest way, and never go back to a
    /// door it is done with: what the sweep goes by.
    /// </summary>
    bool HasSteadyGuesses(const MCAreaDoors& map) const;
    /// <summary>Goes out from area <paramref name="start"/> to every door and area, the cheapest first.</summary>
    void Sweep(int32_t start);
    /// <summary>The steps from <paramref name="start"/> to <paramref name="goal"/>, by the search itself.</summary>
    int32_t StepsTo(int32_t start, int32_t goal);
    /// <summary>Goes through <paramref name="link"/> from <paramref name="door"/>.</summary>
    void Follow(int32_t door, int32_t cost, const Link& link);
    /// <summary>Goes on from <paramref name="door"/> through all the links across its area it wasn't reached from.</summary>
    void GoOn(int32_t door);
    /// <summary>A cheaper way to a door the search is done with: its saving passed on to the doors reached from it.</summary>
    void PassOn(int32_t door, int32_t linkCost, int32_t from, int32_t cost);
    void PassOnBy(int32_t door, int32_t side, const Link& link);

    void Put(size_t slot, const Queued& queued);
    void MoveUp(size_t slot);
    void MoveDown(size_t slot);
    Queued TakeFirst();
    void ChangeKey(size_t slot, int32_t key);
    size_t SlotOf(int32_t door) const;

    /// <summary>The doors, then the search's own two: the start, and the goal, each a door of its area to itself.</summary>
    int32_t _Start;
    int32_t _Goal;
    std::vector<std::array<int32_t, 2>> _AreaSectors;
    /// <summary>The sector each door counts as in, halfway between its areas'.</summary>
    std::vector<std::array<int32_t, 2>> _DoorSectors;
    std::vector<Side> _Sides;
    std::vector<Link> _Links;
    /// <summary>The links from each area to its open doors.</summary>
    std::vector<std::vector<Link>> _AreaLinks;

    bool _Steady = false;
    std::vector<Swept> _SweptDoors;
    std::vector<Swept> _SweptAreas;
    /// <summary>The sweep's doors to go on from, by cost: a heap.</summary>
    std::vector<std::pair<int32_t, int32_t>> _Next;

    uint32_t _Search = 0;
    int32_t _GoalArea = 0;
    std::vector<Reached> _Reached;
    /// <summary>A heap, its first in slot 1.</summary>
    std::vector<Queued> _Queue;
    size_t _QueueSize = 0;
    /// <summary>EB-011 has changed the queue in this search, so a door may be in it twice.</summary>
    bool _QueueMixed = false;
};
