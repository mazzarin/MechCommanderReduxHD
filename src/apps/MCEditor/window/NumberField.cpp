#include "stdafx.h"
#include "window/NumberField.h"
#include "window/WindowNumbers.h"

#include <string>
#include <utility>

namespace
{
    constexpr char DISABLED[] = "disabled";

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

    const std::string before = std::exchange(_text, text);
    const std::string digits = digitsOf(text);

    // Counted without what a pasted number has between them: a comma would take the place of a digit.
    if (digits.size() > std::to_string(_most).size())
    {
        put(before);
        return std::nullopt;
    }

    put(digits);
    const int32_t number = wholeNumberOf(digits).value_or(0);

    if (number > _most)
    {
        put(std::to_string(_most));
        takeKeys();
        return _most;
    }

    return number > 0 ? std::optional(number) : std::nullopt;
}

bool NumberField::lacksNumber() const
{
    return _isOn && wholeNumberOf(_text).value_or(0) <= 0;
}
