#include "stdafx.h"
#include "FindingText.h"

#include "EditorIcons.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>The sign's size, and the gap after it, in pixels at the standard scale.</summary>
    constexpr int SIGN_SIZE = 14;
    constexpr int SIGN_GAP = 5;
}

BEGIN_MESSAGE_MAP(FindingText, CStatic)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_MESSAGE(WM_SETTEXT, &FindingText::OnSetText)
END_MESSAGE_MAP()

void FindingText::show(const CString& text, FindingTone tone)
{
    _tone = tone;
    SetWindowText(text);
    Invalidate();
}

LRESULT FindingText::OnSetText(WPARAM wParam, LPARAM lParam)
{
    return ::DefWindowProc(m_hWnd, WM_SETTEXT, wParam, lParam);
}

BOOL FindingText::OnEraseBkgnd([[maybe_unused]] CDC* pDC)
{
    return TRUE;
}

void FindingText::OnPaint()
{
    const EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();
    CPaintDC dc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint buffer(dc.m_hDC, client);
    CDC& drawn = *CDC::FromHandle(buffer.dc());
    fillRect(buffer.dc(), client, colors.bar);
    CString text;
    GetWindowText(text);

    if (text.IsEmpty())
    {
        return;
    }

    CFont* before = drawn.SelectObject(GetFont());
    CRect line = client;

    if (_tone != FindingTone::Plain)
    {
        // Beside the first line's middle.
        const int size = theme.scaled(SIGN_SIZE);
        const int height = drawn.GetTextExtent(text).cy;
        const CRect sign(CPoint(client.left, client.top + (height - size) / 2), CSize(size, size));
        const bool isMistake = _tone == FindingTone::Mistake;
        drawIcon(buffer.dc(), isMistake ? EditorIcon::Stop : EditorIcon::Warning, sign, size,
                 isMistake ? colors.stop : colors.warning);
        line.left = sign.right + theme.scaled(SIGN_GAP);
    }

    drawn.SetBkMode(TRANSPARENT);
    drawn.SetTextColor(_tone == FindingTone::Warning ? colors.dimText : colors.text);
    drawn.DrawText(text, line, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS | DT_NOPREFIX);
    drawn.SelectObject(before);
}
