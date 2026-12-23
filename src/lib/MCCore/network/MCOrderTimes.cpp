#include "stdafx.h"
#include "network/MCOrderTimes.h"
#include "main/MCTelemetry.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCTacOrderQueue.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
    /// <summary>An order still waited on after this long is given up: never answered, or its units have nowhere to go.</summary>
    constexpr std::chrono::milliseconds LongestWait{30000};
    /// <summary>
    /// How far (world units) a unit's place changes to be a step: about a hundredth of a metre, less than a walking
    /// 'Mech goes in a frame. A unit standing in a guest's game stays exactly where it is.
    /// </summary>
    constexpr float LeastStep = 0.03f;

    /// <summary>Whether <paramref name="mover"/> stands still: a guest's units move by their velocity alone.</summary>
    bool StandsStill(MCMover& mover)
    {
        const MCVector3D velocity = mover.GetVelocity();
        return velocity.X == 0.0f && velocity.Y == 0.0f;
    }
}

auto MCOrderTimes::MCOrder::Since() const -> std::chrono::milliseconds
{
    return std::chrono::milliseconds(MCPort::Milliseconds() - Given);
}

auto MCOrderTimes::MCOrder::Done() const -> bool
{
    const bool awaited = std::ranges::any_of(Units, [this](const MCUnit& unit)
                                             { return !unit.Mover.expired() && (!Answered || unit.Standing); });
    return !awaited || Since() > LongestWait;
}

auto MCOrderTimes::Given(std::span<const MCOrdered> units) -> void
{
    MCOrder order{.Given = MCPort::Milliseconds()};

    for (const MCOrdered& unit : units)
    {
        const std::shared_ptr<MCMechWarrior> pilot = unit.Mover->GetPilot();

        if (pilot != nullptr && unit.OrderId == NextTacOrderIdAfter(pilot->LastTacOrderId))
        {
            order.Units.push_back({.Mover = unit.Mover,
                                   .OrderId = unit.OrderId,
                                   .From = unit.Mover->GetPosition(),
                                   .Standing = StandsStill(*unit.Mover)});
        }
    }

    if (!order.Units.empty())
    {
        _Orders.push_back(std::move(order));
    }
}

auto MCOrderTimes::Answered(const MCMover& mover, int32_t orderId) -> void
{
    if (orderId == 0)
    {
        return;
    }

    for (MCOrder& order : _Orders)
    {
        // On a later order: what it does from here is that one's.
        std::erase_if(order.Units, [&](const MCUnit& unit)
                      { return unit.Mover.lock().get() == &mover && CompareTacOrderId(orderId, unit.OrderId) > 0; });

        for (MCUnit& unit : order.Units)
        {
            if (unit.OrderId != orderId || unit.Mover.lock().get() != &mover)
            {
                continue;
            }

            unit.Taken = true;

            if (!std::exchange(order.Answered, true))
            {
                MCTelemetry::OrderAnswered(order.Since());
            }
        }
    }
}

auto MCOrderTimes::Look() -> void
{
    for (MCOrder& order : _Orders)
    {
        for (MCUnit& unit : order.Units)
        {
            const std::shared_ptr<MCMover> mover = unit.Mover.lock();

            if (!unit.Standing || mover == nullptr)
            {
                continue;
            }

            const MCVector3D at = mover->GetPosition();

            if (std::hypot(at.X - unit.From.X, at.Y - unit.From.Y) < LeastStep)
            {
                continue;
            }

            unit.Standing = false;

            // Before its answer the step is an earlier order's.
            if (unit.Taken)
            {
                MCTelemetry::OrderMoved(order.Since());
                std::ranges::for_each(order.Units, [](MCUnit& other) { other.Standing = false; });
                break;
            }
        }
    }

    std::erase_if(_Orders, [](const MCOrder& order) { return order.Done(); });
}
