#pragma once

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>

#include "platform/MCWindows1252.h"

/// <summary>The program's text <paramref name="id"/>, of its string table.</summary>
inline CString resourceText(UINT id)
{
    CString text;
    text.LoadString(id);
    return text;
}

/// <summary>A UTF-8 text of the mission's as the windows show it, in Windows-1252; as it is with a letter that hasn't.</summary>
inline CString shownText(const std::string& text)
{
    return MCWindows1252::BytesOf(text).value_or(text).c_str();
}

/// <summary><paramref name="number"/> as a box's field shows it: nothing for 0.</summary>
inline CString numberFieldText(int32_t number)
{
    return number > 0 ? std::to_string(number).c_str() : "";
}

/// <summary>
/// The number typed in a field, <paramref name="most"/> at most, also for more digits than a number here has; 0 for none.
/// As GetDlgItemInt reads one without a sign: the spaces before it, which a number copied from elsewhere can have, are
/// skipped, and it ends at the first that is no digit.
/// </summary>
inline int32_t typedNumber(const CString& typed, int32_t most)
{
    const std::string_view text = typed.GetString();
    const char* const end = text.data() + text.size();
    const char* const start = text.data() + (std::min)(text.find_first_not_of(" \t"), text.size());
    uint32_t number = 0;
    const std::from_chars_result read = std::from_chars(start, end, number);

    if (read.ec == std::errc::result_out_of_range)
    {
        return most;
    }

    return read.ec == std::errc() ? static_cast<int32_t>((std::min)(number, static_cast<uint32_t>(most))) : 0;
}

#ifndef MC_EDITOR_PORTABLE
/// <summary>What is typed in the field <paramref name="id"/> of <paramref name="dialog"/>, in UTF-8.</summary>
inline std::string typedText(const CWnd& dialog, int id)
{
    CString typed;
    dialog.GetDlgItemText(id, typed);
    return MCWindows1252::Utf8Of(typed.GetString());
}
#endif
