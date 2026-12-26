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
    std::function<void()> nextLook;
    std::function<int(const EditorMessage&)> shownBy;
}

void collectEditorMessages()
{
    areCollected = true;
}

void showEditorMessagesBy(std::function<int(const EditorMessage&)> show)
{
    shownBy = std::move(show);
}

bool areEditorMessagesCollected()
{
    return areCollected && !shownBy;
}

int collectEditorMessage(LPCSTR text, LPCSTR caption, UINT style)
{
    if (shownBy)
    {
        return shownBy({text, caption, style});
    }

    messages.push_back({text, caption, style});

    if (const std::function<void()> look = std::exchange(nextLook, nullptr); look)
    {
        look();
    }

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

void atNextEditorMessage(std::function<void()> look)
{
    nextLook = std::move(look);
}

std::vector<EditorMessage> takeEditorMessages()
{
    return std::exchange(messages, {});
}
