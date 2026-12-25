#include "stdafx.h"
#include "TacticalMapPane.h"
#include "DreditorDoc.h"
#include "EditorMap.h"
#include "EditorPalette.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>The colour of the map's corners, which its diamond leaves.</summary>
    constexpr uint8_t BACKGROUND_COLOR = 0x10;
    /// <summary>The outline's colour, cyan.</summary>
    constexpr COLORREF OUTLINE_COLOR = RGB(0, 0xff, 0xff);
    /// <summary>A tile is 3 pixels; the map turned 45 degrees takes half as many each way.</summary>
    constexpr int32_t PIXELS_PER_TILE = 3;
    /// <summary>The bitmap's rows are a multiple of this many pixels.</summary>
    constexpr int32_t ROW_MULTIPLE = 4;
    /// <summary>A click centres the outline, a little off (the original's adjustment).</summary>
    constexpr CPoint CLICK_OFFSET(6, 8);
    /// <summary>The space around the map, in pixels at the standard scale.</summary>
    constexpr int MARGIN = 10;

    /// <summary>The bitmap's size along <paramref name="tiles"/> tiles.</summary>
    int32_t bitmapSize(int32_t tiles)
    {
        const int32_t size = tiles * PIXELS_PER_TILE >> 1;
        return (size + ROW_MULTIPLE - 1) / ROW_MULTIPLE * ROW_MULTIPLE;
    }
}

TacticalMapPane* tacticalMap = nullptr;

BEGIN_MESSAGE_MAP(TacticalMapPane, EditorPane)
ON_WM_PAINT()
ON_WM_SIZE()
ON_WM_LBUTTONDOWN()
ON_WM_MOUSEMOVE()
ON_WM_LBUTTONUP()
END_MESSAGE_MAP()

void TacticalMapPane::setDocument(DreditorDoc* document)
{
    _document = document;
    refresh();
}

void TacticalMapPane::setViewRect(const RECT& rect)
{
    _viewRect = rect;
    _viewRect.top -= 2;
    _viewRect.left -= 2;

    if (m_hWnd != nullptr)
    {
        Invalidate(FALSE);
    }
}

void TacticalMapPane::refresh()
{
    _stale = true;

    if (m_hWnd != nullptr)
    {
        Invalidate(FALSE);
    }
}

bool TacticalMapPane::drawMap()
{
    if (_document == nullptr || _document->map == nullptr)
    {
        return false;
    }

    if (_stale)
    {
        const EditorMap& map = *_document->map;
        _size = CSize(bitmapSize(map.maxRow + 1), bitmapSize(map.maxCol + 1));
        _pixels.assign(static_cast<size_t>(_size.cx) * static_cast<size_t>(_size.cy), BACKGROUND_COLOR);
        _document->map->drawTacticalMap(_pixels.data(), _size.cx, _size.cy,
                                        reinterpret_cast<const uint8_t*>(editorPalette->bitmapInfo->bmiColors));
        _stale = false;
    }

    return _size.cx > 0 && _size.cy > 0;
}

CRect TacticalMapPane::mapRect() const
{
    CRect client;
    GetClientRect(&client);
    const int margin = EditorTheme::get().scaled(MARGIN);
    client.DeflateRect(margin, margin);

    if (client.Width() <= 0 || client.Height() <= 0 || _size.cx <= 0 || _size.cy <= 0)
    {
        return CRect(0, 0, 0, 0);
    }

    // The side that runs out first sets the size.
    const bool wide = MulDiv(client.Width(), _size.cy, _size.cx) > client.Height();
    const CSize shown = wide ? CSize(MulDiv(client.Height(), _size.cx, _size.cy), client.Height())
                             : CSize(client.Width(), MulDiv(client.Width(), _size.cy, _size.cx));
    return CRect(CPoint(client.left + (client.Width() - shown.cx) / 2, client.top), shown);
}

void TacticalMapPane::OnPaint()
{
    CPaintDC dc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(dc.GetSafeHdc(), client);
    fillRect(paint.dc(), client, EditorTheme::get().colors().pane);

    if (!drawMap())
    {
        return;
    }

    const CRect shown = mapRect();

    if (shown.IsRectEmpty())
    {
        return;
    }

    // The editor's palette, with the size of this bitmap.
    std::vector<uint8_t> header(BITMAP_INFO_ALLOC_SIZE);
    std::memcpy(header.data(), editorPalette->bitmapInfo, header.size());
    auto* info = reinterpret_cast<BITMAPINFO*>(header.data());
    info->bmiHeader.biWidth = _size.cx;
    info->bmiHeader.biHeight = -_size.cy;
    info->bmiHeader.biSizeImage = 0;
    SetStretchBltMode(paint.dc(), HALFTONE);
    SetBrushOrgEx(paint.dc(), 0, 0, nullptr);
    StretchDIBits(paint.dc(), shown.left, shown.top, shown.Width(), shown.Height(), 0, 0, _size.cx, _size.cy,
                  _pixels.data(), info, DIB_RGB_COLORS, SRCCOPY);

    // The outline, kept inside the map's square.
    CRect outline(shown.left + MulDiv(_viewRect.left, shown.Width(), _size.cx),
                  shown.top + MulDiv(_viewRect.top, shown.Height(), _size.cy),
                  shown.left + MulDiv(_viewRect.right, shown.Width(), _size.cx),
                  shown.top + MulDiv(_viewRect.bottom, shown.Height(), _size.cy));
    const int saved = SaveDC(paint.dc());
    IntersectClipRect(paint.dc(), shown.left, shown.top, shown.right, shown.bottom);
    const HGDIOBJ oldPen = SelectObject(paint.dc(), GetStockObject(DC_PEN));
    const HGDIOBJ oldBrush = SelectObject(paint.dc(), GetStockObject(NULL_BRUSH));
    SetDCPenColor(paint.dc(), OUTLINE_COLOR);
    Rectangle(paint.dc(), outline.left, outline.top, outline.right, outline.bottom);
    SelectObject(paint.dc(), oldPen);
    SelectObject(paint.dc(), oldBrush);
    RestoreDC(paint.dc(), saved);
}

void TacticalMapPane::OnSize(UINT nType, int cx, int cy)
{
    EditorPane::OnSize(nType, cx, cy);
    Invalidate(FALSE);
}

void TacticalMapPane::centreOn(CPoint point)
{
    const CRect shown = mapRect();
    CView* view = activeView();

    if (shown.IsRectEmpty() || view == nullptr)
    {
        return;
    }

    POINT target = {MulDiv(point.x - shown.left, _size.cx, shown.Width()) + CLICK_OFFSET.x - _viewRect.Width() / 2,
                    MulDiv(point.y - shown.top, _size.cy, shown.Height()) + CLICK_OFFSET.y - _viewRect.Height() / 2};
    view->SendMessage(WM_EDITOR_CENTRE_ON_TACTICAL, 1, reinterpret_cast<LPARAM>(&target));
    view->UpdateWindow();
}

void TacticalMapPane::OnLButtonDown([[maybe_unused]] UINT nFlags, CPoint point)
{
    if (!mapRect().PtInRect(point))
    {
        return;
    }

    _dragging = true;
    SetCapture();
    centreOn(point);
}

void TacticalMapPane::OnMouseMove(UINT nFlags, CPoint point)
{
    if (_dragging && ::GetCapture() == m_hWnd)
    {
        centreOn(point);
        return;
    }

    _dragging = false;
    EditorPane::OnMouseMove(nFlags, point);
}

void TacticalMapPane::OnLButtonUp(UINT nFlags, CPoint point)
{
    if (!_dragging)
    {
        EditorPane::OnLButtonUp(nFlags, point);
        return;
    }

    _dragging = false;
    ReleaseCapture();

    // The keys work on the map again.
    if (CView* view = activeView(); view != nullptr)
    {
        view->SetFocus();
    }
}
