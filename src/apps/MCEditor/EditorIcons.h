#pragma once

/// <summary>
/// Draws the tool bar icon of <paramref name="command"/> in the middle of <paramref name="rect"/>, a line drawing
/// <paramref name="size"/> pixels across in <paramref name="color"/>. A command with no icon draws nothing.
/// </summary>
void drawCommandIcon(HDC dc, UINT command, const RECT& rect, int size, COLORREF color);
