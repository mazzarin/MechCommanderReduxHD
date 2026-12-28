#pragma once

// Port-only (Redux HD): a laptop's touchpad heard while a key is held in a battle. Windows holds back a touchpad's taps
// and moves for a moment after a key (its "Touchpad sensitivity" setting), so that a palm on the pad doesn't click while
// one types: Space + tap (run), and every other order given with a key held, did nothing. On the battlefield the game asks
// Windows for the most sensitive setting for itself alone; the player's own is back in the menus, those over a battle
// too, and while a line of chat is typed. A maker's own driver (Synaptics on older laptops) doesn't listen: iface/MCTouchpadNotice.h's notice
// is for those.

#include <functional>

namespace MCTouchpadTaps
{
    /// <summary>
    /// How the system is told whether taps come through with a key held: called as it changes, with whether they
    /// should; it says whether the system has such a call, and isn't called again if not. None (the Mac): nothing is
    /// asked.
    /// </summary>
    void SetSystem(std::function<bool(bool)> let);

    /// <summary>
    /// Each frame: taps come through with a key held while <paramref name="onBattlefield"/> (a battle, no menu over it)
    /// and no text field has the keyboard.
    /// </summary>
    void Tend(bool onBattlefield);
}
