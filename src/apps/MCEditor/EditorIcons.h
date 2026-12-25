#pragma once

/// <summary>
/// Draws the tool bar icon of <paramref name="command"/> in the middle of <paramref name="rect"/>, a line drawing
/// <paramref name="size"/> pixels across in <paramref name="color"/>. A command with no icon draws nothing.
/// </summary>
void drawCommandIcon(HDC dc, UINT command, const RECT& rect, int size, COLORREF color);

/// <summary>The icons that stand for no command.</summary>
enum class EditorIcon
{
    /// <summary>A magnifier.</summary>
    Search,
    /// <summary>A cross.</summary>
    Close,
    /// <summary>Arrowheads up and down.</summary>
    Previous,
    Next,
    /// <summary>A circled cross, and a triangle with an exclamation mark.</summary>
    Stop,
    Warning,
};

/// <summary>Draws <paramref name="icon"/> as <see cref="drawCommandIcon"/> draws a command's.</summary>
void drawIcon(HDC dc, EditorIcon icon, const RECT& rect, int size, COLORREF color);

/// <summary>Makes <paramref name="images"/> the icons of the lists of missions: a solo mission's, then a match map's.</summary>
void makeMissionIcons(CImageList& images);
/// <summary>Makes <paramref name="images"/> the signs of a list's lines: a mistake's, then a warning's.</summary>
void makeFindingIcons(CImageList& images);
/// <summary>Makes <paramref name="images"/> the check boxes of a list's lines (LVSIL_STATE): empty, then ticked.</summary>
void makeCheckBoxes(CImageList& images);
