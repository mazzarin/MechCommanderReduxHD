#include "stdafx.h"
#include "Thumbnail.h"
#include "sprite/MCHdPicture.h"

#include <gdiplus.h>

namespace
{
    constexpr uint32_t OPAQUE_ALPHA = 0xff000000;
    /// <summary>How much of a picture that can't be used shows.</summary>
    constexpr float FAINT = 0.35f;
    /// <summary>The largest side kept of an HD picture: enough for the sharpest screens' lists.</summary>
    constexpr int LARGEST_SIDE = 320;
    /// <summary>How much larger an HD picture is shown than the 1998 art, which blurs when enlarged.</summary>
    constexpr float HD_LARGEST = 2.0f;
    /// <summary>A pixel's channels: 8 bits each.</summary>
    constexpr int CHANNELS = 4;
    constexpr int CHANNEL_BITS = 8;
    constexpr uint32_t CHANNEL_MASK = 0xff;

    /// <summary>
    /// <paramref name="pixels"/> at half the size each way, each the average of four; a last odd row or column goes.
    /// </summary>
    std::vector<uint32_t> halved(const std::vector<uint32_t>& pixels, int width, int height)
    {
        const int halfWidth = width / 2;
        const int halfHeight = height / 2;
        std::vector<uint32_t> half(static_cast<size_t>(halfWidth) * static_cast<size_t>(halfHeight));

        for (int y = 0; y < halfHeight; y++)
        {
            const uint32_t* above = &pixels[static_cast<size_t>(y) * 2 * static_cast<size_t>(width)];
            const uint32_t* below = above + width;

            for (int x = 0; x < halfWidth; x++)
            {
                uint32_t& pixel =
                    half[static_cast<size_t>(y) * static_cast<size_t>(halfWidth) + static_cast<size_t>(x)];

                for (int channel = 0; channel < CHANNELS; channel++)
                {
                    const int shift = channel * CHANNEL_BITS;
                    const uint32_t sum =
                        (above[x * 2] >> shift & CHANNEL_MASK) + (above[x * 2 + 1] >> shift & CHANNEL_MASK) +
                        (below[x * 2] >> shift & CHANNEL_MASK) + (below[x * 2 + 1] >> shift & CHANNEL_MASK);
                    pixel |= (sum + 2) / 4 << shift;
                }
            }
        }

        return half;
    }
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

Thumbnail Thumbnail::fromResource(UINT resource)
{
    Thumbnail picture;
    const auto bitmap =
        static_cast<HBITMAP>(LoadImageA(AfxFindResourceHandle(MAKEINTRESOURCE(resource), RT_BITMAP),
                                        MAKEINTRESOURCE(resource), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    DIBSECTION section = {};

    if (bitmap != nullptr && GetObject(bitmap, sizeof(section), &section) == sizeof(section) &&
        section.dsBm.bmBitsPixel == CHANNELS * CHANNEL_BITS)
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

Thumbnail::Thumbnail(const MCHdPicture& picture)
    : _pixels(static_cast<size_t>(picture.Width) * static_cast<size_t>(picture.Height))
    , _width(picture.Width)
    , _height(picture.Height)
{
    for (size_t i = 0; i < _pixels.size(); i++)
    {
        const uint8_t* rgba = &picture.Rgba[i * CHANNELS];
        _pixels[i] = static_cast<uint32_t>(rgba[3]) << 24 | static_cast<uint32_t>(rgba[0]) << 16 |
                     static_cast<uint32_t>(rgba[1]) << 8 | static_cast<uint32_t>(rgba[2]);
    }

    float scale = static_cast<float>(picture.Scale);

    while ((std::max)(_width, _height) > LARGEST_SIDE && (std::min)(_width, _height) > 1)
    {
        _pixels = halved(_pixels, _width, _height);
        _width /= 2;
        _height /= 2;
        scale /= 2.0f;
    }

    _largest = HD_LARGEST / scale;
}

void Thumbnail::shareScale(const std::vector<Thumbnail*>& pictures)
{
    // Their sizes in 1998's pixels, of which each picture has its own number (_largest).
    float width = 0.0f;
    float height = 0.0f;

    for (const Thumbnail* picture : pictures)
    {
        width = (std::max)(width, static_cast<float>(picture->_width) * picture->_largest);
        height = (std::max)(height, static_cast<float>(picture->_height) * picture->_largest);
    }

    for (Thumbnail* picture : pictures)
    {
        picture->_fitWidth = width / picture->_largest;
        picture->_fitHeight = height / picture->_largest;
    }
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
        (std::min)({boxWidth / (std::max)(_fitWidth, static_cast<float>(_width)),
                    boxHeight / (std::max)(_fitHeight, static_cast<float>(_height)), largest * _largest});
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
