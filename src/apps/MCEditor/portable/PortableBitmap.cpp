#include "PortableBitmap.h"
#include "PortableDraw.h"

#include "../resource.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace
{
    /// <summary>The bitmaps' files, a constant each (editor_resources.cmake).</summary>
#include "EditorBitmaps.inc"

    /// <summary>The size of a bitmap file's own header, before the bitmap's (BITMAPFILEHEADER).</summary>
    constexpr size_t FILE_HEADER_SIZE = 14;
    /// <summary>Where that header says the pixels start.</summary>
    constexpr size_t PIXELS_OFFSET = 10;
    /// <summary>The colours of an 8-bit bitmap.</summary>
    constexpr DWORD COLORS = 0x100;
    /// <summary>What a row of a bitmap file is padded to.</summary>
    constexpr size_t ROW_ALIGNMENT = 4;
}

HANDLE portableLoadImage(HINSTANCE, const char* name, UINT type, int, int, UINT)
{
    const auto id = static_cast<UINT>(reinterpret_cast<uintptr_t>(name));
    const auto found = std::ranges::find(BITMAPS, id, &BitmapResource::id);
    return type != IMAGE_BITMAP || found == std::end(BITMAPS) ? nullptr : const_cast<uint8_t*>(found->file);
}

int portableGetDIBits(HDC, HBITMAP bitmap, UINT start, UINT lines, void* bits, BITMAPINFO* info, UINT)
{
    if (bitmap == nullptr)
    {
        return 0;
    }

    const auto* const file = reinterpret_cast<const uint8_t*>(bitmap);
    BITMAPINFOHEADER header;
    std::memcpy(&header, file + FILE_HEADER_SIZE, sizeof(header));
    DWORD pixelsAt = 0;
    std::memcpy(&pixelsAt, file + PIXELS_OFFSET, sizeof(pixelsAt));
    const DWORD colors = header.biClrUsed != 0 ? (std::min)(header.biClrUsed, COLORS) : COLORS;
    std::memset(info->bmiColors, 0, COLORS * sizeof(RGBQUAD));
    std::memcpy(info->bmiColors, file + FILE_HEADER_SIZE + header.biSize, colors * sizeof(RGBQUAD));

    const auto aligned = [](size_t width) { return (width + ROW_ALIGNMENT - 1) / ROW_ALIGNMENT * ROW_ALIGNMENT; };
    const auto height = static_cast<UINT>(std::abs(header.biHeight));
    const auto width = static_cast<size_t>(info->bmiHeader.biWidth);
    const bool topDown = info->bmiHeader.biHeight < 0;
    const UINT end = start >= height ? start : start + (std::min)(lines, height - start);

    for (UINT line = start; line < end; line++)
    {
        // Counted from the bottom, as a bitmap's lines are, or from the top.
        const bool sameWay = topDown == (header.biHeight < 0);
        const UINT row = sameWay ? line : height - 1 - line;
        std::memcpy(static_cast<uint8_t*>(bits) + (line - start) * aligned(width),
                    file + pixelsAt + row * aligned(static_cast<size_t>(header.biWidth)),
                    (std::min)(width, static_cast<size_t>(header.biWidth)));
    }

    return static_cast<int>(end - start);
}

BOOL portableDeleteObject([[maybe_unused]] HGDIOBJ object)
{
#ifndef _WIN32
    portableDeleteDrawn(object);
#endif
    return TRUE;
}

HDC portableGetDC(HWND)
{
    return nullptr;
}

int portableReleaseDC(HWND, HDC)
{
    return 1;
}
