#include "stdafx.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

#include <gdiplus.h>

namespace
{
    /// <summary>A command's icon: lines on a square grid, in SVG's path letters (M, L, C and Z, all absolute).</summary>
    struct CommandIcon
    {
        UINT command;
        const char* path;
    };

    /// <summary>The grid's size and the lines' width on it.</summary>
    constexpr float GRID_SIZE = 20.0f;
    constexpr float LINE_WIDTH = 1.25f;

    constexpr CommandIcon ICONS[] = {
        {ID_FILE_NEW, "M5 2.5L11.5 2.5L15 6L15 17.5L5 17.5ZM11.5 2.5L11.5 6L15 6"},
        {ID_FILE_OPEN, "M2.5 16L2.5 4.5L7.5 4.5L9.2 6.5L16 6.5L16 9M2.5 16L5.1 9L18 9L15.4 16Z"},
        {ID_FILE_SAVE, "M3.5 3.5L14.3 3.5L16.5 5.7L16.5 16.5L3.5 16.5ZM6.5 3.5L6.5 7.5L12.5 7.5L12.5 3.5"
                       "M6.5 16.5L6.5 11.5L13.5 11.5L13.5 16.5"},
        {ID_UNDO, "M7.5 4L4 7.5L7.5 11M4 7.5L11.6 7.5C13.92 7.5 15.8 9.38 15.8 11.7"
                  "C15.8 14.02 13.92 15.9 11.6 15.9L8 15.9"},
        {ID_REDO, "M12.5 4L16 7.5L12.5 11M16 7.5L8.4 7.5C6.08 7.5 4.2 9.38 4.2 11.7"
                  "C4.2 14.02 6.08 15.9 8.4 15.9L12 15.9"},
        {ID_TOOLS_SELECT, "M5 3L5 15.2L8.2 12.2L10.3 17L12.3 16.1L10.2 11.4L14.6 11.4Z"},
        {ID_TOOLS_SELECT_AREA, "M3.5 6.5L3.5 3.5L6.5 3.5M9 3.5L11.5 3.5M14 3.5L16.5 3.5L16.5 6.5M16.5 9L16.5 11.5"
                               "M16.5 14L16.5 16.5L13.5 16.5M11 16.5L8.5 16.5M6 16.5L3.5 16.5L3.5 13.5M3.5 11L3.5 8.5"},
        {ID_TOOLS_DRAG_VIEW, "M10 2.5L10 17.5M2.5 10L17.5 10M8 4.5L10 2.5L12 4.5M8 15.5L10 17.5L12 15.5M4.5 8L2.5 10"
                             "L4.5 12M15.5 8L17.5 10L15.5 12"},
        {ID_TOOLS_ZOOM_IN, "M8.5 3.5C5.74 3.5 3.5 5.74 3.5 8.5C3.5 11.26 5.74 13.5 8.5 13.5"
                           "C11.26 13.5 13.5 11.26 13.5 8.5C13.5 5.74 11.26 3.5 8.5 3.5M12.2 12.2L16.8 16.8M8.5 6.3"
                           "L8.5 10.7M6.3 8.5L10.7 8.5"},
        {ID_TOOLS_ZOOM_OUT, "M8.5 3.5C5.74 3.5 3.5 5.74 3.5 8.5C3.5 11.26 5.74 13.5 8.5 13.5"
                            "C11.26 13.5 13.5 11.26 13.5 8.5C13.5 5.74 11.26 3.5 8.5 3.5M12.2 12.2L16.8 16.8M6.3 8.5"
                            "L10.7 8.5"},
        {ID_TOOLS_SPRAY_TREES, "M7 3L3 9L5 9L2.5 13L11.5 13L9 9L11 9ZM7 13L7 17M14 6.5L12 9.7M14 6.5L17 11L15.5 11"
                               "L17.5 14L13.5 14M14 14L14 17"},
        {ID_TOOLS_ERASE, "M8 16.5L3.5 12L11.5 3.5L16.5 8.5L9 16.5ZM7 8.2L12 13.2M8 16.5L17 16.5"},
        {ID_TOOLS_ROTATE, "M15.8 7C14.29 4.18 10.97 2.88 7.95 3.92C4.93 4.96 3.11 8.04 3.66 11.18"
                          "C4.22 14.33 6.97 16.61 10.16 16.56C13.35 16.52 16.04 14.16 16.5 11M16.3 3L16.3 7.3"
                          "L12 7.3"},
        {ID_TOOLS_RAISE_VERTEX, "M3 15.5L10 12.5L17 15.5M10 10.5L10 3.5M7 6.5L10 3.5L13 6.5"},
        {ID_TOOLS_LOWER_VERTEX, "M3 12.5L10 15.5L17 12.5M10 3L10 10M7 7.5L10 10.5L13 7.5"},
        {ID_TOOLS_MAKE_HILLY, "M2 15.5C4.5 15.5 4.8 7.5 7.5 7.5C10.2 7.5 10.1 12.5 11.8 12.5C13.5 12.5 14 9.5 15.2 9.5"
                              "C16.4 9.5 16.7 15.5 18.2 15.5Z"},
        {ID_TOOLS_FLATTEN, "M2.5 14.5L17.5 14.5M2.5 11C4.5 11 4.7 8.5 6.5 8.5M17.5 11C15.5 11 15.3 8.5 13.5 8.5M10 4"
                           "L10 10M8 8L10 10L12 8"},
        {IDS_ASSIGN_A_SPECIFIC_HEIGHT, "M3 16.5L17 16.5M10 3.5L10 12.5M7.5 6L10 3.5L12.5 6M7.5 10L10 12.5L12.5 10"},
        {ID_TOOLS_LINK_BUILDINGS,
         "M8.3 11.7C9.47 12.84 11.33 12.84 12.5 11.7L15.5 8.7C16.4 7.51 16.28 5.83 15.22 4.78"
         "C14.17 3.72 12.49 3.6 11.3 4.5L10.3 5.5M11.7 8.3C10.53 7.16 8.67 7.16 7.5 8.3L4.5 11.3"
         "C3.6 12.49 3.72 14.17 4.78 15.22C5.83 16.28 7.51 16.4 8.7 15.5L9.7 14.5"},
        {ID_TOOLS_UNLINK_BUILDINGS,
         "M10.5 13.3L8.7 15.5C7.51 16.4 5.83 16.28 4.78 15.22C3.72 14.17 3.6 12.49 4.5 11.3"
         "L6.7 9.5M9.5 6.7L11.3 4.5C12.49 3.6 14.17 3.72 15.22 4.78C16.28 5.83 16.4 7.51 15.5 8.7"
         "L13.3 10.5M3.5 3.5L16.5 16.5"},
        {ID_TOOLS_DAMAGE, "M11 2.5L4.5 11L8.7 11L8 17.5L15.5 8.5L10.8 8.5Z"},
        {ID_TOOLS_REPAIR, "M16.5 6.2C16.88 7.67 16.4 9.22 15.25 10.22C14.11 11.22 12.5 11.48 11.1 10.9L6 16"
                          "C5.25 16.75 4.05 16.75 3.3 16C2.55 15.25 2.55 14.05 3.3 13.3L8.4 8.2"
                          "C7.82 6.8 8.08 5.19 9.08 4.05C10.08 2.9 11.63 2.42 13.1 2.8L10.8 5.1L11.3 8L14.2 8.5Z"},
        {ID_VIEW_GRIDLINES, "M3.5 3.5L16.5 3.5L16.5 16.5L3.5 16.5ZM8 3.5L8 16.5M12 3.5L12 16.5M3.5 8L16.5 8M3.5 12"
                            "L16.5 12"},
    };

    /// <summary>An icon that stands for no command, and its lines' width: a sign beside text has stronger ones.</summary>
    struct PlainIcon
    {
        EditorIcon icon;
        const char* path;
        float width = LINE_WIDTH;
    };

    constexpr float SIGN_WIDTH = 1.6f;

    constexpr PlainIcon PLAIN_ICONS[] = {
        {EditorIcon::Search, "M8.75 3.38C5.78 3.38 3.38 5.78 3.38 8.75C3.38 11.72 5.78 14.13 8.75 14.13"
                             "C11.72 14.13 14.13 11.72 14.13 8.75C14.13 5.78 11.72 3.38 8.75 3.38M12.75 12.75"
                             "L16.88 16.88"},
        {EditorIcon::Close, "M5 5L15 15M15 5L5 15"},
        {EditorIcon::Previous, "M4.38 12.5L10 6.88L15.63 12.5"},
        {EditorIcon::Next, "M4.38 7.5L10 13.13L15.63 7.5"},
        {EditorIcon::Stop,
         "M10 2C5.58 2 2 5.58 2 10C2 14.42 5.58 18 10 18C14.42 18 18 14.42 18 10"
         "C18 5.58 14.42 2 10 2M7.13 7.13L12.88 12.88M12.88 7.13L7.13 12.88",
         SIGN_WIDTH},
        {EditorIcon::Warning, "M10 2.75L18.13 17L1.88 17ZM10 8.13L10 12.25M10 14.5L10 14.75", SIGN_WIDTH},
    };

    /// <summary>The missions' icons, one person and two, in the lists' order.</summary>
    constexpr const char* MISSION_ICONS[] = {
        "M10 3.8C8.34 3.8 7 5.14 7 6.8C7 8.46 8.34 9.8 10 9.8C11.66 9.8 13 8.46 13 6.8C13 5.14 11.66 3.8 10 3.8Z"
        "M4 16.5C4 13.7 6.6 12 10 12C13.4 12 16 13.7 16 16.5Z",
        "M7.5 4.8C6.12 4.8 5 5.92 5 7.3C5 8.68 6.12 9.8 7.5 9.8C8.88 9.8 10 8.68 10 7.3C10 5.92 8.88 4.8 7.5 4.8Z"
        "M2.3 15.8C2.3 13.4 4.5 12 7.5 12C10.5 12 12.7 13.4 12.7 15.8ZM12.4 4.9C13.6 5.1 14.5 6.1 14.5 7.3"
        "C14.5 8.5 13.6 9.5 12.4 9.7M14.4 12.3C16.4 12.7 17.7 13.9 17.7 15.8L15.4 15.8",
    };

    /// <summary>An icon's size, and the size of its place, which sets how high the lists' lines are.</summary>
    constexpr int MISSION_ICON_SIZE = 16;
    constexpr int MISSION_ICON_PLACE = 22;
    constexpr int FINDING_ICON_SIZE = 14;
    constexpr int FINDING_ICON_PLACE = 18;
    /// <summary>A list's check box, and its place.</summary>
    constexpr int CHECK_BOX_SIZE = 14;
    constexpr int CHECK_BOX_PLACE = 18;

    /// <summary>Reads a path's letters and numbers into a GDI+ path.</summary>
    class PathReader
    {
    public:
        explicit PathReader(const char* text) : _next(text) {}

        /// <summary>Adds everything the text draws to <paramref name="path"/>.</summary>
        void addTo(Gdiplus::GraphicsPath& path)
        {
            Gdiplus::PointF current;

            while (*_next != 0)
            {
                switch (*_next++)
                {
                    case 'M':
                    {
                        path.StartFigure();
                        current = point();
                        break;
                    }

                    case 'L':
                    {
                        const Gdiplus::PointF end = point();
                        path.AddLine(current, end);
                        current = end;
                        break;
                    }

                    case 'C':
                    {
                        const Gdiplus::PointF first = point();
                        const Gdiplus::PointF second = point();
                        const Gdiplus::PointF end = point();
                        path.AddBezier(current, first, second, end);
                        current = end;
                        break;
                    }

                    case 'Z':
                    {
                        path.CloseFigure();
                        break;
                    }

                    default:
                        // The spaces between points.
                        break;
                }
            }
        }

    private:
        /// <summary>The next number.</summary>
        float number()
        {
            char* end = nullptr;
            const float value = std::strtof(_next, &end);
            _next = end;
            return value;
        }

        /// <summary>The next point.</summary>
        Gdiplus::PointF point()
        {
            const float x = number();
            const float y = number();
            return {x, y};
        }

        const char* _next;
    };

    /// <summary>Draws <paramref name="lines"/> in the middle of <paramref name="rect"/>, <paramref name="size"/> pixels across.</summary>
    void drawLines(Gdiplus::Graphics& graphics, const char* lines, const RECT& rect, int size, COLORREF color,
                   float width = LINE_WIDTH)
    {
        Gdiplus::GraphicsPath path;
        PathReader(lines).addTo(path);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.TranslateTransform(static_cast<float>((rect.left + rect.right - size) / 2),
                                    static_cast<float>((rect.top + rect.bottom - size) / 2));
        const float scale = static_cast<float>(size) / GRID_SIZE;
        graphics.ScaleTransform(scale, scale);
        Gdiplus::Pen pen(Gdiplus::Color(GetRValue(color), GetGValue(color), GetBValue(color)), width);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        graphics.DrawPath(&pen, &path);
    }

    const PlainIcon& plainIcon(EditorIcon icon)
    {
        return *std::ranges::find(PLAIN_ICONS, icon, &PlainIcon::icon);
    }

    /// <summary>
    /// Adds to <paramref name="images"/> a picture of <paramref name="lines"/>, <paramref name="size"/> pixels across in
    /// the middle of a place of <paramref name="place"/>.
    /// </summary>
    void addLines(CImageList& images, int place, const char* lines, int size, COLORREF color, float width = LINE_WIDTH)
    {
        Gdiplus::Bitmap picture(place, place, PixelFormat32bppARGB);

        {
            Gdiplus::Graphics graphics(&picture);
            drawLines(graphics, lines, CRect(0, 0, place, place), size, color, width);
        }

        HICON made = nullptr;
        picture.GetHICON(&made);
        images.Add(made);
        DestroyIcon(made);
    }
}

void drawCommandIcon(HDC dc, UINT command, const RECT& rect, int size, COLORREF color)
{
    const auto* icon = std::find_if(std::begin(ICONS), std::end(ICONS),
                                    [command](const CommandIcon& entry) { return entry.command == command; });

    if (icon == std::end(ICONS))
    {
        return;
    }

    Gdiplus::Graphics graphics(dc);
    drawLines(graphics, icon->path, rect, size, color);
}

void drawIcon(HDC dc, EditorIcon icon, const RECT& rect, int size, COLORREF color)
{
    const PlainIcon& drawn = plainIcon(icon);
    Gdiplus::Graphics graphics(dc);
    drawLines(graphics, drawn.path, rect, size, color, drawn.width);
}

void makeMissionIcons(CImageList& images)
{
    const EditorTheme& theme = EditorTheme::get();
    const int place = theme.scaled(MISSION_ICON_PLACE);
    images.Create(place, place, ILC_COLOR32, static_cast<int>(std::size(MISSION_ICONS)), 1);

    for (const char* icon : MISSION_ICONS)
    {
        addLines(images, place, icon, theme.scaled(MISSION_ICON_SIZE), theme.colors().dimText);
    }
}

void makeFindingIcons(CImageList& images)
{
    const EditorTheme& theme = EditorTheme::get();
    const ThemeColors& colors = theme.colors();
    const int place = theme.scaled(FINDING_ICON_PLACE);
    const std::pair<EditorIcon, COLORREF> signs[] = {{EditorIcon::Stop, colors.stop},
                                                     {EditorIcon::Warning, colors.warning}};
    images.Create(place, place, ILC_COLOR32, static_cast<int>(std::size(signs)), 1);

    for (const auto& [icon, color] : signs)
    {
        const PlainIcon& drawn = plainIcon(icon);
        addLines(images, place, drawn.path, theme.scaled(FINDING_ICON_SIZE), color, drawn.width);
    }
}

void makeCheckBoxes(CImageList& images)
{
    const EditorTheme& theme = EditorTheme::get();
    // The list's own ground, or the line's when it's picked, shows round the box.
    const COLORREF ground = theme.colors().field;
    const int place = theme.scaled(CHECK_BOX_PLACE);
    CRect box(0, 0, place, place);
    box.DeflateRect((place - theme.scaled(CHECK_BOX_SIZE)) / 2, (place - theme.scaled(CHECK_BOX_SIZE)) / 2);
    images.Create(place, place, ILC_COLOR24 | ILC_MASK, 2, 1);
    CWindowDC screen(nullptr);

    for (const bool ticked : {false, true})
    {
        CBitmap picture;
        picture.CreateCompatibleBitmap(&screen, place, place);

        {
            CDC dc;
            dc.CreateCompatibleDC(&screen);
            CBitmap* before = dc.SelectObject(&picture);
            dc.FillSolidRect(0, 0, place, place, ground);
            drawCheckMark(dc, box, ticked, true, false);
            dc.SelectObject(before);
        }

        images.Add(&picture, ground);
    }
}
