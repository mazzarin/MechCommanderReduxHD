#pragma once

#include <functional>
#include <vector>

// Port-only (Redux HD): the messages the editor's code shows (showMessageBox, AfxMessageBox) where there is no one to
// read them, as with the map command (MapCommand.h) and in the tests: collected, for the caller to tell of.

/// <summary>A message as its box would show it.</summary>
struct EditorMessage
{
    CString text;
    CString caption;
    UINT style = MB_OK;
};

/// <summary>From here on no message is shown. The build without windows (mc_editor) never shows one.</summary>
void collectEditorMessages();
/// <summary>Whether no one sees them as they come: neither in a box of Windows' nor by <see cref="showEditorMessagesBy"/>.</summary>
bool areEditorMessagesCollected();
/// <summary>
/// From here on <paramref name="show"/> shows each message and gives its answer (IDOK, IDYES, IDNO, IDCANCEL), for the
/// windows of the systems without MFC (window/MainWindow.h); empty collects them again.
/// </summary>
void showEditorMessagesBy(std::function<int(const EditorMessage&)> show);
/// <summary>Collects a message.</summary>
/// <returns>The first button of its box, as the answer: OK, or Yes.</returns>
int collectEditorMessage(LPCSTR text, LPCSTR caption, UINT style);
/// <summary>
/// The next message collected is answered with <paramref name="answer"/>, as someone who read it may (IDNO), not with its
/// first button. For the tests.
/// </summary>
void answerNextEditorMessage(int answer);
/// <summary>Calls <paramref name="look"/> as the next message is collected, when its box would wait. For the tests.</summary>
void atNextEditorMessage(std::function<void()> look);
/// <summary>The messages collected since the last call.</summary>
std::vector<EditorMessage> takeEditorMessages();
