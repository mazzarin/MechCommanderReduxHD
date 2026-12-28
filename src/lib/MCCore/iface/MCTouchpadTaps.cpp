#include "stdafx.h"
#include "iface/MCTouchpadTaps.h"

#include "platform/MCInput.h"

#include <utility>

namespace
{
    /// <summary>How the system is told (<see cref="MCTouchpadTaps::SetSystem"/>).</summary>
    std::function<MCTouchpadTaps::MCAnswer(bool)> Let;
    /// <summary>What it last took: at first, nothing, the player's own setting in force.</summary>
    bool Through = false;
    /// <summary>Not asked before this, once it refused.</summary>
    MCTouchpadTaps::Clock::time_point AskFrom;
}

void MCTouchpadTaps::SetSystem(std::function<MCAnswer(bool)> let)
{
    Let = std::move(let);
    Through = false;
    AskFrom = {};
}

void MCTouchpadTaps::Tend(bool onBattlefield, Clock::time_point now)
{
    const bool through = onBattlefield && !MCInput::TakesText();

    if (Let == nullptr || through == Through || now < AskFrom)
    {
        return;
    }

    switch (Let(through))
    {
        case MCAnswer::Taken:
            Through = through;
            break;
        case MCAnswer::Refused:
            AskFrom = now + AskAgainAfter;
            break;
        case MCAnswer::NoSuchCall:
            Let = nullptr;
            break;
    }
}
