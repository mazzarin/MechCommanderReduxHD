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
