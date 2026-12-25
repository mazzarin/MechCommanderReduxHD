#include "stdafx.h"
#include "EditorToolbar.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>A button's size and its icon's, in pixels at the standard scale.</summary>
    constexpr int BUTTON_SIZE = 32;
    constexpr int ICON_SIZE = 20;
    /// <summary>A command's string: its prompt, then after a line break its tool tip.</summary>
    constexpr char TIP_SEPARATOR = '\n';
}

IMPLEMENT_SERIAL(EditorToolbarButton, CMFCToolBarButton, 1)

EditorToolbarButton::EditorToolbarButton(UINT command)
{
    CString text;

    if (text.LoadString(command))
    {
        AfxExtractSubString(m_strText, text, 1, TIP_SEPARATOR);
    }

    m_nID = command;
    m_bText = FALSE;
    m_bImage = TRUE;
}

void EditorToolbarButton::OnDraw(CDC* pDC, const CRect& rect, [[maybe_unused]] CMFCToolBarImages* pImages,
                                 [[maybe_unused]] BOOL bHorz, [[maybe_unused]] BOOL bCustomizeMode, BOOL bHighlight,
                                 [[maybe_unused]] BOOL bDrawBorder, [[maybe_unused]] BOOL bGrayDisabledButtons)
{
    const EditorTheme& theme = EditorTheme::get();
    const bool enabled = (m_nStyle & TBBS_DISABLED) == 0;
    CRect face = rect;
    face.DeflateRect(1, 1);

    if (enabled)
    {
        CMFCVisualManager::AFX_BUTTON_STATE state = CMFCVisualManager::ButtonsIsRegular;

        if ((m_nStyle & TBBS_PRESSED) != 0)
        {
            state = CMFCVisualManager::ButtonsIsPressed;
        }
        else if (bHighlight)
        {
            state = CMFCVisualManager::ButtonsIsHighlighted;
        }

        CMFCVisualManager::GetInstance()->OnFillButtonInterior(pDC, this, face, state);
    }

    drawCommandIcon(pDC->GetSafeHdc(), m_nID, rect, theme.scaled(ICON_SIZE),
                    enabled ? theme.colors().text : theme.colors().disabledText);
}

SIZE EditorToolbarButton::OnCalculateSize([[maybe_unused]] CDC* pDC, [[maybe_unused]] const CSize& sizeDefault,
                                          [[maybe_unused]] BOOL bHorz)
{
    const int size = EditorTheme::get().scaled(BUTTON_SIZE);
    return {size, size};
}

BOOL EditorToolbar::create(CWnd& frame, UINT id, UINT nameString, const std::vector<UINT>& commands)
{
    constexpr DWORD BAR_STYLE =
        WS_CHILD | WS_VISIBLE | CBRS_TOP | CBRS_GRIPPER | CBRS_TOOLTIPS | CBRS_FLYBY | CBRS_SIZE_DYNAMIC;
    constexpr int BORDER = 3;

    if (!CreateEx(&frame, TBSTYLE_FLAT, BAR_STYLE, CRect(1, 1, 1, 1), id))
    {
        return FALSE;
    }

    CString name;
    name.LoadString(nameString);
    SetWindowText(name);
    const int border = EditorTheme::get().scaled(BORDER);
    SetBorders(border, border, border, border);

    for (const UINT command : commands)
    {
        if (command == 0)
        {
            InsertSeparator();
        }
        else
        {
            InsertButton(EditorToolbarButton(command));
        }
    }

    EnableDocking(CBRS_ALIGN_ANY);
    AdjustLayout();
    return TRUE;
}

BOOL EditorToolbar::LoadState(LPCTSTR lpszProfileName, int nIndex, UINT uiID)
{
    return CMFCBaseToolBar::LoadState(lpszProfileName, nIndex, uiID);
}

BOOL EditorToolbar::SaveState(LPCTSTR lpszProfileName, int nIndex, UINT uiID)
{
    return CMFCBaseToolBar::SaveState(lpszProfileName, nIndex, uiID);
}
