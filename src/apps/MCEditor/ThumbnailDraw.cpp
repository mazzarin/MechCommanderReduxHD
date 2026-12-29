#include "stdafx.h"
#include "Thumbnail.h"

#include <gdiplus.h>

// A picture from the program's resources, and drawn in a window: apart from the pictures themselves (Thumbnail.cpp),
// which build without Windows' drawing (mc_editor).

namespace
{
    /// <summary>How the drawn resources' pixels are: 32 bits.</summary>
    constexpr int PIXEL_BITS = 32;
    /// <summary>How much of a picture that can't be used shows.</summary>
    constexpr float FAINT = 0.35f;
}

Thumbnail Thumbnail::fromResource(UINT resource)
{
    Thumbnail picture;
    const auto bitmap =
        static_cast<HBITMAP>(LoadImageA(AfxFindResourceHandle(MAKEINTRESOURCE(resource), RT_BITMAP),
                                        MAKEINTRESOURCE(resource), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    DIBSECTION section = {};

    if (bitmap != nullptr && GetObject(bitmap, sizeof(section), &section) == sizeof(section) &&
        section.dsBm.bmBitsPixel == PIXEL_BITS)
    {
        picture._width = section.dsBm.bmWidth;
        picture._height = section.dsBm.bmHeight;
        const auto width = static_cast<size_t>(picture._width);
        const auto* bits = static_cast<const uint32_t*>(section.dsBm.bmBits);

        for (size_t row = static_cast<size_t>(picture._height); row-- > 0;)
        {
            picture._pixels.insert(picture._pixels.end(), bits + row * width, bits + (row + 1) * width);
        }
    }
    else
    {
        TRACE("Bitmap %u isn't a 32-bit one\n", resource);
    }

    DeleteObject(bitmap);
    return picture;
}

void Thumbnail::draw(HDC dc, const RECT& box, float largest, bool enabled) const
{
    if (isEmpty())
    {
        return;
    }

    const auto boxWidth = static_cast<float>(box.right - box.left);
    const auto boxHeight = static_cast<float>(box.bottom - box.top);
    const float scale = scaleIn(boxWidth, boxHeight, largest);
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
