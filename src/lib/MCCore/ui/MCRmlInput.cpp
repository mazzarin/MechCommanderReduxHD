#include "stdafx.h"
#include "ui/MCRmlInput.h"

namespace
{
    /// <summary>Whether the build is the Mac's, whose text boxes edit with Command.</summary>
    constexpr bool CommandEdits =
#ifdef __APPLE__
        true;
#else
        false;
#endif
}

std::optional<size_t> MCRmlInput::KeyAt(SDL_Keycode key)
{
    const auto found = std::ranges::find(Keys, key, &std::pair<SDL_Keycode, Rml::Input::KeyIdentifier>::first);
    return found != Keys.end() ? std::optional(static_cast<size_t>(found - Keys.begin())) : std::nullopt;
}

Rml::Input::KeyIdentifier MCRmlInput::KeyOf(SDL_Keycode key)
{
    const std::optional<size_t> at = KeyAt(key);
    return at.has_value() ? Keys[*at].second : Rml::Input::KI_UNKNOWN;
}

int MCRmlInput::ModifiersOf(SDL_Keymod modifiers)
{
    int state = 0;
    state |= (modifiers & SDL_KMOD_CTRL) != 0 ? Rml::Input::KM_CTRL : 0;
    state |= (modifiers & SDL_KMOD_SHIFT) != 0 ? Rml::Input::KM_SHIFT : 0;
    state |= (modifiers & SDL_KMOD_ALT) != 0 ? Rml::Input::KM_ALT : 0;
    state |= (modifiers & SDL_KMOD_GUI) != 0 ? Rml::Input::KM_META : 0;
    return state;
}

int MCRmlInput::TextBoxModifiers(Rml::Input::KeyIdentifier key, int modifiers)
{
    if (!CommandEdits || (modifiers & Rml::Input::KM_META) == 0 ||
        std::ranges::find(EditingKeys, key) == EditingKeys.end())
    {
        return modifiers;
    }

    return (modifiers & ~Rml::Input::KM_META) | Rml::Input::KM_CTRL;
}

int MCRmlInput::ButtonOf(uint8_t button)
{
    switch (button)
    {
        case SDL_BUTTON_LEFT:
            return 0;
        case SDL_BUTTON_RIGHT:
            return 1;
        case SDL_BUTTON_MIDDLE:
            return 2;
        default:
            return -1;
    }
}
