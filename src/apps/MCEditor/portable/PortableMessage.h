#pragma once

// Where the messages the editor's core shows go without a window: the caller's handler, or the list of what was said.

#include "PortableString.h"

#include <functional>
#include <vector>

/// <summary>A message shown.</summary>
struct EditorMessage
{
    CString text;
    CString caption;
    UINT style = MB_OK;
};

/// <summary>Answers a message as its box would (IDOK, IDCANCEL, IDYES or IDNO).</summary>
using EditorMessageHandler = std::function<int(const EditorMessage& message)>;

/// <summary>
/// Sends the messages to <paramref name="handler"/>; without one they are only collected, each answered with the first
/// button of its box (OK, or Yes).
/// </summary>
void setEditorMessageHandler(EditorMessageHandler handler);
/// <summary>The messages shown since the last call, whether a handler answered them or not.</summary>
std::vector<EditorMessage> takeEditorMessages();

/// <summary>Shows <paramref name="text"/> with the buttons and icon of <paramref name="style"/> (MB_*).</summary>
/// <returns>The answer.</returns>
int showMessageBox(LPCSTR text, LPCSTR caption, UINT style);

/// <summary>MessageBoxA, which goes there too.</summary>
inline int portableMessageBox(HWND, LPCSTR text, LPCSTR caption, UINT style)
{
    return showMessageBox(text, caption, style);
}
#define MessageBoxA portableMessageBox
