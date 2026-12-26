#include "stdafx.h"
#include "EditorTheme.h"
#include "DialogTheme.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <uxtheme.h>

namespace
{
    /// <summary>Windows' own setting of its apps' colours, under HKEY_CURRENT_USER: 0 is dark, 1 light.</summary>
    constexpr char WINDOWS_THEME_KEY[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    constexpr char LIGHT_APPS_VALUE[] = "AppsUseLightTheme";

    constexpr ThemeColors DARK_COLORS = {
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

    constexpr ThemeColors LIGHT_COLORS = {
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

    /// <summary>The windows' font and its sizes in points.</summary>
    constexpr char FONT_FACE[] = "Segoe UI";
    constexpr int FONT_POINTS = 9;
    constexpr int SMALL_FONT_POINTS = 8;
    constexpr int POINTS_PER_INCH = 72;

    /// <summary>The first Windows build with a dark mode for native menus and scroll bars as it is asked for here (1903).</summary>
    constexpr DWORD DARK_MENUS_BUILD = 18362;
    /// <summary>uxtheme's functions for it, which it exports by number only: SetPreferredAppMode and FlushMenuThemes.</summary>
    constexpr WORD SET_PREFERRED_APP_MODE = 135;
    constexpr WORD FLUSH_MENU_THEMES = 136;
    /// <summary>SetPreferredAppMode's values: always dark, always light.</summary>
    constexpr int APP_MODE_DARK = 2;
    constexpr int APP_MODE_LIGHT = 3;
    /// <summary>The title bar attribute of dark colours, before and since Windows 10 2004.</summary>
    constexpr DWORD DARK_TITLE_ATTRIBUTE_BEFORE_2004 = 19;

    /// <summary>The build number of the Windows running.</summary>
    DWORD windowsBuild()
    {
        using GetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleA("ntdll.dll");
        const auto getVersion =
            ntdll != nullptr ? reinterpret_cast<GetVersion>(GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
        OSVERSIONINFOW version = {};
        version.dwOSVersionInfoSize = sizeof(version);
        return getVersion != nullptr && getVersion(&version) == 0 ? version.dwBuildNumber : 0;
    }

    /// <summary>The system's own colours, for its high contrast mode.</summary>
    ThemeColors systemColors()
    {
        return {
            .title = GetSysColor(COLOR_WINDOW),
            .bar = GetSysColor(COLOR_WINDOW),
            .pane = GetSysColor(COLOR_WINDOW),
            .text = GetSysColor(COLOR_WINDOWTEXT),
            .dimText = GetSysColor(COLOR_WINDOWTEXT),
            .disabledText = GetSysColor(COLOR_GRAYTEXT),
            .line = GetSysColor(COLOR_WINDOWTEXT),
            .field = GetSysColor(COLOR_WINDOW),
            .edge = GetSysColor(COLOR_WINDOWTEXT),
            .underEdge = GetSysColor(COLOR_WINDOWTEXT),
            .hover = GetSysColor(COLOR_WINDOW),
            .on = GetSysColor(COLOR_WINDOW),
            .accent = GetSysColor(COLOR_HIGHLIGHT),
            .onAccent = GetSysColor(COLOR_HIGHLIGHTTEXT),
            .tile = GetSysColor(COLOR_WINDOW),
            .stop = GetSysColor(COLOR_WINDOWTEXT),
            .warning = GetSysColor(COLOR_WINDOWTEXT),
        };
    }

    /// <summary>The system's high contrast mode is on.</summary>
    bool isHighContrast()
    {
        HIGHCONTRASTA contrast = {};
        contrast.cbSize = sizeof(contrast);
        return SystemParametersInfoA(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
               (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }

    /// <summary>Windows' apps are set to dark colours; an older Windows has no such setting, and light apps.</summary>
    bool isWindowsDark()
    {
        DWORD light = 0;
        DWORD size = sizeof(light);
        return RegGetValueA(HKEY_CURRENT_USER, WINDOWS_THEME_KEY, LIGHT_APPS_VALUE, RRF_RT_REG_DWORD, nullptr, &light,
                            &size) == ERROR_SUCCESS &&
               light == 0;
    }

    /// <summary>A GDI colour as GDI+ takes it.</summary>
    Gdiplus::Color toGdiplus(COLORREF color)
    {
        return Gdiplus::Color(GetRValue(color), GetGValue(color), GetBValue(color));
    }

    /// <summary>A rectangle's outline with rounded corners.</summary>
    void addRounded(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius)
    {
        const float diameter = (std::min)(radius * 2.0f, (std::min)(rect.Width, rect.Height));

        if (diameter <= 0.0f)
        {
            path.AddRectangle(rect);
            return;
        }

        const float right = rect.X + rect.Width - diameter;
        const float bottom = rect.Y + rect.Height - diameter;
        path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
        path.AddArc(right, rect.Y, diameter, diameter, 270.0f, 90.0f);
        path.AddArc(right, bottom, diameter, diameter, 0.0f, 90.0f);
        path.AddArc(rect.X, bottom, diameter, diameter, 90.0f, 90.0f);
        path.CloseFigure();
    }

    /// <summary>The ring or box a mark is drawn in when it isn't chosen: its fill and edge.</summary>
    struct MarkColors
    {
        COLORREF fill;
        COLORREF edge;
    };

    MarkColors emptyMarkColors(bool enabled, bool hot)
    {
        const EditorTheme& theme = EditorTheme::get();
        const ThemeColors& colors = theme.colors();

        if (hot && enabled)
        {
            return {colors.hover, theme.hotEdge(colors.underEdge)};
        }

        return {colors.field, enabled ? colors.underEdge : colors.edge};
    }

    /// <summary>A mark's outline sits this far inside its rectangle, on the pixels' middles.</summary>
    constexpr float HALF_PIXEL = 0.5f;
}

EditorTheme& EditorTheme::get()
{
    static EditorTheme theme;
    return theme;
}

void EditorTheme::start()
{
    const Gdiplus::GdiplusStartupInput input;

    if (Gdiplus::GdiplusStartup(&_gdiplus, &input, nullptr) != Gdiplus::Ok)
    {
        AfxMessageBox("GDI+ couldn't be started, so some of the editor's buttons won't show.", MB_OK | MB_ICONWARNING);
        _gdiplus = 0;
    }

    if (const HDC screen = ::GetDC(nullptr); screen != nullptr)
    {
        _dpi = GetDeviceCaps(screen, LOGPIXELSY);
        ::ReleaseDC(nullptr, screen);
    }

    const auto makeFont = [this](CFont& font, int points, int weight)
    {
        font.CreateFont(-MulDiv(points, _dpi, POINTS_PER_INCH), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                        FONT_FACE);
    };

    makeFont(_font, FONT_POINTS, FW_NORMAL);
    makeFont(_boldFont, FONT_POINTS, FW_SEMIBOLD);
    makeFont(_smallFont, SMALL_FONT_POINTS, FW_NORMAL);
    refresh();
    startDialogTheme();
}

void EditorTheme::stop()
{
    stopDialogTheme();
    _font.DeleteObject();
    _boldFont.DeleteObject();
    _smallFont.DeleteObject();

    if (_gdiplus != 0)
    {
        Gdiplus::GdiplusShutdown(_gdiplus);
        _gdiplus = 0;
    }
}

void EditorTheme::setDark(bool dark)
{
    _dark = dark;
    _chosen = true;
    refresh();
}

void EditorTheme::refresh()
{
    if (!_chosen)
    {
        _dark = isWindowsDark();
    }

    _highContrast = isHighContrast();

    if (_highContrast)
    {
        _colors = systemColors();
    }
    else
    {
        _colors = _dark ? DARK_COLORS : LIGHT_COLORS;
    }

    applyAppMode();
}

void EditorTheme::applyAppMode() const
{
    if (windowsBuild() < DARK_MENUS_BUILD)
    {
        return;
    }

    const HMODULE uxtheme = GetModuleHandleA("uxtheme.dll");

    if (uxtheme == nullptr)
    {
        return;
    }

    using SetPreferredAppMode = int(WINAPI*)(int);
    using FlushMenuThemes = void(WINAPI*)();
    const auto setMode =
        reinterpret_cast<SetPreferredAppMode>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(SET_PREFERRED_APP_MODE)));
    const auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(FLUSH_MENU_THEMES)));

    if (setMode != nullptr && flush != nullptr)
    {
        setMode(_dark ? APP_MODE_DARK : APP_MODE_LIGHT);
        flush();
    }
}

void EditorTheme::themeTitleBar(HWND window) const
{
    const BOOL dark = _dark && !isHighContrast() ? TRUE : FALSE;

    // An older Windows 10 knows it by another number; one older still by none, and keeps its own title bar.
    if (FAILED(DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark))))
    {
        DwmSetWindowAttribute(window, DARK_TITLE_ATTRIBUTE_BEFORE_2004, &dark, sizeof(dark));
    }

    // Windows 11's own title colour; Windows 10 refuses it.
    const COLORREF title = isHighContrast() ? DWMWA_COLOR_DEFAULT : _colors.title;
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &title, sizeof(title));

    // Windows 10 paints a title bar that shows already again only when the window is given or loses the keys.
    if (IsWindowVisible(window))
    {
        const BOOL active = GetActiveWindow() == window ? TRUE : FALSE;
        DefWindowProcA(window, WM_NCACTIVATE, active == FALSE ? TRUE : FALSE, 0);
        DefWindowProcA(window, WM_NCACTIVATE, active, 0);
    }
}

bool EditorTheme::usesDarkControls() const
{
    return _dark && !isHighContrast();
}

void EditorTheme::themeScrollBars(HWND window) const
{
    SetWindowTheme(window, usesDarkControls() ? L"DarkMode_Explorer" : L"Explorer", nullptr);
}

void fillRect(HDC dc, const RECT& rect, COLORREF color)
{
    const COLORREF old = SetBkColor(dc, color);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &rect, nullptr, 0, nullptr);
    SetBkColor(dc, old);
}

void fillRounded(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF edge, float edgeWidth)
{
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float inset = edgeWidth / 2.0f;
    const Gdiplus::RectF outline(
        static_cast<float>(rect.left) + inset - HALF_PIXEL, static_cast<float>(rect.top) + inset - HALF_PIXEL,
        static_cast<float>(rect.right - rect.left) - edgeWidth, static_cast<float>(rect.bottom - rect.top) - edgeWidth);
    Gdiplus::GraphicsPath path;
    addRounded(path, outline, static_cast<float>(radius));
    const Gdiplus::SolidBrush brush(toGdiplus(fill));
    graphics.FillPath(&brush, &path);
    const Gdiplus::Pen pen(toGdiplus(edge), edgeWidth);
    graphics.DrawPath(&pen, &path);
}

void drawChevron(HDC dc, const RECT& rect, COLORREF color)
{
    constexpr float HALF_WIDTH = 3.5f;
    constexpr float HALF_HEIGHT = 1.75f;
    constexpr float LINE_WIDTH = 1.2f;
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float scale = static_cast<float>(EditorTheme::get().scaled(100)) / 100.0f;
    const float x = static_cast<float>(rect.left + rect.right) / 2.0f;
    const float y = static_cast<float>(rect.top + rect.bottom) / 2.0f;
    const Gdiplus::PointF points[] = {{x - HALF_WIDTH * scale, y - HALF_HEIGHT * scale},
                                      {x, y + HALF_HEIGHT * scale},
                                      {x + HALF_WIDTH * scale, y - HALF_HEIGHT * scale}};
    Gdiplus::Pen pen(toGdiplus(color), LINE_WIDTH * scale);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    graphics.DrawLines(&pen, points, static_cast<INT>(std::size(points)));
}

void drawRadioMark(HDC dc, const RECT& rect, bool chosen, bool enabled, bool hot)
{
    // The dot in a chosen ring, as a part of the ring.
    constexpr float DOT_SIZE = 0.42f;
    const ThemeColors& colors = EditorTheme::get().colors();
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const auto size = static_cast<float>((std::min)(rect.right - rect.left, rect.bottom - rect.top)) - 1.0f;
    const auto x = static_cast<float>(rect.left);
    const auto y = static_cast<float>(rect.top);
    const Gdiplus::RectF ring(x, y, size, size);

    if (!chosen)
    {
        const MarkColors empty = emptyMarkColors(enabled, hot);
        const Gdiplus::SolidBrush brush(toGdiplus(empty.fill));
        graphics.FillEllipse(&brush, ring);
        const Gdiplus::Pen pen(toGdiplus(empty.edge));
        graphics.DrawEllipse(&pen, ring);
        return;
    }

    const Gdiplus::SolidBrush brush(toGdiplus(enabled ? colors.accent : colors.edge));
    graphics.FillEllipse(&brush, ring);
    const float dot = size * DOT_SIZE;
    const float inset = (size - dot) / 2.0f;
    const Gdiplus::SolidBrush dotBrush(toGdiplus(enabled ? colors.onAccent : colors.disabledText));
    graphics.FillEllipse(&dotBrush, x + inset, y + inset, dot, dot);
}

void drawCheckMark(HDC dc, const RECT& rect, bool checked, bool enabled, bool hot)
{
    constexpr int CORNER = 3;
    // The tick's three points and its width, as parts of the box.
    constexpr Gdiplus::REAL TICK[][2] = {{0.24f, 0.52f}, {0.43f, 0.70f}, {0.77f, 0.31f}};
    constexpr float TICK_WIDTH = 0.11f;
    const EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();

    if (!checked)
    {
        const MarkColors empty = emptyMarkColors(enabled, hot);
        fillRounded(dc, rect, theme.scaled(CORNER), empty.fill, empty.edge);
        return;
    }

    const COLORREF box = enabled ? colors.accent : colors.edge;
    fillRounded(dc, rect, theme.scaled(CORNER), box, box);
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const auto size = static_cast<float>((std::min)(rect.right - rect.left, rect.bottom - rect.top));
    Gdiplus::PointF points[std::size(TICK)];

    for (size_t i = 0; i < std::size(TICK); i++)
    {
        points[i] = {static_cast<float>(rect.left) + TICK[i][0] * size - HALF_PIXEL,
                     static_cast<float>(rect.top) + TICK[i][1] * size - HALF_PIXEL};
    }

    Gdiplus::Pen pen(toGdiplus(enabled ? colors.onAccent : colors.disabledText), size * TICK_WIDTH);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    graphics.DrawLines(&pen, points, static_cast<INT>(std::size(points)));
}

BufferedPaint::BufferedPaint(HDC target, const RECT& area)
    : _target(target)
    , _area(area)
    , _dc(CreateCompatibleDC(target))
    , _bitmap(CreateCompatibleBitmap(target, (std::max)(area.right - area.left, 1L),
                                     (std::max)(area.bottom - area.top, 1L)))
    , _oldBitmap(SelectObject(_dc, _bitmap))
{
    SetViewportOrgEx(_dc, -area.left, -area.top, nullptr);
}

BufferedPaint::~BufferedPaint()
{
    BitBlt(_target, _area.left, _area.top, _area.right - _area.left, _area.bottom - _area.top, _dc, _area.left,
           _area.top, SRCCOPY);
    SelectObject(_dc, _oldBitmap);
    DeleteObject(_bitmap);
    DeleteDC(_dc);
}
