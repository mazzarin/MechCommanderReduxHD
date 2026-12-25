#include "stdafx.h"
#include "NumberField.h"

#include <string>

void NumberField::show(std::optional<int32_t> number, int32_t most)
{
    _most = most;
    _isShowing = true;
    const std::string text = number.has_value() ? std::to_string(*number) : std::string();
    CString shown;
    GetWindowText(shown);

    if (shown != text.c_str())
    {
        SetWindowText(text.c_str());
    }

    SetLimitText(static_cast<UINT>(std::to_string(most).size()));
    EnableWindow(number.has_value() ? TRUE : FALSE);
    _isShowing = false;
}

std::optional<int32_t> NumberField::typed()
{
    if (_isShowing)
    {
        return std::nullopt;
    }

    CString text;
    GetWindowText(text);
    // Digits alone, and no more than the most has.
    const int32_t number = std::atoi(text);

    if (number > _most)
    {
        show(_most, _most);
        SetSel(0, -1);
        return _most;
    }

    return number > 0 ? std::optional(number) : std::nullopt;
}

bool NumberField::lacksNumber() const
{
    CString text;
    GetWindowText(text);
    return IsWindowEnabled() != FALSE && std::atoi(text) <= 0;
}
