#include "stdafx.h"
#include "TacticalMapPane.h"
#include "DreditorDoc.h"
#include "EditorMap.h"
#include "EditorPalette.h"
#include "EditorTheme.h"
#include "TacticalMapShape.h"

namespace
{
    /// <summary>The HD map is drawn over a tactical picture of a pixel a cell, twice this one's.</summary>
    constexpr int32_t HD_PIXELS = 2;
    /// <summary>The timer that starts the HD drawing, how long the map has been still by then, in milliseconds, and the
    /// message that one is done.</summary>
    constexpr UINT_PTR HD_TIMER = 0x4844;
    constexpr UINT HD_DELAY = 600;
    constexpr UINT WM_HD_MAP_DRAWN = WM_APP + 1;
}

TacticalMapPane* tacticalMap = nullptr;

BEGIN_MESSAGE_MAP(TacticalMapPane, EditorPane)
ON_WM_PAINT()
ON_WM_SIZE()
ON_WM_LBUTTONDOWN()
ON_WM_MOUSEMOVE()
ON_WM_LBUTTONUP()
ON_WM_TIMER()
ON_WM_DESTROY()
ON_MESSAGE(WM_HD_MAP_DRAWN, &TacticalMapPane::OnHdMapDrawn)
END_MESSAGE_MAP()

void TacticalMapPane::setDocument(DreditorDoc* document)
{
    _document = document;
    dropMap();
}

void TacticalMapPane::dropMap()
{
    _hd = {};
    _drawingDropped = _drawer.isBusy();
    refresh();
}

void TacticalMapPane::setViewRect(const RECT& rect)
{
    _viewRect = tacticalViewRect(rect);

    if (m_hWnd != nullptr)
    {
        Invalidate(FALSE);
    }
}

void TacticalMapPane::refresh()
{
    _hdStale = true;

    // The HD map stays until the next is drawn.
    if (_hd.pixels.empty())
    {
        _shownSize = CSize(0, 0);
    }

    if (m_hWnd != nullptr)
    {
        awaitHdMap();
        Invalidate(FALSE);
    }
}

void TacticalMapPane::awaitHdMap()
{
    // Each change starts the wait again.
    _hdAwaited = _document != nullptr && SetTimer(HD_TIMER, HD_DELAY, nullptr) != 0;
}

void TacticalMapPane::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent != HD_TIMER)
    {
        EditorPane::OnTimer(nIDEvent);
        return;
    }

    // Not in the middle of a drag, nor two at a time.
    if (::GetCapture() != nullptr || _drawer.isBusy())
    {
        return;
    }

    KillTimer(HD_TIMER);
    _hdAwaited = false;

    // A hidden pane waits until it's shown (OnPaint).
    if (!_hdStale || !IsWindowVisible() || !measureMap())
    {
        return;
    }

    _hdStale = false;
    std::expected<MCMapPictures::MCMapData, std::string> map = _document->mapNow();

    if (!map.has_value())
    {
        // The 1998 map shows in its place.
        TRACE("The HD tactical map: %s\n", map.error().c_str());
        _hd = {};
        _shownSize = CSize(0, 0);
        Invalidate(FALSE);
        return;
    }

    _drawer.start(std::move(*map), static_cast<LPCTSTR>(_document->tileTablePath()),
                  {_size.cx * HD_PIXELS, _size.cy * HD_PIXELS}, m_hWnd, WM_HD_MAP_DRAWN);
}

LRESULT TacticalMapPane::OnHdMapDrawn([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    HdMap drawn = _drawer.take();

    if (!std::exchange(_drawingDropped, false))
    {
        _hd = std::move(drawn);
        _shownSize = CSize(0, 0);
        Invalidate(FALSE);
    }

    return 0;
}

void TacticalMapPane::OnDestroy()
{
    _drawer.take();
    EditorPane::OnDestroy();
}

bool TacticalMapPane::measureMap()
{
    if (_document == nullptr || _document->map == nullptr)
    {
        return false;
    }

    _size = tacticalMapSize(*_document->map);
    return _size.cx > 0 && _size.cy > 0;
}

void TacticalMapPane::drawShown(HDC dc, const CSize& size)
{
    _shown.DeleteObject();
    _shown.Attach(CreateCompatibleBitmap(dc, size.cx, size.cy));
    const HDC memory = CreateCompatibleDC(dc);
    const HGDIOBJ oldBitmap = SelectObject(memory, _shown.GetSafeHandle());
    SetStretchBltMode(memory, HALFTONE);
    SetBrushOrgEx(memory, 0, 0, nullptr);

    if (!_hd.pixels.empty())
    {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = _hd.size.cx;
        info.bmiHeader.biHeight = -_hd.size.cy;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        StretchDIBits(memory, 0, 0, size.cx, size.cy, 0, 0, _hd.size.cx, _hd.size.cy, _hd.pixels.data(), &info,
                      DIB_RGB_COLORS, SRCCOPY);
    }
    else
    {
        // The editor's palette, with the size of this bitmap.
        std::vector<uint8_t> header(BITMAP_INFO_ALLOC_SIZE);
        std::memcpy(header.data(), editorPalette->bitmapInfo, header.size());
        auto* info = reinterpret_cast<BITMAPINFO*>(header.data());
        info->bmiHeader.biWidth = _size.cx;
        info->bmiHeader.biHeight = -_size.cy;
        info->bmiHeader.biSizeImage = 0;
        std::vector<uint8_t> pixels(static_cast<size_t>(_size.cx) * static_cast<size_t>(_size.cy),
                                    TACTICAL_CORNER_COLOR);
        _document->map->drawTacticalMap(pixels.data(), _size.cx, _size.cy,
                                        reinterpret_cast<const uint8_t*>(editorPalette->bitmapInfo->bmiColors));
        StretchDIBits(memory, 0, 0, size.cx, size.cy, 0, 0, _size.cx, _size.cy, pixels.data(), info, DIB_RGB_COLORS,
                      SRCCOPY);
    }

    SelectObject(memory, oldBitmap);
    DeleteDC(memory);
    _shownSize = size;
}

CRect TacticalMapPane::mapRect() const
{
    CRect client;
    GetClientRect(&client);
    const int margin = EditorTheme::get().scaled(TACTICAL_MARGIN);
    client.DeflateRect(margin, margin);
    return tacticalMapPlace(_size, client);
}

void TacticalMapPane::OnPaint()
{
    CPaintDC dc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(dc.GetSafeHdc(), client);
    fillRect(paint.dc(), client, EditorTheme::get().colors().pane);

    if (!measureMap())
    {
        return;
    }

    const CRect shown = mapRect();

    if (shown.IsRectEmpty())
    {
        return;
    }

    if (_hdStale && !_hdAwaited)
    {
        awaitHdMap();
    }

    if (_shownSize != shown.Size())
    {
        drawShown(dc.GetSafeHdc(), shown.Size());
    }

    CDC memory;
    memory.CreateCompatibleDC(&dc);
    CBitmap* const oldBitmap = memory.SelectObject(&_shown);
    BitBlt(paint.dc(), shown.left, shown.top, shown.Width(), shown.Height(), memory.GetSafeHdc(), 0, 0, SRCCOPY);
    memory.SelectObject(oldBitmap);

    // The outline, kept inside the map's square.
    const CRect outline = tacticalOutline(_viewRect, _size, shown);
    const int saved = SaveDC(paint.dc());
    IntersectClipRect(paint.dc(), shown.left, shown.top, shown.right, shown.bottom);
    const HGDIOBJ oldPen = SelectObject(paint.dc(), GetStockObject(DC_PEN));
    const HGDIOBJ oldBrush = SelectObject(paint.dc(), GetStockObject(NULL_BRUSH));
    SetDCPenColor(paint.dc(), TACTICAL_OUTLINE_COLOR);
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

    POINT target = tacticalTarget(point, _viewRect, _size, shown);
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
