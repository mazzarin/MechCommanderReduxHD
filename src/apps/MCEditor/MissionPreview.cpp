#include "stdafx.h"
#include "MissionPreview.h"
#include "EditorTheme.h"
#include "sprite/MCHdPicture.h"
#include "terrain/MCMapPictures.h"

#include <limits>
#include <span>

namespace
{
    /// <summary>The colours of a minimap's palette.</summary>
    inline constexpr int32_t PREVIEW_COLORS = 256;

    /// <summary>The size of a TGA file's header.</summary>
    inline constexpr size_t TGA_HEADER_SIZE = 0x12;
    /// <summary>The header's image type byte, and the type of a colour-mapped image.</summary>
    inline constexpr size_t TGA_IMAGE_TYPE = 2;
    inline constexpr uint8_t TGA_COLOR_MAPPED = 1;
    /// <summary>The header's colour map length (16 bits).</summary>
    inline constexpr size_t TGA_COLOR_MAP_LENGTH = 5;
    /// <summary>The header's width and height (16 bits, signed as the editor reads them).</summary>
    inline constexpr size_t TGA_WIDTH = 12;
    inline constexpr size_t TGA_HEIGHT = 14;
    /// <summary>The colour map the picture takes: 256 blue, green, red triples.</summary>
    inline constexpr size_t TGA_COLOR_MAP_SIZE = PREVIEW_COLORS * 3;
    /// <summary>No colour of a minimap is see-through.</summary>
    inline constexpr int32_t NO_BACKGROUND = -1;

    /// <summary>The 16-bit value at <paramref name="offset"/> of <paramref name="bytes"/>.</summary>
    uint16_t readWord(const uint8_t* bytes, size_t offset)
    {
        return static_cast<uint16_t>(bytes[offset] | bytes[offset + 1] << 8);
    }

    /// <summary>The 1998 minimap <paramref name="tga"/> as a DIB section, or null when it can't be read.</summary>
    /// <remarks>
    /// EB-054 fixed: the original kept the last picture's size for an image of another kind, then copied its pixels from a
    /// null pointer.
    /// </remarks>
    HBITMAP bitmapOfTga(std::span<const uint8_t> tga)
    {
        constexpr size_t PIXELS = TGA_HEADER_SIZE + TGA_COLOR_MAP_SIZE;

        if (tga.size() < PIXELS || tga[TGA_IMAGE_TYPE] != TGA_COLOR_MAPPED ||
            readWord(tga.data(), TGA_COLOR_MAP_LENGTH) != PREVIEW_COLORS)
        {
            return nullptr;
        }

        const std::span<const uint8_t> colorMap = tga.subspan(TGA_HEADER_SIZE, TGA_COLOR_MAP_SIZE);
        const std::span<const uint8_t> pixels = tga.subspan(PIXELS);
        const auto width = static_cast<int16_t>(readWord(tga.data(), TGA_WIDTH));
        const auto height = static_cast<int16_t>(readWord(tga.data(), TGA_HEIGHT));

        if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width) * static_cast<size_t>(height))
        {
            return nullptr;
        }

        std::vector<uint8_t> room(sizeof(BITMAPINFOHEADER) + PREVIEW_COLORS * sizeof(RGBQUAD));
        auto* info = reinterpret_cast<BITMAPINFO*>(room.data());
        info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info->bmiHeader.biWidth = width;
        info->bmiHeader.biHeight = -height;
        info->bmiHeader.biPlanes = 1;
        info->bmiHeader.biBitCount = 8;

        for (size_t i = 0; i < PREVIEW_COLORS; i++)
        {
            info->bmiColors[i] = {
                .rgbBlue = colorMap[i * 3], .rgbGreen = colorMap[i * 3 + 1], .rgbRed = colorMap[i * 3 + 2]};
        }

        void* bits = nullptr;
        const HBITMAP bitmap = CreateDIBSection(nullptr, info, DIB_RGB_COLORS, &bits, nullptr, 0);

        if (bitmap == nullptr)
        {
            return nullptr;
        }

        // A DIB's rows take whole groups of four bytes, the file's only their own.
        const size_t rowBytes = (static_cast<size_t>(width) + 3) / 4 * 4;

        for (size_t row = 0; row < static_cast<size_t>(height); row++)
        {
            std::memcpy(static_cast<uint8_t*>(bits) + row * rowBytes, &pixels[row * static_cast<size_t>(width)],
                        static_cast<size_t>(width));
        }

        return bitmap;
    }
}

BEGIN_MESSAGE_MAP(MissionPreview, CStatic)
ON_WM_PAINT()
END_MESSAGE_MAP()

void MissionPreview::load(const CString& path, const std::optional<std::vector<uint8_t>>& bytes)
{
    const std::expected<MCHdPicture, std::string> own =
        ReadHdPictureFile(MCMapPictures::OwnPictureFile(static_cast<LPCTSTR>(path)));
    _picture = own.has_value()     ? Thumbnail(*own)
               : bytes.has_value() ? Thumbnail(bitmapOfTga(*bytes), NO_BACKGROUND)
                                   : Thumbnail();
}

void MissionPreview::OnPaint()
{
    CPaintDC dc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(dc.GetSafeHdc(), client);
    fillRect(paint.dc(), client, EditorTheme::get().colors().field);
    _picture.draw(paint.dc(), client, (std::numeric_limits<float>::max)(), true);
}
