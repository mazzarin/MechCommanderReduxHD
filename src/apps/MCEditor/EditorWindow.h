#pragma once

// Port-only (Redux HD): what the painting tools ask of the editor's window, apart from them so that they build without
// one (mc_editor). EditorWindow.cpp has these, and the map's questions and the place tool's error box, on Windows;
// portable/PortableWindow.cpp elsewhere.

/// <summary>Ends the drag under way as letting the mouse button go does: the user kept an object it would take off.</summary>
void endViewDrag();

#ifdef MC_EDITOR_PORTABLE
/// <summary>Whether a tool has ended the drag since the last call: the caller's to stop applying the tool.</summary>
bool takeDragEnded();
#endif
