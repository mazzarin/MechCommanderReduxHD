// Plain C++, built without the precompiled header (MCCore.vcxproj, src/mac's MC_CORE_NO_PCH): the map editor builds it
// too (MCEditor.vcxproj).

#include "ai/MCAreaSteps.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <utility>

namespace
{
    /// <summary>A link of this cost or more is no way.</summary>
    constexpr int32_t BlockedCost = 10000;
    /// <summary>The cost of the way from the start to its area's doors, and from the goal's area's to the goal.</summary>
    constexpr int32_t EndCost = 1;
    /// <summary>The goal is reached on this side.</summary>
    constexpr int32_t GoalSide = 1;

    size_t SideIndex(int32_t door, int32_t side)
    {
        return static_cast<size_t>(door) * MCAreaDoors::Sides + static_cast<size_t>(side);
    }

    /// <summary>The side of <paramref name="door"/> area <paramref name="area"/> has it on.</summary>
    int32_t SideOn(const MCAreaDoors::Door& door, int32_t area)
    {
        return door.Area[1] == area ? 1 : 0;
    }
}

MCAreaSteps::MCAreaSteps(const MCAreaDoors& map)
    : _Start(static_cast<int32_t>(map.Doors.size()))
    , _Goal(_Start + 1)
    , _AreaSectors(map.Sectors)
    , _AreaLinks(map.Sectors.size())
    , _Reached(map.Doors.size() + 2)
    , _Queue(map.Doors.size() + 3)
{
    for (int32_t i = 0; i < _Start; i++)
    {
        const MCAreaDoors::Door& door = map.Doors[static_cast<size_t>(i)];
        const std::array<int32_t, 2>& a = map.Sectors[static_cast<size_t>(door.Area[0])];
        const std::array<int32_t, 2>& b = map.Sectors[static_cast<size_t>(door.Area[1])];
        _DoorSectors.push_back({(a[0] + b[0]) / 2, (a[1] + b[1]) / 2});

        for (int32_t side = 0; side < static_cast<int32_t>(MCAreaDoors::Sides); side++)
        {
            const int32_t area = door.Area[static_cast<size_t>(side)];
            const bool ofArea = SideOn(door, area) == side;
            const size_t first = _Links.size();

            for (const MCAreaDoors::Link& link : door.Links[static_cast<size_t>(side)])
            {
                if (const MCAreaDoors::Door& to = map.Doors[static_cast<size_t>(link.Door)];
                    to.Open && link.Cost < BlockedCost)
                {
                    _Links.push_back({link.Door, link.Cost, SideOn(to, area)});
                }
            }

            _Sides.push_back({first, _Links.size(), ofArea ? area : -1});

            if (ofArea && door.Open)
            {
                _AreaLinks[static_cast<size_t>(area)].push_back({i, EndCost, side});
            }
        }
    }

    _Steady = HasSteadyGuesses(map);
}

bool MCAreaSteps::HasSteadyGuesses(const MCAreaDoors& map) const
{
    const auto apart = [](const std::array<int32_t, 2>& a, const std::array<int32_t, 2>& b)
    { return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]); };

    for (int32_t i = 0; i < _Start; i++)
    {
        const std::array<int32_t, 2>& sector = _DoorSectors[static_cast<size_t>(i)];

        for (int32_t side = 0; side < static_cast<int32_t>(MCAreaDoors::Sides); side++)
        {
            const Side& across = _Sides[SideIndex(i, side)];
            const auto isSteady = [&](const Link& link)
            { return link.Cost > 0 && apart(sector, _DoorSectors[static_cast<size_t>(link.Door)]) <= link.Cost; };

            if (!std::all_of(_Links.begin() + static_cast<std::ptrdiff_t>(across.FirstLink),
                             _Links.begin() + static_cast<std::ptrdiff_t>(across.LastLink), isSteady) ||
                (across.Area != -1 && apart(sector, map.Sectors[static_cast<size_t>(across.Area)]) > EndCost))
            {
                return false;
            }
        }
    }

    return true;
}

void MCAreaSteps::From(int32_t start, std::span<uint8_t> steps)
{
    if (_Steady)
    {
        Sweep(start);
    }

    for (size_t goal = 0; goal < steps.size(); goal++)
    {
        const auto area = static_cast<int32_t>(goal);
        int32_t found = 0;

        if (area != start)
        {
            const Swept* const swept = _Steady ? &_SweptAreas[goal] : nullptr;
            const bool reached =
                swept == nullptr || swept->Cost != Swept::Unreached || swept->UnsureCost != Swept::Unreached;

            if (swept != nullptr && swept->IsSure() && !swept->StepsTied)
            {
                found = swept->Steps;
            }
            else if (reached)
            {
                found = StepsTo(start, area);
            }
        }

        steps[goal] = static_cast<uint8_t>(std::min(found, Most));
    }
}

void MCAreaSteps::Swept::Reach(int32_t cost, int32_t side, const Swept& before)
{
    const int32_t steps = before.Steps + 1;

    if (cost < Cost)
    {
        Cost = cost;
        From = side;
        Steps = steps;
        StepsTied = before.StepsTied;
        SidesTied = false;
    }
    else if (cost == Cost)
    {
        StepsTied = StepsTied || before.StepsTied || steps != Steps;
        SidesTied = SidesTied || side != From;
    }
}

void MCAreaSteps::Sweep(int32_t start)
{
    _SweptDoors.assign(static_cast<size_t>(_Start), {});
    _SweptAreas.assign(_AreaSectors.size(), {});
    _Next.clear();
    const auto later = std::greater<>();
    const auto reach = [&](const Link& link, int32_t cost, const Swept& before, bool sure)
    {
        Swept& door = _SweptDoors[static_cast<size_t>(link.Door)];

        if (door.Done)
        {
            return;
        }

        if (sure)
        {
            door.Reach(cost, link.Side, before);
        }
        else
        {
            door.UnsureCost = std::min(door.UnsureCost, cost);
        }

        _Next.emplace_back(cost, link.Door);
        std::ranges::push_heap(_Next, later);
    };

    for (const Link& link : _AreaLinks[static_cast<size_t>(start)])
    {
        reach(link, link.Cost, {}, true);
    }

    while (!_Next.empty())
    {
        std::ranges::pop_heap(_Next, later);
        const auto [cost, index] = _Next.back();
        _Next.pop_back();
        Swept& door = _SweptDoors[static_cast<size_t>(index)];

        // Every link costs something, so all the ways here for this cost have been counted.
        if (std::exchange(door.Done, true))
        {
            continue;
        }

        const bool sure = door.IsSure();

        for (int32_t side = 0; side < static_cast<int32_t>(MCAreaDoors::Sides); side++)
        {
            // The search goes on across the area it didn't come from: where that isn't sure, it may be either.
            if (sure && side == door.From)
            {
                continue;
            }

            const Side& across = _Sides[SideIndex(index, side)];

            for (size_t i = across.FirstLink; i < across.LastLink; i++)
            {
                reach(_Links[i], cost + _Links[i].Cost, door, sure);
            }

            if (across.Area == -1)
            {
                continue;
            }

            if (Swept& area = _SweptAreas[static_cast<size_t>(across.Area)]; sure)
            {
                area.Reach(cost + EndCost, GoalSide, door);
            }
            else
            {
                area.UnsureCost = std::min(area.UnsureCost, cost + EndCost);
            }
        }
    }
}

int32_t MCAreaSteps::StepsTo(int32_t start, int32_t goal)
{
    _Search++;
    _GoalArea = goal;
    _QueueSize = 0;
    _QueueMixed = false;

    for (const Link& link : _AreaLinks[static_cast<size_t>(start)])
    {
        Follow(_Start, 0, link);
    }

    while (_QueueSize != 0)
    {
        const int32_t door = TakeFirst().Door;
        _Reached[static_cast<size_t>(door)].Queued = false;

        if (door != _Goal)
        {
            GoOn(door);
            continue;
        }

        int32_t steps = 0;

        for (int32_t at = _Goal; at != _Start; at = _Reached[static_cast<size_t>(at)].Parent)
        {
            steps++;
        }

        return steps;
    }

    return 0;
}

void MCAreaSteps::GoOn(int32_t door)
{
    const Reached& reached = _Reached[static_cast<size_t>(door)];
    const Side& across = _Sides[SideIndex(door, 1 - reached.From)];
    const int32_t cost = reached.Cost;

    for (size_t i = across.FirstLink; i < across.LastLink; i++)
    {
        Follow(door, cost, _Links[i]);
    }

    if (across.Area == _GoalArea)
    {
        Follow(door, cost, {_Goal, EndCost, GoalSide});
    }
}

void MCAreaSteps::Follow(int32_t door, int32_t cost, const Link& link)
{
    Reached& next = _Reached[static_cast<size_t>(link.Door)];
    const int32_t nextCost = cost + link.Cost;

    if (next.Search != _Search)
    {
        int32_t left = 0;

        if (link.Door != _Goal)
        {
            const std::array<int32_t, 2>& to = _AreaSectors[static_cast<size_t>(_GoalArea)];
            const std::array<int32_t, 2>& at = _DoorSectors[static_cast<size_t>(link.Door)];
            left = std::abs(to[0] - at[0]) + std::abs(to[1] - at[1]);
        }

        next = {_Search, true, link.Side, door, nextCost, left, 0};
        Put(++_QueueSize, {nextCost + left, link.Door});
        MoveUp(_QueueSize);
    }
    else if (nextCost < next.Cost)
    {
        next.Parent = door;
        next.From = link.Side;

        if (next.Queued)
        {
            next.Cost = nextCost;
            ChangeKey(SlotOf(link.Door), nextCost + next.Left);
        }
        else
        {
            PassOn(link.Door, link.Cost, link.Side, cost);
        }
    }
}

void MCAreaSteps::PassOn(int32_t door, int32_t linkCost, int32_t from, int32_t cost)
{
    Reached& reached = _Reached[static_cast<size_t>(door)];

    if (cost + linkCost >= reached.Cost)
    {
        return;
    }

    reached.Cost = cost + linkCost;

    if (reached.Queued)
    {
        // Original behaviour (EB-011): the door's number where the queue wants its slot.
        ChangeKey(static_cast<size_t>(door), reached.Cost + reached.Left);
        _QueueMixed = true;
        return;
    }

    const int32_t side = 1 - from;
    const Side& across = _Sides[SideIndex(door, side)];

    for (size_t i = across.FirstLink; i < across.LastLink; i++)
    {
        PassOnBy(door, side, _Links[i]);
    }

    if (across.Area == _GoalArea)
    {
        PassOnBy(door, side, {_Goal, EndCost, GoalSide});
    }
}

void MCAreaSteps::PassOnBy(int32_t door, int32_t side, const Link& link)
{
    Reached& next = _Reached[static_cast<size_t>(link.Door)];
    const int32_t cost = _Reached[static_cast<size_t>(door)].Cost;

    if (next.Search != _Search)
    {
        return;
    }

    if (next.Parent == door)
    {
        // Original behaviour (EB-012): this door's side, not the one the next is reached from.
        PassOn(link.Door, link.Cost, side, cost);
    }
    else if (cost + link.Cost < next.Cost)
    {
        next.Parent = door;
        next.From = link.Side;
        PassOn(link.Door, link.Cost, link.Side, cost);
    }
}

void MCAreaSteps::Put(size_t slot, const Queued& queued)
{
    _Queue[slot] = queued;
    _Reached[static_cast<size_t>(queued.Door)].Slot = slot;
}

void MCAreaSteps::MoveUp(size_t slot)
{
    const Queued moved = _Queue[slot];

    // Past one as near, too: of two, the last in comes out first.
    while (slot > 1 && moved.Key <= _Queue[slot / 2].Key)
    {
        Put(slot, _Queue[slot / 2]);
        slot /= 2;
    }

    Put(slot, moved);
}

void MCAreaSteps::MoveDown(size_t slot)
{
    const Queued moved = _Queue[slot];

    while (slot <= _QueueSize / 2)
    {
        size_t child = slot * 2;

        if (child < _QueueSize && _Queue[child + 1].Key < _Queue[child].Key)
        {
            child++;
        }

        if (moved.Key <= _Queue[child].Key)
        {
            break;
        }

        Put(slot, _Queue[child]);
        slot = child;
    }

    Put(slot, moved);
}

MCAreaSteps::Queued MCAreaSteps::TakeFirst()
{
    const Queued first = _Queue[1];
    _Queue[1] = _Queue[_QueueSize--];
    MoveDown(1);
    return first;
}

void MCAreaSteps::ChangeKey(size_t slot, int32_t key)
{
    const int32_t before = std::exchange(_Queue[slot].Key, key);

    if (before < key)
    {
        MoveDown(slot);
    }
    else if (key < before)
    {
        MoveUp(slot);
    }
}

size_t MCAreaSteps::SlotOf(int32_t door) const
{
    if (!_QueueMixed)
    {
        return _Reached[static_cast<size_t>(door)].Slot;
    }

    const auto last = _Queue.begin() + static_cast<std::ptrdiff_t>(_QueueSize) + 1;
    const auto found =
        std::find_if(_Queue.begin() + 1, last, [door](const Queued& queued) { return queued.Door == door; });
    // Original behaviour (EB-010): slot 0 for one that isn't there.
    return found != last ? static_cast<size_t>(found - _Queue.begin()) : 0;
}
