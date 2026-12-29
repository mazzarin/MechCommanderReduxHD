#pragma once

#ifdef MC_EDITOR_PORTABLE
#include "lib/MCOptionalRef.h"
#endif

// Port-only (Redux HD): what the tools ask of the editor's window, apart from them so that they build without one
// (mc_editor). EditorWindow.cpp has these, and the map's questions and the place tool's error box, on Windows;
// portable/PortableWindow.cpp elsewhere.

/// <summary>Ends the drag under way as letting the mouse button go does: the user kept an object it would take off.</summary>
void endViewDrag();
/// <summary>Where on the screen the pointer is now; and was as the message being handled came.</summary>
CPoint pointerOnScreen();
CPoint messagePointerOnScreen();
/// <summary>How far the pointer goes with the button down before it drags, across and down.</summary>
CSize dragDistance();
/// <summary>How many of the screen's pixels one of the map's takes, across and down.</summary>
int32_t mapPixelScale();
/// <summary>Scrolls the view by <paramref name="delta"/>, in the map's pixels.</summary>
void scrollMapView(const POINT& delta);
/// <summary>
/// The zoom tool has set the tiles' next size: the view takes it, with view position <paramref name="centre"/> in the
/// middle.
/// </summary>
void zoomMapView(bool zoomIn, const POINT& centre);

#ifdef MC_EDITOR_PORTABLE
/// <summary>Whether a tool has ended the drag since the last call: the caller's to stop applying the tool.</summary>
bool takeDragEnded();

/// <summary>A window that answers the calls above (window/MapPanel.h).</summary>
class EditorWindowHost
{
public:
    virtual ~EditorWindowHost() = default;
    virtual void endDrag() = 0;
    virtual CPoint pointer() const = 0;
    virtual int32_t pixelScale() const = 0;
    virtual void scroll(const POINT& delta) = 0;
    virtual void zoom(bool zoomIn, const POINT& centre) = 0;
};

/// <summary>
/// Has <paramref name="host"/> answer from now on; none at first, and after no host is given: a tool's view then stays
/// where it is.
/// </summary>
void setEditorWindowHost(MCOptionalRef<EditorWindowHost> host);
#endif
