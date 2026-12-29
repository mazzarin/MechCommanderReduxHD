#include "stdafx.h"
#include "EditorVisualManager.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>The corners of a button and of a menu's highlight, in pixels at the standard scale.</summary>
    constexpr int BUTTON_RADIUS = 4;
    /// <summary>How far a menu's highlight stays from its edges.</summary>
    constexpr int HIGHLIGHT_INSET = 2;
    /// <summary>How far a separator stays from the ends of its bar or menu.</summary>
    constexpr int SEPARATOR_INSET = 6;
    /// <summary>The length of a tool bar's handle, and how far a menu's separator is from its edges.</summary>
    constexpr int GRIPPER_LENGTH = 16;

    const ThemeColors& colors()
    {
        return EditorTheme::get().colors();
    }

    /// <summary>A bar is part of an open menu.</summary>
    bool isMenu(const CBasePane* bar)
    {
        return bar != nullptr && bar->IsKindOf(RUNTIME_CLASS(CMFCPopupMenuBar));
    }

    /// <summary>The colour under a bar.</summary>
    COLORREF groundOf(const CBasePane* bar)
    {
        const bool pane = isMenu(bar) || (bar != nullptr && bar->IsKindOf(RUNTIME_CLASS(CDockablePane)));
        return pane ? colors().pane : colors().bar;
    }

    /// <summary>A line one pixel wide down the middle of <paramref name="rect"/>, or across it.</summary>
    void drawLine(HDC dc, const CRect& rect, bool across, COLORREF color)
    {
        CRect line = rect;

        if (across)
        {
            line.top = (rect.top + rect.bottom) / 2;
            line.bottom = line.top + 1;
        }
        else
        {
            line.left = (rect.left + rect.right) / 2;
            line.right = line.left + 1;
        }

        fillRect(dc, line, color);
    }

    /// <summary>Fills the area between <paramref name="outer"/> and <paramref name="inner"/>.</summary>
    void fillFrame(HDC dc, const CRect& outer, const CRect& inner, COLORREF color)
    {
        fillRect(dc, CRect(outer.left, outer.top, outer.right, inner.top), color);
        fillRect(dc, CRect(outer.left, inner.bottom, outer.right, outer.bottom), color);
        fillRect(dc, CRect(outer.left, inner.top, inner.left, inner.bottom), color);
        fillRect(dc, CRect(inner.right, inner.top, outer.right, inner.bottom), color);
    }

    /// <summary>A rectangle's edge, one pixel wide.</summary>
    void drawEdge(HDC dc, const CRect& rect, COLORREF color)
    {
        CRect inner = rect;
        inner.DeflateRect(1, 1);
        fillFrame(dc, rect, inner, color);
    }
}

IMPLEMENT_DYNCREATE(EditorVisualManager, CMFCVisualManagerOfficeXP)

void EditorVisualManager::OnUpdateSystemColors()
{
    const ThemeColors& theme = colors();
    AFX_GLOBAL_DATA& data = *GetGlobalData();
    data.UpdateSysColors();
    data.clrBarFace = theme.bar;
    data.clrBarShadow = theme.line;
    data.clrBarDkShadow = theme.edge;
    data.clrBarHilite = theme.bar;
    data.clrBarLight = theme.bar;
    data.clrBarText = theme.text;
    data.clrBtnFace = theme.bar;
    data.clrBtnShadow = theme.line;
    data.clrBtnDkShadow = theme.edge;
    data.clrBtnHilite = theme.bar;
    data.clrBtnLight = theme.bar;
    data.clrBtnText = theme.text;
    data.clrGrayedText = theme.disabledText;
    data.clrWindow = theme.pane;
    data.clrWindowText = theme.text;
    data.clrWindowFrame = theme.edge;
    data.clrMenuText = theme.text;
    data.clrHilite = theme.accent;
    data.clrTextHilite = theme.onAccent;

    // The brushes MFC made of the system's colours, again of these.
    const auto remake = [](CBrush& brush, COLORREF color)
    {
        brush.DeleteObject();
        brush.CreateSolidBrush(color);
    };

    remake(data.brBtnFace, theme.bar);
    remake(data.brBarFace, theme.bar);
    remake(data.brWindow, theme.pane);
    remake(data.brHilite, theme.accent);
    CMFCVisualManagerOfficeXP::OnUpdateSystemColors();
    CMenuImages::SetColor(CMenuImages::ImageBlack, theme.text);
    CMenuImages::SetColor(CMenuImages::ImageGray, theme.disabledText);
}

void EditorVisualManager::OnFillBarBackground(CDC* pDC, CBasePane* pBar, CRect rectClient,
                                              [[maybe_unused]] CRect rectClip, [[maybe_unused]] BOOL bNCArea)
{
    fillRect(pDC->GetSafeHdc(), rectClient, groundOf(pBar));
}

void EditorVisualManager::OnDrawBarGripper(CDC* pDC, CRect rectGripper, BOOL bHorz, [[maybe_unused]] CBasePane* pBar)
{
    const int length = EditorTheme::get().scaled(GRIPPER_LENGTH);
    CRect line = rectGripper;

    // The handle is upright on a bar that lies along the window's top or bottom.
    if (bHorz)
    {
        line.DeflateRect(0, (std::max)(0, (rectGripper.Height() - length) / 2));
    }
    else
    {
        line.DeflateRect((std::max)(0, (rectGripper.Width() - length) / 2), 0);
    }

    drawLine(pDC->GetSafeHdc(), line, !bHorz, colors().edge);
}

void EditorVisualManager::OnDrawSeparator(CDC* pDC, CBasePane* pBar, CRect rect, BOOL bIsHoriz)
{
    const int inset = EditorTheme::get().scaled(SEPARATOR_INSET);

    // A menu's separators lie across it; a bar's stand between its buttons (bIsHoriz: the bar lies along the window).
    const bool across = isMenu(pBar) || !bIsHoriz;
    rect.DeflateRect(across ? inset : 0, across ? 0 : inset);
    drawLine(pDC->GetSafeHdc(), rect, across, colors().line);
}

COLORREF EditorVisualManager::OnDrawPaneCaption(CDC* pDC, [[maybe_unused]] CDockablePane* pBar,
                                                [[maybe_unused]] BOOL bActive, CRect rectCaption,
                                                [[maybe_unused]] CRect rectButtons)
{
    fillRect(pDC->GetSafeHdc(), rectCaption, colors().pane);
    fillRect(pDC->GetSafeHdc(), CRect(rectCaption.left, rectCaption.bottom - 1, rectCaption.right, rectCaption.bottom),
             colors().line);
    return colors().text;
}

void EditorVisualManager::OnDrawPaneBorder(CDC* pDC, [[maybe_unused]] CBasePane* pBar, CRect& rect)
{
    drawEdge(pDC->GetSafeHdc(), rect, colors().line);
}

void EditorVisualManager::OnDrawPaneDivider(CDC* pDC, [[maybe_unused]] CPaneDivider* pSlider, CRect rect,
                                            [[maybe_unused]] BOOL bAutoHideMode)
{
    fillRect(pDC->GetSafeHdc(), rect, colors().bar);
}

void EditorVisualManager::OnDrawCaptionButton(CDC* pDC, CMFCCaptionButton* pButton, [[maybe_unused]] BOOL bActive,
                                              BOOL bHorz, BOOL bMaximized, BOOL bDisabled, int nImageID)
{
    const CRect rect = pButton->GetRect();

    if (!bDisabled && (pButton->m_bFocused || pButton->m_bPushed))
    {
        const COLORREF ground = pButton->m_bPushed ? colors().on : colors().hover;
        const EditorTheme& theme = EditorTheme::get();
        fillRounded(pDC->GetSafeHdc(), rect, theme.scaled(BUTTON_RADIUS), ground, theme.hotEdge(ground));
    }

    const auto image =
        nImageID == -1 ? pButton->GetIconID(bHorz, bMaximized) : static_cast<CMenuImages::IMAGES_IDS>(nImageID);
    CMenuImages::Draw(pDC, image, rect, bDisabled ? CMenuImages::ImageGray : CMenuImages::ImageBlack);
}

COLORREF EditorVisualManager::OnFillMiniFrameCaption(CDC* pDC, CRect rectCaption,
                                                     [[maybe_unused]] CPaneFrameWnd* pFrameWnd,
                                                     [[maybe_unused]] BOOL bActive)
{
    fillRect(pDC->GetSafeHdc(), rectCaption, colors().title);
    return colors().text;
}

void EditorVisualManager::OnDrawMiniFrameBorder(CDC* pDC, [[maybe_unused]] CPaneFrameWnd* pFrameWnd, CRect rectBorder,
                                                CRect rectBorderSize)
{
    CRect inner = rectBorder;
    inner.DeflateRect(rectBorderSize);
    fillFrame(pDC->GetSafeHdc(), rectBorder, inner, colors().title);
    drawEdge(pDC->GetSafeHdc(), rectBorder, colors().edge);
}

void EditorVisualManager::OnDrawMenuBorder(CDC* pDC, [[maybe_unused]] CMFCPopupMenu* pMenu, CRect rect)
{
    CRect inner = rect;
    drawEdge(pDC->GetSafeHdc(), rect, colors().edge);
    inner.DeflateRect(1, 1);
    drawEdge(pDC->GetSafeHdc(), inner, colors().pane);
}

void EditorVisualManager::OnHighlightMenuItem(CDC* pDC, CMFCToolBarMenuButton* pButton, CRect rect, COLORREF& clrText)
{
    const EditorTheme& theme = EditorTheme::get();
    rect.DeflateRect(theme.scaled(HIGHLIGHT_INSET), 0);
    fillRounded(pDC->GetSafeHdc(), rect, theme.scaled(BUTTON_RADIUS), colors().hover, theme.hotEdge(colors().hover));
    clrText = GetMenuItemTextColor(pButton, TRUE, (pButton->m_nStyle & TBBS_DISABLED) != 0);
}

COLORREF EditorVisualManager::GetMenuItemTextColor([[maybe_unused]] CMFCToolBarMenuButton* pButton,
                                                   [[maybe_unused]] BOOL bHighlighted, BOOL bDisabled)
{
    return bDisabled ? colors().disabledText : colors().text;
}

void EditorVisualManager::OnDrawMenuCheck(CDC* pDC, [[maybe_unused]] CMFCToolBarMenuButton* pButton, CRect rect,
                                          [[maybe_unused]] BOOL bHighlight, BOOL bIsRadio)
{
    CMenuImages::Draw(pDC, bIsRadio ? CMenuImages::IdRadio : CMenuImages::IdCheck, rect, CMenuImages::ImageBlack);
}

void EditorVisualManager::OnFillButtonInterior(CDC* pDC, CMFCToolBarButton* pButton, CRect rect,
                                               CMFCVisualManager::AFX_BUTTON_STATE state)
{
    const bool checked = (pButton->m_nStyle & TBBS_CHECKED) != 0;

    if (state == ButtonsIsRegular && !checked)
    {
        return;
    }

    const bool on = checked || state == ButtonsIsPressed;
    const COLORREF ground = on ? colors().on : colors().hover;
    const EditorTheme& theme = EditorTheme::get();
    fillRounded(pDC->GetSafeHdc(), rect, theme.scaled(BUTTON_RADIUS), ground,
                checked ? colors().accent : theme.hotEdge(ground));
}

void EditorVisualManager::OnDrawButtonBorder([[maybe_unused]] CDC* pDC, [[maybe_unused]] CMFCToolBarButton* pButton,
                                             [[maybe_unused]] CRect rect,
                                             [[maybe_unused]] CMFCVisualManager::AFX_BUTTON_STATE state)
{
    // OnFillButtonInterior draws the edge with the ground.
}

COLORREF EditorVisualManager::GetToolbarButtonTextColor(CMFCToolBarButton* pButton,
                                                        [[maybe_unused]] CMFCVisualManager::AFX_BUTTON_STATE state)
{
    return (pButton->m_nStyle & TBBS_DISABLED) != 0 ? colors().disabledText : colors().text;
}

void EditorVisualManager::OnDrawStatusBarPaneBorder([[maybe_unused]] CDC* pDC, [[maybe_unused]] CMFCStatusBar* pBar,
                                                    [[maybe_unused]] CRect rectPane, [[maybe_unused]] UINT uiID,
                                                    [[maybe_unused]] UINT nStyle)
{
    // No boxes: the panes stand apart by their spacing.
}

COLORREF EditorVisualManager::GetStatusBarPaneTextColor([[maybe_unused]] CMFCStatusBar* pStatusBar,
                                                        [[maybe_unused]] CMFCStatusBarPaneInfo* pPane)
{
    return colors().dimText;
}

void EditorVisualManager::OnDrawStatusBarSizeBox([[maybe_unused]] CDC* pDC, [[maybe_unused]] CMFCStatusBar* pStatBar,
                                                 [[maybe_unused]] CRect rectSizeBox)
{
    // The window sizes by its edges; nothing marks the corner.
}
