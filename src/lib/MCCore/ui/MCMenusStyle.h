#pragma once
// Port-only (Redux HD; SPEC-menus.md's INTERFACE STYLE): the menus' style, CLASSIC (0.7.3's) or MODERN (the remade), for
// the screens drawn in both: the room with its CHOOSE MAP and CHOOSE CAMPAIGN, BRIEFING, PURCHASING and the 'MECH BAY.
// Apart from the battle's (iface/MCInterfaceTypes.h), which is CLASSIC alone. F7, or each bar's small button, switches
// them where they stand, at once, with all they hold (MCRmlScreen::Restyle); the choice is kept in PREFS.CFG.

#include "iface/MCInterfaceTypes.h"

#include <SDL3/SDL_keycode.h>

/// <summary>PREFS "MenusStyle": 0 CLASSIC, 1 MODERN. Players start in CLASSIC.</summary>
extern int GMenusStyle;

namespace MCMenusStyle
{
    /// <summary>The key that switches: one no menu, text box or battle binding uses.</summary>
    inline constexpr SDL_Keycode Key = SDLK_F7;
    /// <summary>The key as a hint names it.</summary>
    inline constexpr const char* KeyName = "F7";
    /// <summary>What it does in MODERN, for its hint.</summary>
    inline constexpr const char* ClassicWord = "Classic";
    /// <summary>The id of the small button that does as the key does, in a document that has one.</summary>
    inline constexpr const char* ButtonId = "style-button";

    MCInterfaceStyle Now();
    bool Classic();

    /// <summary>
    /// The player's switch, done on the next frame (a button's press is still being handled by the document that goes):
    /// nothing unless every menu screen shown has both styles and nothing is held half done (a dialog, a drag). Pressed as
    /// screens change, or while a co-op guest's order waits for the host's answer, it is done when that ends.
    /// </summary>
    void Press();
    /// <summary>The switch asked for made (the menus' frame, before the screens').</summary>
    void Tend();
}
