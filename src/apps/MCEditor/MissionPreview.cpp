#include "stdafx.h"
#include "MissionPreview.h"
#include "EditorTheme.h"
#include "sprite/MCHdPicture.h"
#include "terrain/MCMapPictures.h"

#include <array>
#include <limits>

namespace
{
    /// <summary>The colours of a minimap's palette.</summary>
    inline constexpr int32_t PREVIEW_COLORS = 256;

    /// <summary>The size of a TGA file's header.</summary>
    inline constexpr UINT TGA_HEADER_SIZE = 0x12;
    /// <summary>The header's image type byte, and the type of a colour-mapped image.</summary>
    inline constexpr size_t TGA_IMAGE_TYPE = 2;
    inline constexpr uint8_t TGA_COLOR_MAPPED = 1;
    /// <summary>The header's colour map length (16 bits).</summary>
    inline constexpr size_t TGA_COLOR_MAP_LENGTH = 5;
    /// <summary>The header's width and height (16 bits, signed as the editor reads them).</summary>
    inline constexpr size_t TGA_WIDTH = 12;
    inline constexpr size_t TGA_HEIGHT = 14;
    /// <summary>The colour map the picture takes: 256 blue, green, red triples.</summary>
    inline constexpr UINT TGA_COLOR_MAP_SIZE = PREVIEW_COLORS * 3;
    /// <summary>No colour of a minimap is see-through.</summary>
    inline constexpr int32_t NO_BACKGROUND = -1;

    /// <summary>The 16-bit value at <paramref name="offset"/> of <paramref name="bytes"/>.</summary>
    uint16_t readWord(const uint8_t* bytes, size_t offset)
    {
        return static_cast<uint16_t>(bytes[offset] | bytes[offset + 1] << 8);
    }

    /// <summary>The 1998 minimap at <paramref name="path"/> as a DIB section, or null when it can't be read.</summary>
    /// <remarks>
    /// EB-054 fixed: the original kept the last picture's size for an image of another kind, then copied its pixels from a
    /// null pointer.
    /// </remarks>
    HBITMAP bitmapOfTga(const CString& path)
    {
        CFile file;

        if (!file.Open(path, CFile::modeRead | CFile::shareDenyNone))
        {
            return nullptr;
        }

        std::array<uint8_t, TGA_HEADER_SIZE> header{};
        std::array<uint8_t, TGA_COLOR_MAP_SIZE> colorMap{};

        if (file.Read(header.data(), TGA_HEADER_SIZE) != TGA_HEADER_SIZE ||
            header[TGA_IMAGE_TYPE] != TGA_COLOR_MAPPED ||
            readWord(header.data(), TGA_COLOR_MAP_LENGTH) != PREVIEW_COLORS ||
            file.Read(colorMap.data(), TGA_COLOR_MAP_SIZE) != TGA_COLOR_MAP_SIZE)
        {
            return nullptr;
        }

        const auto width = static_cast<int16_t>(readWord(header.data(), TGA_WIDTH));
        const auto height = static_cast<int16_t>(readWord(header.data(), TGA_HEIGHT));

        if (width <= 0 || height <= 0)
        {
            return nullptr;
        }

        const size_t size = static_cast<size_t>(width) * static_cast<size_t>(height);

        if (file.GetLength() - file.GetPosition() < size)
        {
            return nullptr;
        }

        std::vector<uint8_t> pixels(size);

        if (file.Read(pixels.data(), static_cast<UINT>(pixels.size())) != pixels.size())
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

void MissionPreview::load(const CString& path)
{
    try
    {
        const std::expected<MCHdPicture, std::string> own =
            ReadHdPictureFile(MCMapPictures::OwnPictureFile(static_cast<LPCTSTR>(path)));
        _picture = own.has_value() ? Thumbnail(*own) : Thumbnail(bitmapOfTga(path), NO_BACKGROUND);
    }
    catch (CFileException* exception)
    {
        // A read that fails half way: the mission can still be opened, or say why it can't.
        TRACE("The minimap %s can't be read (%d)\n", static_cast<LPCTSTR>(path), exception->m_cause);
        exception->Delete();
        _picture = {};
    }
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
