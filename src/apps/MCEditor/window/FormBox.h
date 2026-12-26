#pragma once

#include "window/WindowBox.h"

#include <functional>

// Port-only (Redux HD): a box of fields, choices and buttons, by their elements' ids.

/// <summary>
/// What is typed in a field as the editor keeps it, in Windows-1252: a question mark for a letter it hasn't, as Windows'
/// fields have.
/// </summary>
CString windowsText(const std::string& text);

/// <summary>Shows a box over the one it's asked in and waits for it; whether it was accepted.</summary>
using BoxRunner = std::function<bool(WindowBox& box)>;

class FormBox : public WindowBox
{
public:
    void opened(Rml::ElementDocument& document) final
    {
        _shown = &document;
        fill();
    }

protected:
    /// <summary>The box's document is made: puts in it what there is, and gives a field the keys.</summary>
    virtual void fill() = 0;

    Rml::Element& find(const char* id) const { return *_shown->GetElementById(id); }
    bool hasKeys(const char* id) const { return _shown->GetContext()->GetFocusElement() == &find(id); }
    /// <summary>Gives the field <paramref name="id"/> the keys, and picks all that is in it, as a box's first does.</summary>
    void takeKeys(const char* id) const;
    /// <summary>Has the element <paramref name="id"/> say <paramref name="text"/>.</summary>
    void say(const char* id, const CString& text) const { find(id).SetInnerRML(uiText(text)); }
    void enable(const char* id, bool isEnabled) const { find(id).SetClass("off", !isEnabled); }
    /// <summary>Whether the field <paramref name="id"/> can be typed in.</summary>
    void allow(const char* id, bool isAllowed) const;
    void hide(const char* id, bool isHidden) const { find(id).SetClass("hidden", isHidden); }

    /// <summary>Puts <paramref name="text"/> in a field that takes <paramref name="most"/> letters.</summary>
    void put(const char* id, const CString& text, size_t most) const;
    /// <summary>The same for one that takes any number.</summary>
    void put(const char* id, const CString& text) const;
    /// <summary>What is in a field, in UTF-8.</summary>
    std::string typed(const char* id) const;
    /// <summary>The same as the editor keeps a text (windowsText), with Windows' line ends.</summary>
    CString text(const char* id) const;
    /// <summary>Leaves only the digits of what a number's field has: for a change of it.</summary>
    void keepDigits(const char* id) const;

    /// <summary>Marks the radio button with the value <paramref name="chosen"/> of those <paramref name="act"/> takes.</summary>
    void choose(const char* act, std::optional<int32_t> chosen) const;

    /// <summary>Says why what's in the field <paramref name="id"/> can't be, and gives it the keys again.</summary>
    void refuse(const char* id, const CString& why) const;

private:
    Rml::ElementDocument* _shown = nullptr;
};

/// <summary>Whether <paramref name="key"/> takes away what's picked in a list: the Mac's Delete is a Backspace.</summary>
constexpr bool isDeleteKey(SDL_Keycode key)
{
    return key == SDLK_DELETE || key == SDLK_BACKSPACE;
}

/// <summary>Whether <paramref name="act"/> is a click on the element <paramref name="name"/>.</summary>
inline bool isClickOn(const UiAct& act, std::string_view name)
{
    return act.kind == Rml::EventId::Click && act.name == name;
}
