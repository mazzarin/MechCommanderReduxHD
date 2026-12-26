#pragma once

#include <vector>

// Port-only (Redux HD): the buttons of a message's box on the systems without MFC, from its style as Windows has it
// (EditorMessage.h). For the window's messages and their tests.

/// <summary>A button of a message's box.</summary>
struct MessageButton
{
    /// <summary>Its answer: IDOK, IDYES, IDNO or IDCANCEL.</summary>
    int answer = 0;
    const char* text = "";
    /// <summary>The Return key presses it.</summary>
    bool isEnter = false;
    /// <summary>The Escape key presses it.</summary>
    bool isEscape = false;
};

/// <summary>
/// The buttons of a box of <paramref name="style"/> (MB_OK, MB_OKCANCEL, MB_YESNO or MB_YESNOCANCEL), the first by the
/// right. As on Windows, Escape answers no question of yes or no: No may lose something, as the recovery copies. Return is
/// Yes, or No where the style has MB_DEFBUTTON2: there Yes loses something.
/// </summary>
inline std::vector<MessageButton> messageButtonsOf(UINT style)
{
    const UINT kind = style & MB_TYPEMASK;
    std::vector<MessageButton> buttons;

    if (kind == MB_YESNO || kind == MB_YESNOCANCEL)
    {
        const bool isNoFirst = (style & MB_DEFBUTTON2) != 0;
        buttons.push_back({.answer = IDYES, .text = "Yes", .isEnter = !isNoFirst});
        buttons.push_back({.answer = IDNO, .text = "No", .isEnter = isNoFirst});
    }
    else
    {
        buttons.push_back({.answer = IDOK, .text = "OK", .isEnter = true, .isEscape = kind == MB_OK});
    }

    if (kind == MB_YESNOCANCEL || kind == MB_OKCANCEL)
    {
        buttons.push_back({.answer = IDCANCEL, .text = "Cancel", .isEscape = true});
    }

    return buttons;
}
