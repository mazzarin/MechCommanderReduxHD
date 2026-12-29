#pragma once

// Port-only (Redux HD): the lines the editor's icons are drawn with, on every system: on a square grid, in SVG's path
// letters (M, L, C and Z, all absolute).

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
    /// <summary>A tick.</summary>
    Check,
};

/// <summary>The grid's size and the lines' width on it.</summary>
inline constexpr float ICON_GRID_SIZE = 20.0f;
inline constexpr float ICON_LINE_WIDTH = 1.25f;

struct IconLines
{
    const char* path = nullptr;
    float width = ICON_LINE_WIDTH;
};

/// <summary>The lines of command <paramref name="command"/>'s icon; null for one without.</summary>
const char* commandIconLines(UINT command);
/// <summary>The lines of an icon that stands for no command: a sign beside text has stronger ones.</summary>
IconLines plainIconLines(EditorIcon icon);

/// <summary>The missions' icons, one person and two, in the lists' order.</summary>
inline constexpr const char* MISSION_ICON_LINES[] = {
    "M10 3.8C8.34 3.8 7 5.14 7 6.8C7 8.46 8.34 9.8 10 9.8C11.66 9.8 13 8.46 13 6.8C13 5.14 11.66 3.8 10 3.8Z"
    "M4 16.5C4 13.7 6.6 12 10 12C13.4 12 16 13.7 16 16.5Z",
    "M7.5 4.8C6.12 4.8 5 5.92 5 7.3C5 8.68 6.12 9.8 7.5 9.8C8.88 9.8 10 8.68 10 7.3C10 5.92 8.88 4.8 7.5 4.8Z"
    "M2.3 15.8C2.3 13.4 4.5 12 7.5 12C10.5 12 12.7 13.4 12.7 15.8ZM12.4 4.9C13.6 5.1 14.5 6.1 14.5 7.3"
    "C14.5 8.5 13.6 9.5 12.4 9.7M14.4 12.3C16.4 12.7 17.7 13.9 17.7 15.8L15.4 15.8",
};
