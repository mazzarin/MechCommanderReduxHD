#pragma once

// The editor's look (Redux HD): its colours, dark or light, its fonts and sizes at the screen's scale, and the painting
// its windows share. The frame's bars and menus take it through EditorVisualManager, the dialogs through DialogTheme.

/// <summary>The colours of the editor's windows.</summary>
struct ThemeColors
{
    /// <summary>The title bar and a dialog's heading.</summary>
    COLORREF title;
    /// <summary>The menu bar, the tool bars, the status bar and the dialogs.</summary>
    COLORREF bar;
    /// <summary>The docked panes and the open menus.</summary>
    COLORREF pane;
    /// <summary>Text, quieter text, and text that can't be used now.</summary>
    COLORREF text;
    COLORREF dimText;
    COLORREF disabledText;
    /// <summary>The line between two areas.</summary>
    COLORREF line;
    /// <summary>A field or button, its outline, and the outline's stronger lower edge.</summary>
    COLORREF field;
    COLORREF edge;
    COLORREF underEdge;
    /// <summary>What the cursor is over, and what is switched on.</summary>
    COLORREF hover;
    COLORREF on;
    /// <summary>The accent, and text on it.</summary>
    COLORREF accent;
    COLORREF onAccent;
    /// <summary>The ground a thumbnail lies on.</summary>
    COLORREF tile;
    /// <summary>The signs of what stops a save and of a warning.</summary>
    COLORREF stop;
    COLORREF warning;
};

/// <summary>The editor's theme: one for the process, started by the application.</summary>
class EditorTheme
{
public:
    EditorTheme(const EditorTheme&) = delete;
    EditorTheme& operator=(const EditorTheme&) = delete;

    /// <summary>The one theme.</summary>
    static EditorTheme& get();

    /// <summary>
    /// Starts GDI+, takes the dark or light colours Windows' apps are set to, makes the fonts and themes every dialog
    /// from then on. Before the first window.
    /// </summary>
    void start();
    /// <summary>Stops GDI+ and frees the fonts, after the last window.</summary>
    void stop();

    /// <summary>Whether the colours are the dark ones.</summary>
    bool isDark() const { return _dark; }
    /// <summary>Chooses the dark or light colours until the editor closes; the frame redraws itself.</summary>
    void setDark(bool dark);
    /// <summary>
    /// Takes the colours again: the system's own while its high contrast is on, else dark or light as Windows' apps are
    /// set, until <see cref="setDark"/> has chosen.
    /// </summary>
    void refresh();

    /// <summary>The colours.</summary>
    const ThemeColors& colors() const { return _colors; }
    /// <summary>
    /// The outline of something the cursor is over whose outline is otherwise <paramref name="edge"/>. In high contrast
    /// the ground under it stays as it is, so that its text can be read, and only this shows it.
    /// </summary>
    COLORREF hotEdge(COLORREF edge) const { return _highContrast ? GetSysColor(COLOR_HOTLIGHT) : edge; }
    /// <summary><paramref name="size"/>, in pixels at the standard scale (96 to the inch), at the screen's.</summary>
    int scaled(int size) const { return MulDiv(size, _dpi, USER_DEFAULT_SCREEN_DPI); }
    /// <summary>How many screen pixels a pixel of the map takes: whole numbers only, so that its art stays sharp.</summary>
    int mapScale() const { return (std::max)(1, _dpi / USER_DEFAULT_SCREEN_DPI); }

    /// <summary>The fonts: the windows' text, the same in bold, and a thumbnail's name.</summary>
    CFont& font() { return _font; }
    CFont& boldFont() { return _boldFont; }
    CFont& smallFont() { return _smallFont; }

    /// <summary>Gives a top-level window's title bar the theme's colours.</summary>
    void themeTitleBar(HWND window) const;
    /// <summary>Whether the system's own controls are its dark ones: not in its high contrast mode.</summary>
    bool usesDarkControls() const;
    /// <summary>Gives a window's scroll bars (and a list's selection) the theme's colours.</summary>
    void themeScrollBars(HWND window) const;

private:
    EditorTheme() = default;

    /// <summary>Asks Windows for dark or light native menus and scroll bars, where it can.</summary>
    void applyAppMode() const;

    bool _dark = false;
    /// <summary>The map maker chose the colours in this run: Windows' setting no longer changes them.</summary>
    bool _chosen = false;
    /// <summary>The colours are the system's own, for its high contrast.</summary>
    bool _highContrast = false;
    int _dpi = USER_DEFAULT_SCREEN_DPI;
    ThemeColors _colors = {};
    CFont _font;
    CFont _boldFont;
    CFont _smallFont;
    ULONG_PTR _gdiplus = 0;
};

/// <summary>Fills <paramref name="rect"/> with <paramref name="color"/>.</summary>
void fillRect(HDC dc, const RECT& rect, COLORREF color);
/// <summary>
/// Fills <paramref name="rect"/> with <paramref name="fill"/>, its corners rounded by <paramref name="radius"/>, and
/// outlines it with <paramref name="edge"/>, <paramref name="edgeWidth"/> wide.
/// </summary>
void fillRounded(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF edge, float edgeWidth = 1.0f);
/// <summary>Draws a downward arrowhead in the middle of <paramref name="rect"/>, as a drop-down list's.</summary>
void drawChevron(HDC dc, const RECT& rect, COLORREF color);
/// <summary>
/// Draws the circle of a radio button filling <paramref name="rect"/>: <paramref name="chosen"/> or not,
/// <paramref name="enabled"/> or not, <paramref name="hot"/> with the cursor over it.
/// </summary>
void drawRadioMark(HDC dc, const RECT& rect, bool chosen, bool enabled, bool hot);
/// <summary>Draws the square of a check box filling <paramref name="rect"/>, as <see cref="drawRadioMark"/>.</summary>
void drawCheckMark(HDC dc, const RECT& rect, bool checked, bool enabled, bool hot);

/// <summary>
/// Paints a window through a bitmap, so that it doesn't flicker: draw into <see cref="dc"/>; the end copies it to the
/// window.
/// </summary>
class BufferedPaint
{
public:
    /// <summary>Starts painting <paramref name="target"/>'s <paramref name="area"/>.</summary>
    BufferedPaint(HDC target, const RECT& area);
    /// <summary>Copies the area and frees the bitmap.</summary>
    ~BufferedPaint();
    BufferedPaint(const BufferedPaint&) = delete;
    BufferedPaint& operator=(const BufferedPaint&) = delete;

    /// <summary>The DC to draw into, at the window's own coordinates.</summary>
    HDC dc() const { return _dc; }

private:
    HDC _target;
    RECT _area;
    HDC _dc;
    HBITMAP _bitmap;
    HGDIOBJ _oldBitmap;
};
