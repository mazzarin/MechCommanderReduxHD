#pragma once

// Where the messages the editor's core shows go without a window: they are collected (EditorMessage.h).

#include "PortableString.h"
#include "../EditorMessage.h"

/// <summary>Shows <paramref name="text"/> with the buttons and icon of <paramref name="style"/> (MB_*).</summary>
/// <returns>The answer.</returns>
inline int showMessageBox(LPCSTR text, LPCSTR caption, UINT style)
{
    return collectEditorMessage(text, caption, style);
}

/// <summary>MessageBoxA, which goes there too.</summary>
inline int portableMessageBox(HWND, LPCSTR text, LPCSTR caption, UINT style)
{
    return showMessageBox(text, caption, style);
}
#define MessageBoxA portableMessageBox
