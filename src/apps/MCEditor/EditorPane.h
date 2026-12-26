#pragma once

/// <summary>
/// A window docked in the editor's frame: it can be dragged to another side, floated, sized or closed, and the frame
/// remembers where it was.
/// </summary>
class EditorPane : public CDockablePane
{
public:
    /// <summary>
    /// Makes the pane on <paramref name="frame"/>, called <paramref name="nameString"/>'s text and
    /// <paramref name="size"/> pixels at the standard scale, ready to dock at the frame's <paramref name="side"/>
    /// (CBRS_RIGHT and the like).
    /// </summary>
    BOOL create(CWnd& frame, UINT id, UINT nameString, const CSize& size, DWORD side = CBRS_RIGHT);

protected:
    /// <summary>The main frame's view, or null.</summary>
    static CView* activeView();
    /// <summary>Gives the keys to the map's view.</summary>
    static void focusMap();
    /// <summary>A caption as high as the theme's, or none where the pane has none.</summary>
    int GetCaptionHeight() const override;
    /// <summary>Handles ON_WM_ERASEBKGND(): nothing to erase; the paint covers the pane.</summary>
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    /// <summary>
    /// Handles ON_WM_LBUTTONDBLCLK(): nothing. MFC floats a pane double-clicked anywhere, which a second click on a
    /// picture did; its caption still does.
    /// </summary>
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);

    DECLARE_MESSAGE_MAP()
};
