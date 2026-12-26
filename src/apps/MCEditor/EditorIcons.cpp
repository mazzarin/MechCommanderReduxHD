#include "stdafx.h"
#include "EditorIcons.h"
#include "EditorTheme.h"

#include <gdiplus.h>

namespace
{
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
                   float width = ICON_LINE_WIDTH)
    {
        Gdiplus::GraphicsPath path;
        PathReader(lines).addTo(path);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.TranslateTransform(static_cast<float>((rect.left + rect.right - size) / 2),
                                    static_cast<float>((rect.top + rect.bottom - size) / 2));
        const float scale = static_cast<float>(size) / ICON_GRID_SIZE;
        graphics.ScaleTransform(scale, scale);
        Gdiplus::Pen pen(Gdiplus::Color(GetRValue(color), GetGValue(color), GetBValue(color)), width);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        graphics.DrawPath(&pen, &path);
    }

    /// <summary>
    /// Adds to <paramref name="images"/> a picture of <paramref name="lines"/>, <paramref name="size"/> pixels across in
    /// the middle of a place of <paramref name="place"/>.
    /// </summary>
    void addLines(CImageList& images, int place, const char* lines, int size, COLORREF color,
                  float width = ICON_LINE_WIDTH)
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
    const char* lines = commandIconLines(command);

    if (lines == nullptr)
    {
        return;
    }

    Gdiplus::Graphics graphics(dc);
    drawLines(graphics, lines, rect, size, color);
}

void drawIcon(HDC dc, EditorIcon icon, const RECT& rect, int size, COLORREF color)
{
    const IconLines drawn = plainIconLines(icon);
    Gdiplus::Graphics graphics(dc);
    drawLines(graphics, drawn.path, rect, size, color, drawn.width);
}

void makeMissionIcons(CImageList& images)
{
    const EditorTheme& theme = EditorTheme::get();
    const int place = theme.scaled(MISSION_ICON_PLACE);
    images.Create(place, place, ILC_COLOR32, static_cast<int>(std::size(MISSION_ICON_LINES)), 1);

    for (const char* icon : MISSION_ICON_LINES)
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
        const IconLines drawn = plainIconLines(icon);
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
