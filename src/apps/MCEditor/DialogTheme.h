#pragma once

// The theme of the editor's dialog boxes (Redux HD): the standard controls of 1998's templates, painted in the theme's
// colours. A hook sees each dialog box and control as it is made, so a dialog's own code has nothing to do for it. The
// system's file dialogs keep their own look, which follows the theme's dark or light by itself.

/// <summary>Themes the dialog boxes and message boxes this thread makes from now on.</summary>
void startDialogTheme();
/// <summary>Stops theming new ones.</summary>
void stopDialogTheme();
/// <summary>Gives the dialog boxes that are open the theme's new colours.</summary>
void refreshDialogTheme();
/// <summary>A dialog box or message box of this thread's is on the screen.</summary>
bool isDialogOpen();
/// <summary>
/// EB-161 (fixed): a message box over the editor's window, or over the dialog box that's open. The original's have no
/// owner: a click on the map puts one behind the window, where it waits unseen, and the autosave and the Problems list
/// wait for it.
/// </summary>
/// <returns>The button chosen (IDOK, IDYES, ...).</returns>
int showMessageBox(LPCSTR text, LPCSTR caption, UINT style);

// The core's build without windows (stdafx.h) has the message boxes alone, answered by portable/PortableMessage.h.
#ifndef MC_EDITOR_PORTABLE

/// <summary>The style of every drop-down list: the theme draws its lines (<see cref="answerDropDown"/>).</summary>
inline constexpr DWORD DROP_DOWN_STYLE = WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
/// <summary>Themes a drop-down list outside a dialog box, <paramref name="height"/> pixels high when closed.</summary>
void themeDropDown(HWND list, int height);
/// <summary>
/// Answers what a drop-down list asks its parent: how high its lines are, and to draw one. The dialog boxes answer by
/// themselves; another window with a list passes its messages on.
/// </summary>
/// <returns>Whether it was such a message.</returns>
bool answerDropDown(UINT message, LPARAM lParam);
/// <summary>
/// Whether <paramref name="message"/> is a key for a drop-down list of <paramref name="frame"/>'s that's open: the
/// arrows and letters are the list's then, not the frame's shortcuts (a dialog box sees to its own).
/// </summary>
bool isKeyForOpenDropDown(const MSG& message, HWND frame);
/// <summary>
/// Draws a field that isn't typed in: <paramref name="text"/> in <paramref name="box"/> of <paramref name="window"/>,
/// in the window's font, cut with dots where it's too long.
/// </summary>
void drawPickedField(HWND window, HDC dc, const RECT& box, const CString& text);

#endif
