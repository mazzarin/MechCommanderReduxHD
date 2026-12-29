#include "stdafx.h"
#include "EditorWindow.h"
#include "EditorMap.h"
#include "EditorTheme.h"
#include "PlaceObjectTool.h"
#include "ViewTools.h"

// The editor's window as the map and the tools use it (portable/PortableWindow.cpp has them without one).

namespace
{
    /// <summary>The caption of the questions ("MCEditor").</summary>
    inline constexpr UINT QUESTION_CAPTION = 2;

    /// <summary>The main window.</summary>
    HWND mainWindow()
    {
        CWnd* window = AfxGetMainWnd();
        return window != nullptr ? window->m_hWnd : nullptr;
    }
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

CPoint pointerOnScreen()
{
    CPoint point;
    GetCursorPos(&point);
    return point;
}

CPoint messagePointerOnScreen()
{
    return CPoint(static_cast<LPARAM>(GetMessagePos()));
}

CSize dragDistance()
{
    return {GetSystemMetrics(SM_CXDRAG), GetSystemMetrics(SM_CYDRAG)};
}

int32_t mapPixelScale()
{
    return EditorTheme::get().mapScale();
}

void scrollMapView(const POINT& delta)
{
    ::SendMessage(mainWindow(), WM_EDITOR_SCROLL_VIEW, 0, reinterpret_cast<LPARAM>(&delta));
}

void zoomMapView(bool zoomIn, const POINT& centre)
{
    ::SendMessage(mainWindow(), WM_COMMAND, zoomIn ? ID_ZOOM_IN : ID_ZOOM_OUT, 0);
    ::SendMessage(mainWindow(), WM_EDITOR_SCROLL_VIEW, 1, reinterpret_cast<LPARAM>(&centre));
}
