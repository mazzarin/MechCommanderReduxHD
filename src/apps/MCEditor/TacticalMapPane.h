#pragma once

#include "EditorPane.h"

class DreditorDoc;

/// <summary>The view message that centres the view on a tactical map point: wParam 1, lParam the point.</summary>
inline constexpr UINT WM_EDITOR_CENTRE_ON_TACTICAL = WM_USER + 259;

/// <summary>
/// The tactical map: the whole map in small (<see cref="EditorMap::drawTacticalMap"/>), as large as its pane allows,
/// with the part the view shows outlined. A click or a drag there scrolls the view to it.
/// </summary>
/// <remarks>Port-only (Redux HD): 1998's was a small dialog of its own.</remarks>
class TacticalMapPane : public EditorPane
{
public:
    /// <summary>Shows <paramref name="document"/>'s map.</summary>
    void setDocument(DreditorDoc* document);
    /// <summary>
    /// Takes <paramref name="rect"/> (tactical map pixels, its top-left moved 2 up and left) as the part of the map the
    /// view shows.
    /// </summary>
    void setViewRect(const RECT& rect);
    /// <summary>The map changed: draws it again.</summary>
    void refresh();

protected:
    /// <summary>Handles ON_WM_PAINT(): the map in the pane's middle, the outline over it.</summary>
    afx_msg void OnPaint();
    /// <summary>Handles ON_WM_SIZE().</summary>
    afx_msg void OnSize(UINT nType, int cx, int cy);
    /// <summary>Handle the left button: the view's outline follows the cursor while it is down.</summary>
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Draws the document's map into <see cref="_pixels"/>; false with no map to draw.</summary>
    bool drawMap();
    /// <summary>Where the map lies in the pane: as large as fits, its shape kept.</summary>
    CRect mapRect() const;
    /// <summary>Asks the view to centre on the map's point under <paramref name="point"/> of the pane.</summary>
    void centreOn(CPoint point);

    DreditorDoc* _document = nullptr;
    /// <summary>The part of the map the view shows, in tactical map pixels.</summary>
    CRect _viewRect = CRect(0, 0, 0, 0);
    /// <summary>The map drawn, a byte a pixel, and its size; drawn again when <see cref="_stale"/>.</summary>
    std::vector<uint8_t> _pixels;
    CSize _size = CSize(0, 0);
    bool _stale = true;
    /// <summary>The left button is down on the map.</summary>
    bool _dragging = false;
};

/// <summary>The tactical map the views keep up to date: the frame's pane, null without a frame.</summary>
extern TacticalMapPane* tacticalMap;
