#include "PortableDraw.h"

#ifndef _WIN32

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

struct HPEN__
{
    int style;
    int width;
    COLORREF color;
};

namespace
{
    /// <summary>A dashed pen's dash and the gap after it, in pixels.</summary>
    constexpr int DASH = 18;
    constexpr int GAP = 6;

    /// <summary>The digits' size, the space after each, and their rows, the leftmost pixel in the highest bit.</summary>
    constexpr int32_t DIGIT_WIDTH = 5;
    constexpr int32_t DIGIT_HEIGHT = 7;
    constexpr int32_t DIGIT_STEP = DIGIT_WIDTH + 1;
    constexpr uint8_t DIGITS[][DIGIT_HEIGHT] = {
        {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}, {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e},
        {0x0e, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1f}, {0x0e, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0e},
        {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}, {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e},
        {0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e}, {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
        {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}, {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c},
    };

    constexpr uint8_t MINUS[DIGIT_HEIGHT] = {0, 0, 0, 0x1f, 0, 0, 0};

    /// <summary>The pens made and not deleted.</summary>
    std::vector<std::unique_ptr<HPEN__>>& pens()
    {
        static std::vector<std::unique_ptr<HPEN__>> made;
        return made;
    }

    /// <summary>A bitmap CreateDIBSection made: its rows are in memory from the top or the bottom.</summary>
    struct Dib
    {
        int32_t width = 0;
        int32_t height = 0;
        int32_t stride = 0;
        bool isTopDown = false;
        std::array<RGBQUAD, 256> colors{};
        std::vector<uint8_t> pixels;

        uint8_t* row(int32_t y) { return pixels.data() + static_cast<size_t>(isTopDown ? y : height - 1 - y) * stride; }
    };

    /// <summary>The bitmaps made and not deleted. The pictures are drawn on the window's thread only.</summary>
    std::vector<std::unique_ptr<Dib>>& dibs()
    {
        static std::vector<std::unique_ptr<Dib>> made;
        return made;
    }

    /// <summary>The bitmap <paramref name="object"/> is, or null.</summary>
    Dib* dibOf(HGDIOBJ object)
    {
        const auto found = std::ranges::find_if(dibs(), [object](const auto& dib) { return dib.get() == object; });
        return found != dibs().end() ? found->get() : nullptr;
    }

    constexpr BYTE redOf(COLORREF color)
    {
        return static_cast<BYTE>(color);
    }

    constexpr BYTE greenOf(COLORREF color)
    {
        return static_cast<BYTE>(color >> 8);
    }

    constexpr BYTE blueOf(COLORREF color)
    {
        return static_cast<BYTE>(color >> 16);
    }

    /// <summary>The value of the canvas's colour nearest <paramref name="color"/>.</summary>
    uint8_t nearest(const HDC__& dc, COLORREF color)
    {
        size_t best = 0;
        int32_t least = (std::numeric_limits<int32_t>::max)();

        for (size_t i = 0; i < dc.colors.size(); i++)
        {
            const RGBQUAD& candidate = dc.colors[i];
            const int32_t red = candidate.rgbRed - redOf(color);
            const int32_t green = candidate.rgbGreen - greenOf(color);
            const int32_t blue = candidate.rgbBlue - blueOf(color);

            if (const int32_t far2 = red * red + green * green + blue * blue; far2 < least)
            {
                least = far2;
                best = i;
            }
        }

        return static_cast<uint8_t>(best);
    }

    void setPixel(const HDC__& dc, int32_t x, int32_t y, uint8_t value)
    {
        if (x >= 0 && x < dc.width && y >= 0 && y < dc.height)
        {
            dc.pixels[static_cast<size_t>(y) * dc.width + x] = value;
        }
    }

    /// <summary>
    /// Draws from <paramref name="from"/> to before <paramref name="to"/> with the pen. A wide one's pixel is a square, to
    /// the point's left and above it for the odd one.
    /// </summary>
    void drawLine(const HDC__& dc, POINT from, const POINT& to)
    {
        if (dc.pen == nullptr)
        {
            return;
        }

        const int32_t width = (std::max)(dc.pen->width, 1);

        // One that passes the canvas by, as most of a map's marks do, has nothing to draw. One that only starts or ends off
        // it, as a link's to a building at the map's other end, is walked all the same: a few thousand steps.
        if ((std::max)(from.x, to.x) + width < 0 || (std::min)(from.x, to.x) - width >= dc.width ||
            (std::max)(from.y, to.y) + width < 0 || (std::min)(from.y, to.y) - width >= dc.height)
        {
            return;
        }

        const int32_t across = std::abs(to.x - from.x);
        const int32_t down = -std::abs(to.y - from.y);
        const int32_t stepX = from.x < to.x ? 1 : -1;
        const int32_t stepY = from.y < to.y ? 1 : -1;
        const uint8_t ink = nearest(dc, dc.pen->color);
        const uint8_t behind = nearest(dc, dc.background);
        int32_t error = across + down;

        for (int32_t drawn = 0; from.x != to.x || from.y != to.y; drawn++)
        {
            const bool inGap = dc.pen->style == PS_DASH && drawn % (DASH + GAP) >= DASH;

            if (!inGap || dc.backgroundMode == OPAQUE)
            {
                for (int32_t i = 0; i < width * width; i++)
                {
                    setPixel(dc, from.x - width / 2 + i % width, from.y - width / 2 + i / width, inGap ? behind : ink);
                }
            }

            const int32_t twice = 2 * error;

            if (twice >= down)
            {
                error += down;
                from.x += stepX;
            }

            if (twice <= across)
            {
                error += across;
                from.y += stepY;
            }
        }
    }
}

HPEN CreatePen(int style, int width, COLORREF color)
{
    return pens().emplace_back(std::make_unique<HPEN__>(HPEN__{style, width, color})).get();
}

void portableDeleteDrawn(HGDIOBJ object)
{
    std::erase_if(pens(), [object](const auto& pen) { return pen.get() == object; });
    std::erase_if(dibs(), [object](const auto& dib) { return dib.get() == object; });
}

HDC CreateCompatibleDC(HDC)
{
    return new HDC__();
}

BOOL DeleteDC(HDC dc)
{
    delete dc;
    return TRUE;
}

HBITMAP CreateDIBSection(HDC, const BITMAPINFO* info, UINT, void** bits, HANDLE, DWORD)
{
    constexpr int32_t ROW_ALIGNMENT = 4;
    const BITMAPINFOHEADER& header = info->bmiHeader;

    if (header.biBitCount != CHAR_BIT || header.biWidth <= 0 || header.biHeight == 0)
    {
        return nullptr;
    }

    const auto& dib = dibs().emplace_back(std::make_unique<Dib>());
    dib->width = header.biWidth;
    dib->height = std::abs(header.biHeight);
    dib->stride = (dib->width + ROW_ALIGNMENT - 1) / ROW_ALIGNMENT * ROW_ALIGNMENT;
    dib->isTopDown = header.biHeight < 0;
    std::copy_n(info->bmiColors, dib->colors.size(), dib->colors.begin());
    dib->pixels.resize(static_cast<size_t>(dib->stride) * dib->height);
    *bits = dib->pixels.data();
    return reinterpret_cast<HBITMAP>(dib.get());
}

int GetObject(HGDIOBJ object, int size, DIBSECTION* section)
{
    Dib* const dib = dibOf(object);

    if (dib == nullptr)
    {
        return 0;
    }

    section->dsBm = {.bmWidth = dib->width,
                     .bmHeight = dib->height,
                     .bmWidthBytes = dib->stride,
                     .bmBitsPixel = CHAR_BIT,
                     .bmBits = dib->pixels.data()};
    return size;
}

UINT GetDIBColorTable(HDC dc, UINT first, UINT count, RGBQUAD* colors)
{
    const Dib* const dib = dibOf(dc->bitmap);

    if (dib == nullptr || first >= dib->colors.size())
    {
        return 0;
    }

    const UINT copied = (std::min)(count, static_cast<UINT>(dib->colors.size()) - first);
    std::copy_n(dib->colors.begin() + first, copied, colors);
    return copied;
}

BOOL StretchBlt(HDC to, int x, int y, int width, int height, HDC from, int fromX, int fromY, int fromWidth,
                int fromHeight, DWORD)
{
    Dib* const target = dibOf(to->bitmap);
    Dib* const source = dibOf(from->bitmap);

    if (target == nullptr || source == nullptr || width <= 0 || height <= 0)
    {
        return FALSE;
    }

    for (int row = (std::max)(-y, 0); row < (std::min)(height, target->height - y); row++)
    {
        const int sourceRow = fromY + row * fromHeight / height;

        for (int column = (std::max)(-x, 0); column < (std::min)(width, target->width - x); column++)
        {
            const int sourceColumn = fromX + column * fromWidth / width;

            if (sourceRow >= 0 && sourceRow < source->height && sourceColumn >= 0 && sourceColumn < source->width)
            {
                target->row(y + row)[x + column] = source->row(sourceRow)[sourceColumn];
            }
        }
    }

    return TRUE;
}

HGDIOBJ SelectObject(HDC dc, HGDIOBJ object)
{
    if (dibOf(object) != nullptr || (object == nullptr && dc->bitmap != nullptr))
    {
        return std::exchange(dc->bitmap, static_cast<HBITMAP>(object));
    }

    return std::exchange(dc->pen, static_cast<HPEN>(object));
}

BOOL Polyline(HDC dc, const POINT* points, int count)
{
    for (int i = 1; i < count; i++)
    {
        drawLine(*dc, points[i - 1], points[i]);
    }

    return TRUE;
}

BOOL MoveToEx(HDC dc, int x, int y, POINT* before)
{
    if (before != nullptr)
    {
        *before = dc->at;
    }

    dc->at = {x, y};
    return TRUE;
}

BOOL LineTo(HDC dc, int x, int y)
{
    const POINT to = {x, y};
    drawLine(*dc, dc->at, to);
    dc->at = to;
    return TRUE;
}

COLORREF SetBkColor(HDC dc, COLORREF color)
{
    return std::exchange(dc->background, color);
}

int SetBkMode(HDC dc, int mode)
{
    return std::exchange(dc->backgroundMode, mode);
}

BOOL ExtTextOutA(HDC dc, int, int, UINT options, const RECT* area, const char*, UINT, const int*)
{
    if (area == nullptr || (options & ETO_OPAQUE) == 0)
    {
        return FALSE;
    }

    const uint8_t fill = nearest(*dc, dc->background);

    for (int32_t y = area->top; y < area->bottom; y++)
    {
        for (int32_t x = area->left; x < area->right; x++)
        {
            setPixel(*dc, x, y, fill);
        }
    }

    return TRUE;
}

BOOL TextOutA(HDC dc, int x, int y, const char* text, int length)
{
    const uint8_t ink = nearest(*dc, RGB(0, 0, 0));

    for (const char character : std::string_view(text, static_cast<size_t>(length)))
    {
        const bool isDigit = character >= '0' && character <= '9';

        if (isDigit || character == '-')
        {
            const uint8_t* const rows = isDigit ? DIGITS[character - '0'] : MINUS;

            for (int32_t i = 0; i < DIGIT_WIDTH * DIGIT_HEIGHT; i++)
            {
                if ((rows[i / DIGIT_WIDTH] >> (DIGIT_WIDTH - 1 - i % DIGIT_WIDTH) & 1) != 0)
                {
                    setPixel(*dc, x + i % DIGIT_WIDTH, y + i / DIGIT_WIDTH, ink);
                }
            }
        }

        x += DIGIT_STEP;
    }

    return TRUE;
}

#endif
