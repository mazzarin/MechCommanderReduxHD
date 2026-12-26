#include "stdafx.h"
#include "window/NumberField.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/Elements/ElementFormControlInput.h>

#include <string>

namespace
{
    constexpr char DISABLED[] = "disabled";
    constexpr char LONGEST[] = "maxlength";
}

void NumberField::put(const std::string& text)
{
    if (text != _text)
    {
        _text = text;
        _field->SetAttribute("value", text);
    }
}

void NumberField::show(std::optional<int32_t> number, int32_t most)
{
    _most = most;
    _isOn = number.has_value();
    _field->SetAttribute(LONGEST, static_cast<int>(std::to_string(most).size()));
    put(number.has_value() ? std::to_string(*number) : std::string());

    if (_isOn)
    {
        _field->RemoveAttribute(DISABLED);
    }
    else
    {
        // One that has the keys would keep them.
        _field->Blur();
        _field->SetAttribute(DISABLED, "");
    }
}

std::optional<int32_t> NumberField::typed(const std::string& text)
{
    if (text == _text)
    {
        return std::nullopt;
    }

    _text = text;
    const std::string digits = digitsOf(text);
    put(digits);
    // No more digits than the most has.
    const int32_t number = wholeNumberOf(digits).value_or(0);

    if (number > _most)
    {
        put(std::to_string(_most));

        if (auto* input = rmlui_dynamic_cast<Rml::ElementFormControlInput*>(_field); input != nullptr)
        {
            input->Select();
        }

        return _most;
    }

    return number > 0 ? std::optional(number) : std::nullopt;
}

bool NumberField::lacksNumber() const
{
    return _isOn && wholeNumberOf(_text).value_or(0) <= 0;
}
