#include "PortableMessage.h"

#include <utility>

namespace
{
    /// <summary>What the caller answers messages with, or none.</summary>
    EditorMessageHandler messageHandler;
    /// <summary>The messages shown and not taken yet.</summary>
    std::vector<EditorMessage> messages;
}

void setEditorMessageHandler(EditorMessageHandler handler)
{
    messageHandler = std::move(handler);
}

std::vector<EditorMessage> takeEditorMessages()
{
    return std::exchange(messages, {});
}

int showMessageBox(LPCSTR text, LPCSTR caption, UINT style)
{
    const EditorMessage message{text, caption, style};
    messages.push_back(message);

    if (messageHandler)
    {
        return messageHandler(message);
    }

    const UINT buttons = style & MB_TYPEMASK;
    return buttons == MB_YESNO || buttons == MB_YESNOCANCEL ? IDYES : IDOK;
}
