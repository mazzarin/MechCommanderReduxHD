#pragma once

// Port-only (Redux HD): a laptop's touchpad heard while a key is held in a battle. Windows holds back a touchpad's taps
// and moves for a moment after a key (its "Touchpad sensitivity" setting), so that a palm on the pad doesn't click while
// one types: Space + tap (run), and every other order given with a key held, did nothing. In a battle the game asks
// Windows for the most sensitive setting for itself alone; the player's own is back as the battle ends, or while a line
// of chat is typed. A maker's own driver (Synaptics on older laptops) doesn't listen: iface/MCTouchpadNotice.h's notice
// is for those.

#include <functional>

namespace MCTouchpadTaps
{
    /// <summary>
    /// How the system is told whether taps come through with a key held: called as it changes, with whether they
    /// should; it says whether it could, and isn't called again once it couldn't. None (the Mac, a Windows before 11):
    /// nothing is asked.
    /// </summary>
    void SetSystem(std::function<bool(bool)> let);

    /// <summary>
    /// Each frame: taps come through with a key held while <paramref name="inBattle"/> and no text field has the
    /// keyboard.
    /// </summary>
    void Tend(bool inBattle);
}
