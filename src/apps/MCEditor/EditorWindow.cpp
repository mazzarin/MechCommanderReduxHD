#include "stdafx.h"
#include "EditorWindow.h"
#include "EditorMap.h"
#include "PlaceObjectTool.h"

// The editor's window as the map and the tools use it (portable/PortableWindow.cpp has them without one).

namespace
{
    /// <summary>The caption of the questions ("MCEditor").</summary>
    inline constexpr UINT QUESTION_CAPTION = 2;
}

CView* EditorMap::activeView()
{
    // Original behaviour: no main window or view crashes here.
    return static_cast<CFrameWnd*>(AfxGetThread()->GetMainWnd())->GetActiveView();
}

bool EditorMap::ask(const CString& question)
{
    CString caption;
    caption.LoadString(QUESTION_CAPTION);
    activeView()->SendMessage(WM_MOUSELEAVE, 0, 0);
    return activeView()->MessageBox(question, caption, MB_YESNO) == IDYES;
}

void PlaceObjectTool::showError(const CString& text)
{
    errorDialog.text = text;
    active = false;

    if (errorDialog.m_hWnd == nullptr)
    {
        errorDialog.Create(ErrorDialog::IDD, AfxGetThread()->GetMainWnd());
    }

    errorDialog.CenterWindow();
    errorDialog.ShowWindow(SW_SHOW);
}

void endViewDrag()
{
    if (auto* frame = static_cast<CFrameWnd*>(AfxGetMainWnd()); frame != nullptr)
    {
        if (CView* view = frame->GetActiveView(); view != nullptr)
        {
            ::SendMessage(view->m_hWnd, WM_LBUTTONUP, 0, 0);
        }
    }
}
