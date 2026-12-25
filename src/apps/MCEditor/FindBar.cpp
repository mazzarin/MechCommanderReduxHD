#include "stdafx.h"
#include "FindBar.h"
#include "DreditorDoc.h"
#include "DreditorView.h"
#include "EditorIcons.h"
#include "EditorTheme.h"
#include "ViewTools.h"

namespace
{
    constexpr UINT FIND_BAR_ID = 1;
    constexpr UINT BOX_ID = 1;
    // The layout, in pixels at the standard scale.
    constexpr int BAR_HEIGHT = 40;
    constexpr int CORNER_RADIUS = 6;
    constexpr int PADDING = 8;
    constexpr int GAP = 6;
    constexpr int BOX_WIDTH = 190;
    constexpr int COUNT_WIDTH = 52;
    constexpr int BUTTON_SIZE = 28;
    constexpr int BUTTON_RADIUS = 4;
    constexpr int ICON_SIZE = 16;
    /// <summary>The bar's place in the view, from its top and its right edge.</summary>
    constexpr int MARGIN_TOP = 10;
    constexpr int MARGIN_RIGHT = 16;

    /// <summary>What a button shows and its tool tip.</summary>
    struct ButtonLook
    {
        EditorIcon icon;
        UINT tip;
    };

    constexpr ButtonLook BUTTONS[] = {
        {EditorIcon::Previous, IDS_FIND_PREVIOUS},
        {EditorIcon::Next, IDS_FIND_NEXT},
        {EditorIcon::Close, IDS_FIND_CLOSE},
    };

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }
}

BEGIN_MESSAGE_MAP(FindBar, CWnd)
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_WM_LBUTTONDOWN()
ON_WM_MOUSEMOVE()
ON_WM_MOUSELEAVE()
ON_WM_SETCURSOR()
END_MESSAGE_MAP()

bool FindBar::open(DreditorView& view)
{
    if (_view == &view)
    {
        _box.focus();
        return true;
    }

    close();

    if (m_hWnd == nullptr)
    {
        CString name;
        name.LoadString(IDS_FIND);
        const CString windowClass = AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW));

        if (!Create(windowClass, name, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, CRect(0, 0, 0, 0), &view,
                    FIND_BAR_ID))
        {
            return false;
        }

        if (!_box.create(*this, BOX_ID, IDS_FIND, &ThemeColors::bar, *this, false))
        {
            DestroyWindow();
            return false;
        }

        EnableToolTips(TRUE);
    }
    else
    {
        SetParent(&view);
    }

    // The map is drawn round the bar, not under it.
    view.ModifyStyle(0, WS_CLIPCHILDREN);
    _view = &view;
    place();
    ShowWindow(SW_SHOWNA);
    _box.focus();
    searchChanged();
    return true;
}

void FindBar::close()
{
    if (!isOpen())
    {
        return;
    }

    DreditorView& view = *_view;
    const bool hadKeys = _box.isFocused();
    _view = nullptr;
    _find = MapFind();
    _hot.reset();
    ShowWindow(SW_HIDE);

    if (hadKeys)
    {
        view.SetFocus();
    }

    view.Invalidate();
}

CSize FindBar::layOut()
{
    CString widest;
    widest.LoadString(IDS_NO_MATCHES);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&EditorTheme::get().font());
    const int countWidth = (std::max)(scaled(COUNT_WIDTH), static_cast<int>(dc.GetTextExtent(widest).cx));
    dc.SelectObject(old);

    const int height = scaled(BAR_HEIGHT);
    const int gap = scaled(GAP);
    int x = scaled(PADDING);
    const int boxHeight = scaled(SearchBox::HEIGHT);
    _box.MoveWindow(x, (height - boxHeight) / 2, scaled(BOX_WIDTH), boxHeight);
    x += scaled(BOX_WIDTH) + gap;
    _count = CRect(x, 0, x + countWidth, height);
    x = _count.right + gap;
    const int buttonSize = scaled(BUTTON_SIZE);

    for (CRect& button : _buttons)
    {
        button = CRect(CPoint(x, (height - buttonSize) / 2), CSize(buttonSize, buttonSize));
        x = button.right + gap;
    }

    return {_buttons.back().right + scaled(PADDING), height};
}

void FindBar::place()
{
    if (!isOpen())
    {
        return;
    }

    const CSize size = layOut();
    CRect client;
    _view->GetClientRect(&client);
    // In a view narrower than the bar, its box stays in sight.
    const int left = (std::max)(0, static_cast<int>(client.right - size.cx) - scaled(MARGIN_RIGHT));
    SetWindowPos(&wndTop, left, scaled(MARGIN_TOP), size.cx, size.cy, SWP_NOACTIVATE);
    // The window takes the region over.
    const int corner = scaled(CORNER_RADIUS) * 2;
    SetWindowRgn(CreateRoundRectRgn(0, 0, size.cx + 1, size.cy + 1, corner, corner), TRUE);
    Invalidate(FALSE);
}

void FindBar::themeChanged()
{
    if (m_hWnd != nullptr)
    {
        _box.themeChanged();
        Invalidate(FALSE);
    }
}

void FindBar::update()
{
    auto* document = static_cast<DreditorDoc*>(_view->GetDocument());

    if (document->map != nullptr && _find.update(*document->map, document->mapState(), _view->viewPlace()))
    {
        // The count may be another.
        Invalidate(FALSE);
    }
}

void FindBar::drawMarks(const POINT& origin, HDC dc, const SIZE& size, int32_t zoom)
{
    if (isOpen())
    {
        update();
        _find.drawMarks(*static_cast<DreditorDoc*>(_view->GetDocument())->map, origin, dc, size, zoom);
    }
}

void FindBar::showFound()
{
    auto* document = static_cast<DreditorDoc*>(_view->GetDocument());

    if (const FoundPiece* found = _find.shown(); found != nullptr && document->map != nullptr)
    {
        if (std::optional<POINT> middle = MapFind::middleOf(*document->map, *found, _view->viewPlace().zoom);
            middle.has_value())
        {
            _view->centreOn(*middle);
        }
    }

    _view->Invalidate();
    Invalidate(FALSE);
}

void FindBar::searchChanged()
{
    if (!isOpen())
    {
        return;
    }

    CString typed = _box.text();
    typed.Trim();
    const std::optional<FoundPiece> before = _find.shown() != nullptr ? std::optional(*_find.shown()) : std::nullopt;
    _find.setText(typed);
    update();

    // Typing on doesn't move the map while the piece it shows still matches.
    if (const FoundPiece* found = _find.shown(); found != nullptr && before.has_value() && found->isSame(*before))
    {
        _view->Invalidate();
        Invalidate(FALSE);
        return;
    }

    showFound();
}

bool FindBar::searchKey(UINT key, bool shift)
{
    switch (key)
    {
        case VK_RETURN:
        {
            press(shift ? PREVIOUS : NEXT);
            return true;
        }

        case VK_UP:
        {
            press(PREVIOUS);
            return true;
        }

        case VK_DOWN:
        {
            press(NEXT);
            return true;
        }

        case VK_ESCAPE:
        {
            press(CLOSE);
            return true;
        }

        case VK_TAB:
        {
            _view->SetFocus();
            return true;
        }

        default:
            return false;
    }
}

void FindBar::press(Button button)
{
    if (button == CLOSE)
    {
        close();
    }
    else
    {
        step(button == NEXT ? 1 : -1);
    }
}

void FindBar::step(int32_t delta)
{
    update();
    _find.step(delta);
    showFound();
}

std::optional<FindBar::Button> FindBar::buttonAt(CPoint point) const
{
    const auto button =
        std::ranges::find_if(_buttons, [&](const CRect& rect) { return rect.PtInRect(point) != FALSE; });
    return button != _buttons.end() ? std::optional(static_cast<Button>(button - _buttons.begin())) : std::nullopt;
}

BOOL FindBar::OnEraseBkgnd([[maybe_unused]] CDC* pDC)
{
    return TRUE;
}

void FindBar::OnPaint()
{
    CPaintDC paintDc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(paintDc.GetSafeHdc(), client);
    EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();
    // The window's region cuts the corners.
    fillRect(paint.dc(), client, colors.edge);
    fillRounded(paint.dc(), client, scaled(CORNER_RADIUS), colors.bar, colors.edge);

    CDC& dc = *CDC::FromHandle(paint.dc());
    CFont* old = dc.SelectObject(&theme.font());
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(colors.dimText);
    CRect count = _count;
    dc.DrawText(_find.countText(), count, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc.SelectObject(old);

    for (size_t i = 0; i < _buttons.size(); i++)
    {
        const bool usable = i == CLOSE || _find.shown() != nullptr;

        if (usable && _hot == static_cast<Button>(i))
        {
            fillRounded(paint.dc(), _buttons[i], scaled(BUTTON_RADIUS), colors.hover, colors.edge);
        }

        drawIcon(paint.dc(), BUTTONS[i].icon, _buttons[i], scaled(ICON_SIZE),
                 usable ? colors.text : colors.disabledText);
    }
}

void FindBar::OnLButtonDown([[maybe_unused]] UINT nFlags, CPoint point)
{
    if (const std::optional<Button> button = buttonAt(point); button.has_value())
    {
        press(*button);
    }
}

void FindBar::OnMouseMove(UINT nFlags, CPoint point)
{
    if (const std::optional<Button> hot = buttonAt(point); hot != _hot)
    {
        _hot = hot;
        TRACKMOUSEEVENT track = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, m_hWnd, 0};
        TrackMouseEvent(&track);
        Invalidate(FALSE);
    }

    CWnd::OnMouseMove(nFlags, point);
}

void FindBar::OnMouseLeave()
{
    _hot.reset();
    Invalidate(FALSE);
    CWnd::OnMouseLeave();
}

BOOL FindBar::OnSetCursor(CWnd* pWnd, [[maybe_unused]] UINT nHitTest, [[maybe_unused]] UINT message)
{
    // The box sets its own.
    if (pWnd != this)
    {
        return FALSE;
    }

    ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
    return TRUE;
}

INT_PTR FindBar::OnToolHitTest(CPoint point, TOOLINFO* pTI) const
{
    const std::optional<Button> button = buttonAt(point);

    if (!button.has_value())
    {
        return -1;
    }

    const auto id = static_cast<INT_PTR>(*button) + 1;

    if (pTI != nullptr)
    {
        CString tip;
        tip.LoadString(BUTTONS[*button].tip);
        pTI->hwnd = m_hWnd;
        pTI->uId = static_cast<UINT_PTR>(id);
        pTI->rect = _buttons[*button];
        // MFC frees the text.
        pTI->lpszText = _strdup(tip);
    }

    return id;
}
