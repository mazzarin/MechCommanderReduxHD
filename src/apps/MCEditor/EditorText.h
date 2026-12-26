#pragma once

#include <string>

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

#ifndef MC_EDITOR_PORTABLE
/// <summary>What is typed in the field <paramref name="id"/> of <paramref name="dialog"/>, in UTF-8.</summary>
inline std::string typedText(const CWnd& dialog, int id)
{
    CString typed;
    dialog.GetDlgItemText(id, typed);
    return MCWindows1252::Utf8Of(typed.GetString());
}
#endif
