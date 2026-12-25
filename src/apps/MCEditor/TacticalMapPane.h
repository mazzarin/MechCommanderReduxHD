#pragma once

#include "EditorPane.h"
#include "HdMapDrawer.h"

class DreditorDoc;

/// <summary>The view message that centres the view on a tactical map point: wParam 1, lParam the point.</summary>
inline constexpr UINT WM_EDITOR_CENTRE_ON_TACTICAL = WM_USER + 259;

/// <summary>
/// The tactical map: the whole map in small, as large as its pane allows, with the part the view shows outlined. A click
/// or a drag there scrolls the view to it. It is drawn as the game shows it in Redux HD, again a moment after each
/// change; until the first such drawing it is 1998's (<see cref="EditorMap::drawTacticalMap"/>).
/// </summary>
/// <remarks>Port-only (Redux HD): 1998's was a small dialog of its own.</remarks>
class TacticalMapPane : public EditorPane
{
public:
    /// <summary>Shows <paramref name="document"/>'s map.</summary>
    void setDocument(DreditorDoc* document);
    /// <summary>The document's map is about to be replaced: what was drawn of it goes.</summary>
    void dropMap();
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
    /// <summary>Handles ON_WM_TIMER(): the map has been still for a moment, so its HD drawing starts.</summary>
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    /// <summary>Handles ON_WM_DESTROY(): waits for the drawing under way.</summary>
    afx_msg void OnDestroy();
    /// <summary>Handles the drawer's message: shows what it drew.</summary>
    afx_msg LRESULT OnHdMapDrawn(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Takes the size of the document's map; false with no map to draw.</summary>
    bool measureMap();
    /// <summary>Draws the map, in HD once it has been, at <paramref name="size"/> into <see cref="_shown"/>.</summary>
    void drawShown(HDC dc, const CSize& size);
    /// <summary>Has the HD map drawn again once the map has been still for a moment.</summary>
    void awaitHdMap();
    /// <summary>Where the map lies in the pane: as large as fits, its shape kept.</summary>
    CRect mapRect() const;
    /// <summary>Asks the view to centre on the map's point under <paramref name="point"/> of the pane.</summary>
    void centreOn(CPoint point);

    DreditorDoc* _document = nullptr;
    /// <summary>The part of the map the view shows, in tactical map pixels.</summary>
    CRect _viewRect = CRect(0, 0, 0, 0);
    /// <summary>The map's size in tactical map pixels.</summary>
    CSize _size = CSize(0, 0);
    /// <summary>The map in HD, none before it's drawn; behind the map while <see cref="_hdStale"/>.</summary>
    HdMap _hd;
    HdMapDrawer _drawer;
    bool _hdStale = false;
    /// <summary>The timer that starts the next drawing runs.</summary>
    bool _hdAwaited = false;
    /// <summary>The drawing under way is of a map no longer shown.</summary>
    bool _drawingDropped = false;
    /// <summary>The map as the pane shows it, at the pane's size; no size when it's to be drawn again.</summary>
    CBitmap _shown;
    CSize _shownSize = CSize(0, 0);
    /// <summary>The left button is down on the map.</summary>
    bool _dragging = false;
};

/// <summary>The tactical map the views keep up to date: the frame's pane, null without a frame.</summary>
extern TacticalMapPane* tacticalMap;
