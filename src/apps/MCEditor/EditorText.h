#pragma once

/// <summary>The program's text <paramref name="id"/>, of its string table.</summary>
inline CString resourceText(UINT id)
{
    CString text;
    text.LoadString(id);
    return text;
}
