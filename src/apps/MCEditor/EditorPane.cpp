#include "stdafx.h"
#include "EditorPane.h"
#include "EditorTheme.h"

namespace
{
    /// <summary>The caption's height in pixels at the standard scale.</summary>
    constexpr int CAPTION_HEIGHT = 30;
}

BEGIN_MESSAGE_MAP(EditorPane, CDockablePane)
ON_WM_ERASEBKGND()
ON_WM_LBUTTONDBLCLK()
END_MESSAGE_MAP()

BOOL EditorPane::create(CWnd& frame, UINT id, UINT nameString, const CSize& size, DWORD side)
{
    constexpr DWORD PANE_STYLE = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | CBRS_FLOAT_MULTI;
    const EditorTheme& theme = EditorTheme::get();
    CString name;
    name.LoadString(nameString);

    if (!Create(name, &frame, CRect(CPoint(0, 0), CSize(theme.scaled(size.cx), theme.scaled(size.cy))), TRUE, id,
                PANE_STYLE | side))
    {
        return FALSE;
    }

    EnableDocking(CBRS_ALIGN_ANY);
    return TRUE;
}

CView* EditorPane::activeView()
{
    const auto* frame = dynamic_cast<const CFrameWnd*>(AfxGetMainWnd());
    return frame != nullptr ? frame->GetActiveView() : nullptr;
}

void EditorPane::focusMap()
{
    if (CView* view = activeView(); view != nullptr)
    {
        view->SetFocus();
    }
}

int EditorPane::GetCaptionHeight() const
{
    return CDockablePane::GetCaptionHeight() == 0 ? 0 : EditorTheme::get().scaled(CAPTION_HEIGHT);
}

BOOL EditorPane::OnEraseBkgnd([[maybe_unused]] CDC* pDC)
{
    return TRUE;
}

void EditorPane::OnLButtonDblClk([[maybe_unused]] UINT nFlags, [[maybe_unused]] CPoint point)
{
}
