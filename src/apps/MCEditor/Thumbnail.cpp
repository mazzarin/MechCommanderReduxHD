#include "stdafx.h"
#include "Thumbnail.h"

#include <gdiplus.h>

namespace
{
    constexpr uint32_t OPAQUE_ALPHA = 0xff000000;
    /// <summary>How much of a picture that can't be used shows.</summary>
    constexpr float FAINT = 0.35f;
}

Thumbnail::Thumbnail(HBITMAP bitmap, int32_t background)
{
    if (bitmap == nullptr)
    {
        return;
    }

    DIBSECTION section = {};

    if (GetObject(bitmap, sizeof(section), &section) == sizeof(section) && section.dsBm.bmBitsPixel == 8)
    {
        // The colours are read through a DC the bitmap is in.
        RGBQUAD colors[256] = {};
        const HDC dc = CreateCompatibleDC(nullptr);
        const HGDIOBJ old = SelectObject(dc, bitmap);
        GetDIBColorTable(dc, 0, static_cast<UINT>(std::size(colors)), colors);
        GdiFlush();
        SelectObject(dc, old);
        DeleteDC(dc);
        _width = section.dsBm.bmWidth;
        _height = section.dsBm.bmHeight;
        _pixels.resize(static_cast<size_t>(_width) * static_cast<size_t>(_height));
        const auto* bits = static_cast<const uint8_t*>(section.dsBm.bmBits);

        for (int y = 0; y < _height; y++)
        {
            const uint8_t* line = bits + static_cast<size_t>(y) * static_cast<size_t>(section.dsBm.bmWidthBytes);

            for (int x = 0; x < _width; x++)
            {
                const uint8_t index = line[x];
                const RGBQUAD& color = colors[index];
                _pixels[static_cast<size_t>(y) * static_cast<size_t>(_width) + static_cast<size_t>(x)] =
                    index == background
                        ? 0
                        : OPAQUE_ALPHA | static_cast<uint32_t>(color.rgbRed) << 16 |
                              static_cast<uint32_t>(color.rgbGreen) << 8 | static_cast<uint32_t>(color.rgbBlue);
            }
        }
    }

    DeleteObject(bitmap);
}

void Thumbnail::draw(HDC dc, const RECT& box, float largest, bool enabled) const
{
    if (isEmpty())
    {
        return;
    }

    const auto boxWidth = static_cast<float>(box.right - box.left);
    const auto boxHeight = static_cast<float>(box.bottom - box.top);
    const float scale =
        (std::min)({boxWidth / static_cast<float>(_width), boxHeight / static_cast<float>(_height), largest});
    const float width = static_cast<float>(_width) * scale;
    const float height = static_cast<float>(_height) * scale;
    // GDI+ only reads the pixels, though it takes them as writable.
    Gdiplus::Bitmap picture(_width, _height, _width * static_cast<INT>(sizeof(uint32_t)), PixelFormat32bppPARGB,
                            const_cast<BYTE*>(reinterpret_cast<const BYTE*>(_pixels.data())));
    const Gdiplus::ColorMatrix faint = {
        {{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, FAINT, 0}, {0, 0, 0, 0, 1}}};
    Gdiplus::ImageAttributes attributes;

    if (!enabled)
    {
        attributes.SetColorMatrix(&faint);
    }

    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    const Gdiplus::RectF place(std::floor(static_cast<float>(box.left) + (boxWidth - width) / 2.0f),
                               std::floor(static_cast<float>(box.top) + (boxHeight - height) / 2.0f), width, height);
    graphics.DrawImage(&picture, place, 0.0f, 0.0f, static_cast<float>(_width), static_cast<float>(_height),
                       Gdiplus::UnitPixel, &attributes);
}
