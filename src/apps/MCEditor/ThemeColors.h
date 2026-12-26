#pragma once

// Port-only (Redux HD): the colours of the editor's windows, dark and light, on every system.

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

inline constexpr ThemeColors DARK_COLORS = {
    .title = RGB(0x20, 0x20, 0x20),
    .bar = RGB(0x2b, 0x2b, 0x2b),
    .pane = RGB(0x26, 0x26, 0x26),
    .text = RGB(0xf1, 0xf1, 0xf1),
    .dimText = RGB(0xab, 0xab, 0xab),
    .disabledText = RGB(0x6c, 0x6c, 0x6c),
    .line = RGB(0x3a, 0x3a, 0x3a),
    .field = RGB(0x33, 0x33, 0x33),
    .edge = RGB(0x4a, 0x4a, 0x4a),
    .underEdge = RGB(0x8a, 0x8a, 0x8a),
    .hover = RGB(0x3a, 0x3a, 0x3a),
    .on = RGB(0x37, 0x42, 0x4c),
    .accent = RGB(0x4c, 0xb4, 0xff),
    .onAccent = RGB(0x08, 0x26, 0x3b),
    .tile = RGB(0x3a, 0x3d, 0x41),
    .stop = RGB(0xff, 0x99, 0xa4),
    .warning = RGB(0xfc, 0xe1, 0x00),
};

inline constexpr ThemeColors LIGHT_COLORS = {
    .title = RGB(0xf3, 0xf3, 0xf3),
    .bar = RGB(0xf3, 0xf3, 0xf3),
    .pane = RGB(0xfa, 0xfa, 0xfa),
    .text = RGB(0x1b, 0x1b, 0x1b),
    .dimText = RGB(0x5f, 0x5f, 0x5f),
    .disabledText = RGB(0xa5, 0xa5, 0xa5),
    .line = RGB(0xdc, 0xdc, 0xdc),
    .field = RGB(0xff, 0xff, 0xff),
    .edge = RGB(0xc8, 0xc8, 0xc8),
    .underEdge = RGB(0x86, 0x86, 0x86),
    .hover = RGB(0xe8, 0xe8, 0xe8),
    .on = RGB(0xdf, 0xe9, 0xf3),
    .accent = RGB(0x00, 0x67, 0xc0),
    .onAccent = RGB(0xff, 0xff, 0xff),
    .tile = RGB(0xe9, 0xeb, 0xee),
    .stop = RGB(0xc4, 0x2b, 0x1c),
    .warning = RGB(0x9d, 0x5d, 0x00),
};
