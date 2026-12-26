#pragma once

#include <RmlUi/Core/Input.h>

#include <array>
#include <optional>
#include <utility>

// Port-only (Redux HD): SDL's keys and buttons as RmlUi names them, for the menus (ui/MCRmlLayer.h) and the map editor's
// windows.

namespace MCRmlInput
{
    /// <summary>SDL's keys the menus use, as RmlUi names them (the rest are the game's).</summary>
    inline constexpr std::array<std::pair<SDL_Keycode, Rml::Input::KeyIdentifier>, 26> Keys = {{
        {SDLK_UP, Rml::Input::KI_UP},
        {SDLK_DOWN, Rml::Input::KI_DOWN},
        {SDLK_LEFT, Rml::Input::KI_LEFT},
        {SDLK_RIGHT, Rml::Input::KI_RIGHT},
        {SDLK_RETURN, Rml::Input::KI_RETURN},
        {SDLK_KP_ENTER, Rml::Input::KI_NUMPADENTER},
        {SDLK_ESCAPE, Rml::Input::KI_ESCAPE},
        {SDLK_TAB, Rml::Input::KI_TAB},
        {SDLK_BACKSPACE, Rml::Input::KI_BACK},
        {SDLK_DELETE, Rml::Input::KI_DELETE},
        {SDLK_HOME, Rml::Input::KI_HOME},
        {SDLK_END, Rml::Input::KI_END},
        {SDLK_PAGEUP, Rml::Input::KI_PRIOR},
        {SDLK_PAGEDOWN, Rml::Input::KI_NEXT},
        {SDLK_SPACE, Rml::Input::KI_SPACE},
        {SDLK_Q, Rml::Input::KI_Q},
        {SDLK_E, Rml::Input::KI_E},
        {SDLK_M, Rml::Input::KI_M},
        {SDLK_A, Rml::Input::KI_A},
        {SDLK_C, Rml::Input::KI_C},
        {SDLK_V, Rml::Input::KI_V},
        {SDLK_X, Rml::Input::KI_X},
        {SDLK_Z, Rml::Input::KI_Z},
        // DEPLOY's groups (SPEC-menus.md's cards): the unit the ring shows sent to group 1, 2 or 3, or one held while
        // the right button sends a unit there.
        {SDLK_1, Rml::Input::KI_1},
        {SDLK_2, Rml::Input::KI_2},
        {SDLK_3, Rml::Input::KI_3},
    }};

    /// <summary>A text box's editing keys, RmlUi's with Control: select all, copy, cut and paste.</summary>
    inline constexpr std::array<Rml::Input::KeyIdentifier, 4> EditingKeys = {Rml::Input::KI_A, Rml::Input::KI_C,
                                                                             Rml::Input::KI_X, Rml::Input::KI_V};

    /// <summary>Where SDL's key <paramref name="key"/> is in <see cref="Keys"/>; none for a key the menus don't use.</summary>
    std::optional<size_t> KeyAt(SDL_Keycode key);
    Rml::Input::KeyIdentifier KeyOf(SDL_Keycode key);
    int ModifiersOf(SDL_Keymod modifiers);
    /// <summary>
    /// Port-only (Redux HD): the modifiers RmlUi gets for <paramref name="key"/> pressed in a text box with
    /// <paramref name="modifiers"/> held. On the Mac, Command with an editing key is sent as Control, which RmlUi's
    /// text box edits with (SDL's Mac menus have no Edit menu to take Command-V); Command stays itself with every
    /// other key, and out of a text box (the game's bindings).
    /// </summary>
    int TextBoxModifiers(Rml::Input::KeyIdentifier key, int modifiers);
    /// <summary>RmlUi's number for SDL's mouse button <paramref name="button"/> (left, right, middle); -1 for another.</summary>
    int ButtonOf(uint8_t button);
}
