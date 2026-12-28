#pragma once

// Port-only (Redux HD): a laptop's touchpad heard while a key is held in a battle. Windows holds back a touchpad's taps
// and moves for a moment after a key (its "Touchpad sensitivity" setting), so that a palm on the pad doesn't click while
// one types: Space + tap (run), and every other order given with a key held, did nothing. On the battlefield the game asks
// Windows for the most sensitive setting for itself alone; the player's own is back in the menus, those over a battle
// too, and while a line of chat is typed. A maker's own driver (Synaptics on older laptops) doesn't listen: iface/MCTouchpadNotice.h's notice
// is for those.

#include <chrono>
#include <functional>

namespace MCTouchpadTaps
{
    using Clock = std::chrono::steady_clock;

    /// <summary>What the system did when told: took it, refused it, or has no such call.</summary>
    enum class MCAnswer
    {
        Taken,
        Refused,
        NoSuchCall,
    };

    /// <summary>How long until a system that refused is asked again.</summary>
    inline constexpr std::chrono::seconds AskAgainAfter{5};

    /// <summary>
    /// How the system is told whether taps come through with a key held: called as it changes, with whether they
    /// should. One with no such call isn't called again. None (the Mac): nothing is asked.
    /// </summary>
    void SetSystem(std::function<MCAnswer(bool)> let);

    /// <summary>
    /// Each frame: taps come through with a key held while <paramref name="onBattlefield"/> (a battle, no menu over it)
    /// and no text field has the keyboard.
    /// </summary>
    void Tend(bool onBattlefield, Clock::time_point now = Clock::now());
}
