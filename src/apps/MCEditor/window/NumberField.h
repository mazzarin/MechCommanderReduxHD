#pragma once

#include "window/WindowUi.h"

// Port-only (Redux HD): a box's field for how many there are of what's picked in its list, 1 to a most, as CountField is
// Windows'. What is typed counts as it's typed.

class NumberField
{
public:
    /// <summary>Takes the text field <paramref name="field"/>, digits alone from now on.</summary>
    void attach(Rml::Element& field) { _field = &field; }
    /// <summary>
    /// Shows <paramref name="number"/>, which may be <paramref name="most"/>; empty and not to be typed in for none.
    /// </summary>
    void show(std::optional<int32_t> number, int32_t most);
    /// <summary>
    /// The number in the field, once an event says it has <paramref name="text"/>: the most in place of more. None when
    /// it's empty or 0, or was so before the event.
    /// </summary>
    std::optional<int32_t> typed(const std::string& text);
    /// <summary>
    /// Whether it's empty or 0, where a number is to be: what its box closes with is the number before.
    /// </summary>
    bool lacksNumber() const;
    void takeKeys() { giveKeysTo(*_field); }

private:
    void put(const std::string& text);

    Rml::Element* _field = nullptr;
    int32_t _most = 1;
    bool _isOn = false;
    /// <summary>What it has in it.</summary>
    std::string _text;
};
