#include "stdafx.h"
#include "EditorWindow.h"
#include "EditorMap.h"
#include "LinkTool.h"
#include "PlaceObjectTool.h"
#include "resource.h"

// EditorWindow.cpp's calls without a window: the map's questions and the place tool's errors go where the core's other
// messages do (PortableMessage.h), and a drag that ends is told of by takeDragEnded.

namespace
{
    /// <summary>Whether a tool has ended the drag under way since the last <see cref="takeDragEnded"/>.</summary>
    bool dragEnded = false;
}

bool takeDragEnded()
{
    return std::exchange(dragEnded, false);
}

void endViewDrag()
{
    dragEnded = true;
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

bool LinkMarker::draw([[maybe_unused]] HDC dc, [[maybe_unused]] int32_t width, [[maybe_unused]] int32_t height,
                      [[maybe_unused]] int32_t x, [[maybe_unused]] int32_t y, [[maybe_unused]] int32_t zoom)
{
    // Nothing to draw on.
    return true;
}
