#include "stdafx.h"
#include "EditorWindow.h"
#include "EditorMap.h"
#include "PlaceObjectTool.h"
#include "resource.h"

// EditorWindow.cpp's calls without a window: the map's questions and the place tool's errors go where the core's other
// messages do (PortableMessage.h), and a drag that ends is told of by takeDragEnded.

namespace
{
    /// <summary>Whether a tool has ended the drag under way since the last <see cref="takeDragEnded"/>.</summary>
    bool dragEnded = false;

    /// <summary>The editor's window, when there is one.</summary>
    MCOptionalRef<EditorWindowHost> windowHost;

    /// <summary>How far the pointer drags from: Windows' own.</summary>
    constexpr int DRAG_DISTANCE = 4;
}

void setEditorWindowHost(MCOptionalRef<EditorWindowHost> host)
{
    windowHost = host;
}

bool takeDragEnded()
{
    return std::exchange(dragEnded, false);
}

void endViewDrag()
{
    dragEnded = true;

    if (windowHost)
    {
        windowHost->get().endDrag();
    }
}

CPoint pointerOnScreen()
{
    return windowHost ? windowHost->get().pointer() : CPoint();
}

CPoint messagePointerOnScreen()
{
    return pointerOnScreen();
}

CSize dragDistance()
{
    const int distance = DRAG_DISTANCE * mapPixelScale();
    return {distance, distance};
}

int32_t mapPixelScale()
{
    return windowHost ? windowHost->get().pixelScale() : 1;
}

void scrollMapView(const POINT& delta)
{
    if (windowHost)
    {
        windowHost->get().scroll(delta);
    }
}

void zoomMapView(bool zoomIn, const POINT& centre)
{
    if (windowHost)
    {
        windowHost->get().zoom(zoomIn, centre);
    }
}

bool EditorMap::ask(const CString& question)
{
    CString caption;
    caption.LoadString(IDS_MCEDITOR);
    return showMessageBox(question, caption, MB_YESNO) == IDYES;
}

void PlaceObjectTool::showError(const CString& text)
{
    active = false;
    CString caption;
    caption.LoadString(IDS_MCEDITOR);
    showMessageBox(text, caption, MB_OK);
}
