#pragma once

/// <summary>
/// Paints MFC's bars, menus and panes (its Feature Pack's) flat and in the editor's colours
/// (<see cref="EditorTheme"/>).
/// </summary>
class EditorVisualManager : public CMFCVisualManagerOfficeXP
{
    DECLARE_DYNCREATE(EditorVisualManager)

public:
    /// <summary>Gives MFC's shared colours the theme's, so that what isn't painted here follows it too.</summary>
    void OnUpdateSystemColors() override;

    /// <summary>A bar's ground: the panes' colour in a menu or pane, the bars' elsewhere.</summary>
    void OnFillBarBackground(CDC* pDC, CBasePane* pBar, CRect rectClient, CRect rectClip,
                             BOOL bNCArea = FALSE) override;
    /// <summary>The handle a tool bar is dragged by: a short line.</summary>
    void OnDrawBarGripper(CDC* pDC, CRect rectGripper, BOOL bHorz, CBasePane* pBar) override;
    /// <summary>The line between groups of buttons or menu commands.</summary>
    void OnDrawSeparator(CDC* pDC, CBasePane* pBar, CRect rect, BOOL bIsHoriz) override;

    /// <summary>A docked pane's caption, its edge and the gap that sizes it. The caption returns its text's colour.</summary>
    COLORREF OnDrawPaneCaption(CDC* pDC, CDockablePane* pBar, BOOL bActive, CRect rectCaption,
                               CRect rectButtons) override;
    void OnDrawPaneBorder(CDC* pDC, CBasePane* pBar, CRect& rect) override;
    void OnDrawPaneDivider(CDC* pDC, CPaneDivider* pSlider, CRect rect, BOOL bAutoHideMode) override;
    /// <summary>A pane caption's close, pin and menu buttons.</summary>
    void OnDrawCaptionButton(CDC* pDC, CMFCCaptionButton* pButton, BOOL bActive, BOOL bHorz, BOOL bMaximized,
                             BOOL bDisabled, int nImageID = -1) override;
    /// <summary>A floating pane's caption (returning its text's colour) and edge.</summary>
    COLORREF OnFillMiniFrameCaption(CDC* pDC, CRect rectCaption, CPaneFrameWnd* pFrameWnd, BOOL bActive) override;
    void OnDrawMiniFrameBorder(CDC* pDC, CPaneFrameWnd* pFrameWnd, CRect rectBorder, CRect rectBorderSize) override;

    /// <summary>A menu's edge, the command under the cursor, a command's text and its tick.</summary>
    void OnDrawMenuBorder(CDC* pDC, CMFCPopupMenu* pMenu, CRect rect) override;
    void OnHighlightMenuItem(CDC* pDC, CMFCToolBarMenuButton* pButton, CRect rect, COLORREF& clrText) override;
    COLORREF GetMenuItemTextColor(CMFCToolBarMenuButton* pButton, BOOL bHighlighted, BOOL bDisabled) override;
    void OnDrawMenuCheck(CDC* pDC, CMFCToolBarMenuButton* pButton, CRect rect, BOOL bHighlight, BOOL bIsRadio) override;

    /// <summary>A tool bar's button (or the menu bar's word): its ground, edge and text.</summary>
    void OnFillButtonInterior(CDC* pDC, CMFCToolBarButton* pButton, CRect rect,
                              CMFCVisualManager::AFX_BUTTON_STATE state) override;
    void OnDrawButtonBorder(CDC* pDC, CMFCToolBarButton* pButton, CRect rect,
                            CMFCVisualManager::AFX_BUTTON_STATE state) override;
    COLORREF GetToolbarButtonTextColor(CMFCToolBarButton* pButton, CMFCVisualManager::AFX_BUTTON_STATE state) override;

    /// <summary>The status bar's panes (no boxes), their text, and the corner that sizes the window.</summary>
    void OnDrawStatusBarPaneBorder(CDC* pDC, CMFCStatusBar* pBar, CRect rectPane, UINT uiID, UINT nStyle) override;
    COLORREF GetStatusBarPaneTextColor(CMFCStatusBar* pStatusBar, CMFCStatusBarPaneInfo* pPane) override;
    void OnDrawStatusBarSizeBox(CDC* pDC, CMFCStatusBar* pStatBar, CRect rectSizeBox) override;
};
