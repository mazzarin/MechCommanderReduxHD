#include "stdafx.h"
#include "QuietSave.h"
#include "DialogTheme.h"
#include "resource.h"

#include <optional>
#include <utility>
#include <vector>

namespace
{
    /// <summary>The saves that say nothing alive.</summary>
    int32_t quietSaves = 0;

    struct KeptMessage
    {
        CString text;
        CString caption;
        UINT style = MB_OK;
    };

    /// <summary>What was said since <see cref="SayAfter"/> began its work; none while it does none.</summary>
    std::optional<std::vector<KeptMessage>> keptMessages;

    void showKeptMessages()
    {
        const auto kept = std::exchange(keptMessages, std::nullopt).value_or(std::vector<KeptMessage>());

        for (const KeptMessage& message : kept)
        {
            showMessageBox(message.text, message.caption, message.style);
        }
    }
}

void SayOfSave(const CString& text)
{
    if (quietSaves > 0)
    {
        return;
    }

    CString caption;
    caption.LoadString(IDS_MCEDITOR);
    ShowOfSave(text, caption, MB_OK);
}

void ShowOfSave(const CString& text, const CString& caption, UINT style)
{
    if (keptMessages.has_value())
    {
        keptMessages->push_back({.text = text, .caption = caption, .style = style});
        return;
    }

    showMessageBox(text, caption, style);
}

bool SayAfter(const std::function<bool()>& work)
{
    // Part of a longer work, which says it all.
    if (keptMessages.has_value())
    {
        return work();
    }

    keptMessages.emplace();
    bool isDone = false;

    try
    {
        isDone = work();
    }
    catch (...)
    {
        showKeptMessages();
        throw;
    }

    showKeptMessages();
    return isDone;
}

QuietSave::QuietSave()
{
    quietSaves++;
}

QuietSave::~QuietSave()
{
    quietSaves--;
}
