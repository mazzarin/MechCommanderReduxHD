#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a unit's orders in a mission's text, its own or those an
// event gives it (mission/MCMissionFields.h says how).

#include "mission/MCMissionFields.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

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

        if (orders.Do == MCUnitOrder::DestroyUnit)
        {
            io.Flag("any enemy", orders.AnyEnemy);
        }

        if (orders.Do == MCUnitOrder::Escort)
        {
            io.WordOrNumber("direction", orders.Direction, MCMissionWords::Directions, MCEscortDirection::Sides,
                            MCEscortDirection::Most);
        }

        constexpr int32_t EngageStart = MCEngageRadii[1];
        io.WordOrNumber("engage", orders.Engage, MCMissionWords::Engages, MCEngageRadii, MCMissionLimit::EngageMost,
                        EngageStart);
        io.Number("chase", orders.Chase, MCMissionLimit::ChaseLeast, MCMissionLimit::EngageMost);
        io.Number("least value", orders.LeastValue, 1, MCMissionLimit::TargetValue);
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

    /// <summary>
    /// Notes what lists of orders say that can't be: a name that is nothing's, a unit about itself, an order after one
    /// that never ends.
    /// </summary>
    class MCOrderChecks : protected MCNameChecks
    {
    protected:
        using MCNameChecks::MCNameChecks;

        /// <summary>
        /// The checks of <paramref name="orders"/>, each at its own of <paramref name="paths"/>, which
        /// <paramref name="units"/> are given; <paramref name="who"/> begins each mistake.
        /// </summary>
        void OrderList(std::string_view who, std::span<const std::string> units,
                       const std::vector<std::reference_wrapper<const MCMissionOrders>>& orders,
                       const std::vector<std::string>& paths)
        {
            for (size_t i = 0; i < orders.size(); i++)
            {
                const MCMissionOrders& one = orders[i];
                Orders(who, units, one, paths[i], i);

                if (i + 1 < orders.size() && !one.Ends())
                {
                    Note(paths[i],
                         std::format("{}{} never ends, so the orders after it are never done; give it an {}", who,
                                     Quoted(MCMissionWords::Orders[static_cast<size_t>(one.Do)]), Quoted(UntilKey)));
                }
            }
        }

    private:
        void Orders(std::string_view who, std::span<const std::string> units, const MCMissionOrders& orders,
                    const std::string& path, size_t place)
        {
            const std::string target = std::format("{}/{}", path, TargetKey);
            const std::string_view word = MCMissionWords::Orders[static_cast<size_t>(orders.Do)];
            const auto isOneOfThem = [&units](const std::string& name) { return std::ranges::contains(units, name); };

            if (orders.Do == MCUnitOrder::StartOver && place == 0)
            {
                Note(path, std::format("{}{} needs orders before it to start again", who, Quoted(word)));
            }

            const std::string until = std::format("{}/{}", path, UntilKey);
            Thing(std::format("{}/{}", until, DestroyedKey), orders.Until.Destroyed);
            Thing(std::format("{}/{}", until, CapturedKey), orders.Until.Captured);

            if (isOneOfThem(orders.Until.Destroyed) || isOneOfThem(orders.Until.Captured))
            {
                Note(until, std::format("{}a unit's orders can't wait for its own end", who));
            }

            if (orders.Until.WallDestroyed.has_value() && !orders.Until.Destroyed.empty())
            {
                Note(until, std::format("{}{} and {} can't both be given", who, Quoted(DestroyedKey),
                                        Quoted(WallDestroyedKey)));
            }

            if (_reading.Places.contains(until) && orders.Until == MCOrderEnd{})
            {
                Note(until, std::format("{}{} says nothing to wait for", who, Quoted(UntilKey)));
            }

            if (OrderHasPath(orders.Do) && orders.Path.empty())
            {
                Note(path, std::format("{}{} needs a \"path\"", who, Quoted(word)));
            }

            if (isOneOfThem(orders.Target))
            {
                Note(target, std::format("{}a unit can't be its own target", who));
            }
            else if (OrderHasUnit(orders.Do))
            {
                Unit(target, orders.Target);
            }
            else if (OrderHasBuilding(orders.Do))
            {
                Building(target, orders.Target);
            }

            if (orders.Wall.has_value() && !orders.Target.empty())
            {
                Note(path, std::format("{}a \"target\" and a \"wall\" can't both be given", who));
            }
        }
    };
}
