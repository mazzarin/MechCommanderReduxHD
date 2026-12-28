#include "stdafx.h"
#include "iface/MCTouchpadTaps.h"

#include "platform/MCInput.h"

#include <utility>

namespace
{
    /// <summary>How the system is told (<see cref="MCTouchpadTaps::SetSystem"/>).</summary>
    std::function<bool(bool)> Let;
    /// <summary>What it was last told: at first, nothing, the player's own setting in force.</summary>
    bool Through = false;
}

void MCTouchpadTaps::SetSystem(std::function<bool(bool)> let)
{
    Let = std::move(let);
    Through = false;
}

void MCTouchpadTaps::Tend(bool onBattlefield)
{
    const bool through = onBattlefield && !MCInput::TakesText();

    if (Let == nullptr || through == Through)
    {
        return;
    }

    Through = through;

    if (!Let(through))
    {
        Let = nullptr;
    }
}
