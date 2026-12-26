#include "stdafx.h"
#include "EditorMessage.h"

#include <optional>
#include <utility>

namespace
{
#ifdef MC_EDITOR_PORTABLE
    bool areCollected = true;
#else
    bool areCollected = false;
#endif
    /// <summary>The messages not taken yet.</summary>
    std::vector<EditorMessage> messages;
    std::optional<int> nextAnswer;
}

void collectEditorMessages()
{
    areCollected = true;
}

bool areEditorMessagesCollected()
{
    return areCollected;
}

int collectEditorMessage(LPCSTR text, LPCSTR caption, UINT style)
{
    messages.push_back({text, caption, style});

    if (nextAnswer.has_value())
    {
        return *std::exchange(nextAnswer, std::nullopt);
    }

    const UINT buttons = style & MB_TYPEMASK;
    return buttons == MB_YESNO || buttons == MB_YESNOCANCEL ? IDYES : IDOK;
}

void answerNextEditorMessage(int answer)
{
    nextAnswer = answer;
}

std::vector<EditorMessage> takeEditorMessages()
{
    return std::exchange(messages, {});
}
