#pragma once

// Port-only (Redux HD): the one-time notice that Windows has no driver for the graphics card. Windows then draws with
// its own basic driver, on the processor: Vulkan can't start, so the game has no HD art, and it runs slowly (25 Dec: a
// player's all-in-one at 20 frames a second, 10 ms of each 60 to 90 ms menu frame the game's). It shows over the main
// menu, or the room for a launcher's players, and never again once answered (PREFS "GraphicsDriverNoticeSeen").

#include <functional>
#include <string_view>

namespace MCDriverNotice
{
    /// <summary>The notice's words.</summary>
    inline constexpr std::string_view Eyebrow = "Graphics driver";
    inline constexpr std::string_view Text =
        "Windows has no driver for your graphics card, so the game runs slowly and without HD art. Windows Update or "
        "your PC maker's website should have the driver.";

    /// <summary>
    /// How the system says whether the graphics card's driver is missing: asked once a run at most, and only while the
    /// CPU draws. None (the Mac, the tests): the notice never shows.
    /// </summary>
    void SetProbe(std::function<bool()> missing);

    /// <summary>
    /// Each frame of the menus, in the notices' turn (MCMission): shows the notice if it was never seen, the CPU draws
    /// and the driver is missing, once the main menu or the room is free and no change of screens runs. Its OK is what
    /// makes it seen (PREFS saved).
    /// </summary>
    void Frame();
}
