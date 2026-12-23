#pragma once

// Port-only (Redux HD): how long a guest's move orders take, for its match's report (main/MCTelemetry.h): from the click
// that gives one (as its order goes to the host) to the host's first update that answers it, and to the first of its
// units moving in this game. It only watches the orders, the updates and the units: nothing plays differently for it.
//
// Each order a pilot is given has a number, the same in the guest's game and the host's, and the host's updates name the
// number each unit is on: an order is answered when one of its units is on its number. Only an order next after the last
// one the host said is timed: with others still on their way (a second click, a queue), or the numbers apart (a unit
// taken over from a player who left), an answer could be another's. A unit on the move at the click doesn't say when it
// answered it, so only those standing are watched for their first step.

#include "lib/MCVector3D.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

class MCMover;

class MCOrderTimes
{
public:
    /// <summary>A unit an order goes to, and the order's number for its pilot.</summary>
    struct MCOrdered
    {
        std::shared_ptr<MCMover> Mover;
        int32_t OrderId = 0;
    };

    /// <summary>A move order of this guest's to <paramref name="units"/> went to the host.</summary>
    void Given(std::span<const MCOrdered> units);

    /// <summary>
    /// The host's update has <paramref name="mover"/> on order <paramref name="orderId"/> (0: on none, which says nothing).
    /// </summary>
    void Answered(const MCMover& mover, int32_t orderId);

    /// <summary>Looks for the first steps, once a frame: after the units have moved, before the host's updates are read.</summary>
    void Look();

private:
    /// <summary>A unit of an order being timed.</summary>
    struct MCUnit
    {
        std::weak_ptr<MCMover> Mover;
        int32_t OrderId = 0;
        /// <summary>Where it was at the click.</summary>
        MCVector3D From;
        /// <summary>It stood at the click, and its first step is still to come.</summary>
        bool Standing = false;
        /// <summary>The host has it on the order.</summary>
        bool Taken = false;
    };

    struct MCOrder
    {
        /// <summary>The click (MCPort::Milliseconds).</summary>
        uint32_t Given = 0;
        std::vector<MCUnit> Units;
        bool Answered = false;

        std::chrono::milliseconds Since() const;
        /// <summary>Whether there is nothing more to learn of it, or it has waited too long.</summary>
        bool Done() const;
    };

    std::vector<MCOrder> _Orders;
};
