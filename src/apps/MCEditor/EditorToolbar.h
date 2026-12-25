#pragma once

/// <summary>A tool bar button drawn as its command's icon (drawCommandIcon), sharp at any scale.</summary>
class EditorToolbarButton : public CMFCToolBarButton
{
    DECLARE_SERIAL(EditorToolbarButton)

public:
    /// <summary>The button MFC copies another into.</summary>
    EditorToolbarButton() = default;
    /// <summary>The button of <paramref name="command"/>.</summary>
    explicit EditorToolbarButton(UINT command);

    /// <summary>Draws the button's ground and icon.</summary>
    void OnDraw(CDC* pDC, const CRect& rect, CMFCToolBarImages* pImages, BOOL bHorz = TRUE, BOOL bCustomizeMode = FALSE,
                BOOL bHighlight = FALSE, BOOL bDrawBorder = TRUE, BOOL bGrayDisabledButtons = TRUE) override;
    /// <summary>Every button's size, at the screen's scale.</summary>
    SIZE OnCalculateSize(CDC* pDC, const CSize& sizeDefault, BOOL bHorz) override;
};

/// <summary>
/// One of the editor's two tool bars, of <see cref="EditorToolbarButton"/>s. It remembers where it was docked, not its
/// buttons, which can't be changed.
/// </summary>
class EditorToolbar : public CMFCToolBar
{
public:
    /// <summary>
    /// Makes the bar on <paramref name="frame"/> with a button for each of <paramref name="commands"/>, a line for each
    /// 0 among them.
    /// </summary>
    BOOL create(CWnd& frame, UINT id, UINT nameString, const std::vector<UINT>& commands);

    /// <summary>Restores and keeps where the bar is docked.</summary>
    BOOL LoadState(LPCTSTR lpszProfileName = nullptr, int nIndex = -1, UINT uiID = static_cast<UINT>(-1)) override;
    BOOL SaveState(LPCTSTR lpszProfileName = nullptr, int nIndex = -1, UINT uiID = static_cast<UINT>(-1)) override;
};
