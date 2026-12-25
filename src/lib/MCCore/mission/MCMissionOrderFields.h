#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a unit's orders in a mission's text, its own or those an
// event gives it (mission/MCMissionFields.h says how).

#include "mission/MCMissionFields.h"

#include <cstdint>
#include <string_view>
#include <type_traits>

namespace MCMissionFields
{
    inline constexpr std::string_view TargetKey = "target";
    /// <summary>What a kind of orders goes to or keeps to.</summary>
    constexpr bool OrderMoves(MCUnitOrder order)
    {
        return order == MCUnitOrder::GoTo || order == MCUnitOrder::PatrolLoop || order == MCUnitOrder::PatrolLinear ||
               order == MCUnitOrder::DestroyStructure || order == MCUnitOrder::DestroyUnit;
    }

    constexpr bool OrderHasPath(MCUnitOrder order)
    {
        return order == MCUnitOrder::GoTo || order == MCUnitOrder::PatrolLoop || order == MCUnitOrder::PatrolLinear;
    }

    constexpr bool OrderHasUnit(MCUnitOrder order)
    {
        return order == MCUnitOrder::DestroyUnit || order == MCUnitOrder::Escort;
    }

    constexpr bool OrderHasBuilding(MCUnitOrder order)
    {
        return order == MCUnitOrder::Guard || order == MCUnitOrder::DestroyStructure;
    }

    constexpr bool OrderIsPatrol(MCUnitOrder order)
    {
        return order == MCUnitOrder::PatrolLoop || order == MCUnitOrder::PatrolLinear;
    }

    /// <summary>Whether a kind of orders has the unit fight, and so an engage radius, a tactic and a speed.</summary>
    constexpr bool OrderFights(MCUnitOrder order)
    {
        return order != MCUnitOrder::None && order != MCUnitOrder::Withdraw && order != MCUnitOrder::StartOver;
    }

    inline constexpr std::string_view UntilKey = "until";
    inline constexpr std::string_view DestroyedKey = "destroyed";
    inline constexpr std::string_view WallDestroyedKey = "wall destroyed";
    inline constexpr std::string_view CapturedKey = "captured";

    inline constexpr auto DescribeOrderEnd = [](auto& io, auto& end)
    {
        io.Number("seconds", end.Seconds, 1, MCMissionLimit::DelaySeconds);
        io.Flag("hit", end.Hit);
        io.Number("enemy within", end.EnemyWithin, 1, MCMissionLimit::EngageMost);
        io.Number("damaged to", end.DamagedTo, 1, MCMissionLimit::Percent);
        io.Text(DestroyedKey, end.Destroyed, MCNeed::May, MCMissionLimit::Name);
        io.Cell(WallDestroyedKey, end.WallDestroyed);
        io.Text(CapturedKey, end.Captured, MCNeed::May, MCMissionLimit::Name);
    };

    inline constexpr auto DescribeOrders = [](auto& io, auto& orders)
    {
        DescribeKind(io, "do", orders.Do, MCMissionWords::Orders, MCNeed::Must);

        if (orders.Do == MCUnitOrder::StartOver)
        {
            return;
        }

        io.Thing(UntilKey, orders.Until, DescribeOrderEnd);

        if (!OrderFights(orders.Do))
        {
            return;
        }

        if (OrderIsPatrol(orders.Do))
        {
            io.Number("rounds", orders.Rounds, 0, MCMissionLimit::Rounds);
        }

        if (OrderHasPath(orders.Do))
        {
            io.Cells("path", orders.Path, MCMissionLimit::Path);
        }

        if (OrderHasUnit(orders.Do) || OrderHasBuilding(orders.Do))
        {
            io.Text(TargetKey, orders.Target, MCNeed::May, MCMissionLimit::Name);
        }

        if (orders.Do == MCUnitOrder::DestroyStructure)
        {
            io.Cell("wall", orders.Wall);
        }

        if (orders.Do == MCUnitOrder::Escort)
        {
            io.Word("direction", orders.Direction, MCMissionWords::Directions, MCNeed::May);
        }

        constexpr int32_t EngageStart = MCEngageRadii[1];
        io.WordOrNumber("engage", orders.Engage, MCMissionWords::Engages, MCEngageRadii, MCMissionLimit::EngageMost,
                        EngageStart);
        io.Word("tactic", orders.Tactic, MCMissionWords::Tactics, MCNeed::May);
        int32_t speed = orders.Run ? 1 : 0;
        io.Word("speed", speed, MCMissionWords::Speeds, MCNeed::May);

        if constexpr (!std::is_const_v<std::remove_reference_t<decltype(orders)>>)
        {
            orders.Run = speed != 0;
        }

        if (OrderMoves(orders.Do) || orders.Do == MCUnitOrder::Escort)
        {
            io.Flag("move and fire", orders.MoveAndFire);
        }

        if (OrderMoves(orders.Do))
        {
            io.Number("delay", orders.Delay, 0, MCMissionLimit::DelaySeconds);
        }
    };
}
