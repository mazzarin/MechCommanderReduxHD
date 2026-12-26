#include "stdafx.h"
#include "SearchBox.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

#include <string_view>

namespace
{
    /// <summary>The id of the text field in the box.</summary>
    constexpr UINT FIELD_ID = 1;
    // The layout, in pixels at the standard scale.
    constexpr int PADDING = 8;
    constexpr int GAP = 8;
    constexpr int ICON_SIZE = 16;
    constexpr int CORNER_RADIUS = 4;
    constexpr int CLEAR_SIZE = 20;
    constexpr int CLEAR_MARGIN = 4;
    /// <summary>The character Ctrl+Backspace types, which a text field would show as a box.</summary>
    constexpr WPARAM CTRL_BACKSPACE = 0x7f;
    /// <summary>The accent under a box that has the keys.</summary>
    constexpr int FOCUS_LINE = 2;

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }

    bool isDown(int key)
    {
        return GetKeyState(key) < 0;
    }

    /// <summary>Whether the key message <paramref name="message"/>, for a text field, is one of the frame's shortcuts.</summary>
    bool isFrameKey(const MSG& message)
    {
        // Alt+Backspace takes back what was typed, as Ctrl+Z does; to the frame it's the map's Undo.
        if (message.message == WM_SYSKEYDOWN || message.message == WM_SYSKEYUP || message.message == WM_SYSCHAR)
        {
            return message.wParam != VK_BACK;
        }

        if (message.message != WM_KEYDOWN)
        {
            return false;
        }

        if (message.wParam >= VK_F1 && message.wParam <= VK_F24)
        {
            return true;
        }

        // Ctrl with a letter, but those a text field takes itself, and Y: after a Ctrl+Z here, the map's Redo isn't what is
        // meant. (AltGr is Ctrl and Alt, and types a character.)
        constexpr std::string_view FIELD_LETTERS = "ACVXYZ";
        return isDown(VK_CONTROL) && !isDown(VK_MENU) && message.wParam >= 'A' && message.wParam <= 'Z' &&
               FIELD_LETTERS.find(static_cast<char>(message.wParam)) == std::string_view::npos;
    }
}

BEGIN_MESSAGE_MAP(SearchBox::Field, CEdit)
ON_WM_PAINT()
END_MESSAGE_MAP()

void SearchBox::Field::OnPaint()
{
    Default();

    if (GetWindowTextLength() > 0)
    {
        return;
    }

    // Windows' own hint is a grey that a dark field hides.
    HideCaret();
    CClientDC dc(this);
    CRect line;
    GetRect(&line);
    CFont* old = dc.SelectObject(&EditorTheme::get().font());
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(EditorTheme::get().colors().dimText);
    dc.DrawText(hint, line, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    dc.SelectObject(old);
    ShowCaret();
}

BEGIN_MESSAGE_MAP(SearchBox, CWnd)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_WM_SIZE()
ON_WM_CTLCOLOR()
ON_WM_LBUTTONDOWN()
ON_WM_MOUSEMOVE()
ON_WM_MOUSELEAVE()
ON_WM_SETCURSOR()
ON_EN_CHANGE(FIELD_ID, &SearchBox::OnTextChanged)
ON_EN_SETFOCUS(FIELD_ID, &SearchBox::OnFocusChanged)
ON_EN_KILLFOCUS(FIELD_ID, &SearchBox::OnFocusChanged)
END_MESSAGE_MAP()

BOOL SearchBox::create(CWnd& parent, UINT id, UINT hint, COLORREF ThemeColors::* ground, SearchBoxOwner& owner,
                       bool clears)
{
    _owner = &owner;
    _clears = clears;
    _ground = ground;
    _edit.hint.LoadString(hint);
    _field.CreateSolidBrush(EditorTheme::get().colors().field);
    const CString windowClass = AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW));

    if (!Create(windowClass, _edit.hint, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, CRect(0, 0, 0, 0),
                &parent, id) ||
        !_edit.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(0, 0, 0, 0), this, FIELD_ID))
    {
        return FALSE;
    }

    _edit.SetFont(&EditorTheme::get().font());
    _edit.SetMargins(0, 0);
    return TRUE;
}

CString SearchBox::text() const
{
    CString text;
    _edit.GetWindowText(text);
    return text;
}

void SearchBox::clear()
{
    if (_edit.GetWindowTextLength() > 0)
    {
        // It says so by itself, as a change typed does.
        _edit.SetWindowText("");
    }
}

void SearchBox::focus()
{
    _edit.SetFocus();
    _edit.SetSel(0, -1);
}

void SearchBox::themeChanged()
{
    _field.DeleteObject();
    _field.CreateSolidBrush(EditorTheme::get().colors().field);
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

BOOL SearchBox::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->hwnd != _edit.m_hWnd || pMsg->message < WM_KEYFIRST || pMsg->message > WM_KEYLAST || isFrameKey(*pMsg))
    {
        return CWnd::PreTranslateMessage(pMsg);
    }

    if ((pMsg->message == WM_KEYDOWN && _owner->searchKey(static_cast<UINT>(pMsg->wParam), isDown(VK_SHIFT))) ||
        (pMsg->message == WM_CHAR && pMsg->wParam == CTRL_BACKSPACE))
    {
        return TRUE;
    }

    // Not every Windows' text field selects its text itself.
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == 'A' && isDown(VK_CONTROL) && !isDown(VK_MENU))
    {
        _edit.SetSel(0, -1);
        return TRUE;
    }

    // The frame's shortcuts are plain letters, digits and arrows, so it isn't asked.
    TranslateMessage(pMsg);
    DispatchMessage(pMsg);
    return TRUE;
}

CRect SearchBox::clearRect() const
{
    CRect client;
    GetClientRect(&client);
    const int height = scaled(CLEAR_SIZE);
    const int width = _clears ? height : 0;
    return CRect(CPoint(client.right - scaled(CLEAR_MARGIN) - width, (client.Height() - height) / 2),
                 CSize(width, height));
}

bool SearchBox::isOnClear(CPoint point) const
{
    return !_empty && clearRect().PtInRect(point) != FALSE;
}

void SearchBox::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);

    if (_edit.m_hWnd == nullptr)
    {
        return;
    }

    TEXTMETRIC metrics;
    {
        CClientDC dc(this);
        CFont* old = dc.SelectObject(&EditorTheme::get().font());
        dc.GetTextMetrics(&metrics);
        dc.SelectObject(old);
    }

    const int left = scaled(PADDING) + scaled(ICON_SIZE) + scaled(GAP);
    const int right = clearRect().left - scaled(CLEAR_MARGIN);
    _edit.MoveWindow(left, (cy - metrics.tmHeight) / 2, (std::max)(0, right - left), metrics.tmHeight);
    Invalidate(FALSE);
}

BOOL SearchBox::OnEraseBkgnd([[maybe_unused]] CDC* pDC)
{
    return TRUE;
}

HBRUSH SearchBox::OnCtlColor(CDC* pDC, [[maybe_unused]] CWnd* pWnd, [[maybe_unused]] UINT nCtlColor)
{
    const ThemeColors& colors = EditorTheme::get().colors();
    pDC->SetTextColor(colors.text);
    pDC->SetBkColor(colors.field);
    return _field;
}

void SearchBox::OnPaint()
{
    CPaintDC paintDc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(paintDc.GetSafeHdc(), client);
    const HDC dc = paint.dc();
    const ThemeColors& colors = EditorTheme::get().colors();
    // The corners show what the box lies on.
    fillRect(dc, client, colors.*_ground);
    fillRounded(dc, client, scaled(CORNER_RADIUS), colors.field, colors.edge);

    if (isFocused())
    {
        // The accent follows the box's round corners.
        const int saved = SaveDC(dc);
        IntersectClipRect(dc, client.left, client.bottom - scaled(FOCUS_LINE), client.right, client.bottom);
        fillRounded(dc, client, scaled(CORNER_RADIUS), colors.accent, colors.accent);
        RestoreDC(dc, saved);
    }

    const CRect icon(CPoint(scaled(PADDING), (client.Height() - scaled(ICON_SIZE)) / 2),
                     CSize(scaled(ICON_SIZE), scaled(ICON_SIZE)));
    drawIcon(dc, EditorIcon::Search, icon, scaled(ICON_SIZE), colors.text);

    if (_clears && !_empty)
    {
        const CRect clear = clearRect();

        if (_clearHot)
        {
            fillRounded(dc, clear, scaled(CORNER_RADIUS), colors.hover, colors.edge);
        }

        drawIcon(dc, EditorIcon::Close, clear, scaled(ICON_SIZE), colors.text);
    }
}

void SearchBox::OnLButtonDown([[maybe_unused]] UINT nFlags, CPoint point)
{
    if (isOnClear(point))
    {
        clear();
    }

    _edit.SetFocus();
}

void SearchBox::OnMouseMove(UINT nFlags, CPoint point)
{
    if (const bool hot = isOnClear(point); hot != _clearHot)
    {
        _clearHot = hot;
        TRACKMOUSEEVENT track = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, m_hWnd, 0};
        TrackMouseEvent(&track);
        Invalidate(FALSE);
    }

    CWnd::OnMouseMove(nFlags, point);
}

void SearchBox::OnMouseLeave()
{
    _clearHot = false;
    Invalidate(FALSE);
    CWnd::OnMouseLeave();
}

BOOL SearchBox::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    CPoint cursor;
    GetCursorPos(&cursor);
    ScreenToClient(&cursor);

    // The text's cursor over the whole field but the cross.
    if (pWnd == this && !isOnClear(cursor))
    {
        ::SetCursor(::LoadCursor(nullptr, IDC_IBEAM));
        return TRUE;
    }

    return CWnd::OnSetCursor(pWnd, nHitTest, message);
}

void SearchBox::OnTextChanged()
{
    if (const bool empty = _edit.GetWindowTextLength() == 0; empty != _empty)
    {
        // The hint and the cross come or go.
        _empty = empty;
        _edit.Invalidate();
        Invalidate(FALSE);
    }

    _owner->searchChanged();
}

void SearchBox::OnFocusChanged()
{
    Invalidate(FALSE);
    _edit.Invalidate(FALSE);
}
