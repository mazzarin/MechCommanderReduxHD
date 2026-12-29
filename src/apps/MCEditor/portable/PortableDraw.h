#pragma once

// GDI's calls the editor draws its marks on the map with (EditorMapDraw.cpp: the footprints, the selection, the links,
// the numbers of the heights), over a canvas of 8-bit pixels: each colour is the canvas's nearest, as on Windows' own
// bitmaps with a palette. The library's pictures (LibraryThumbnails.cpp) are such bitmaps too, made here. Only what those
// draw, as GDI draws it; on Windows its own.

#include "PortableBitmap.h"

#include <cstdint>
#include <span>

#ifndef _WIN32

using HPEN = struct HPEN__*;

inline constexpr int PS_SOLID = 0;
inline constexpr int PS_DASH = 1;
inline constexpr int TRANSPARENT = 1;
inline constexpr int OPAQUE = 2;
inline constexpr UINT ETO_OPAQUE = 2;

/// <summary>What a "device context" is here: the canvas, and what is chosen to draw on it with.</summary>
struct HDC__
{
    /// <summary>
    /// A canvas of <paramref name="width"/> x <paramref name="height"/> <paramref name="pixels"/>, rows from the top, whose
    /// values mean <paramref name="colors"/>.
    /// </summary>
    HDC__() = default;
    HDC__(uint8_t* pixels, int32_t width, int32_t height, std::span<const RGBQUAD> colors)
        : pixels(pixels), width(width), height(height), colors(colors)
    {
    }

    uint8_t* pixels = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    std::span<const RGBQUAD> colors;
    HPEN pen = nullptr;
    POINT at = {};
    /// <summary>The bitmap it draws on, for one made with CreateCompatibleDC.</summary>
    HBITMAP bitmap = nullptr;
    /// <summary>GDI's own first ones: opaque white behind black text.</summary>
    COLORREF background = 0xffffff;
    int backgroundMode = OPAQUE;
};

HPEN CreatePen(int style, int width, COLORREF color);
/// <summary>
/// Draws with <paramref name="object"/>, a pen, or on it, a bitmap, from now on; none lets go of the bitmap, else of the pen.
/// </summary>
/// <returns>The one before.</returns>
HGDIOBJ SelectObject(HDC dc, HGDIOBJ object);
/// <summary>Lines from each of <paramref name="points"/> to the next; the last one's pixel stays undrawn.</summary>
BOOL Polyline(HDC dc, const POINT* points, int count);
BOOL MoveToEx(HDC dc, int x, int y, POINT* before);
BOOL LineTo(HDC dc, int x, int y);
COLORREF SetBkColor(HDC dc, COLORREF color);
int SetBkMode(HDC dc, int mode);
/// <summary>Fills <paramref name="area"/> with the background colour: the text, none in the editor's calls, is left out.</summary>
BOOL ExtTextOutA(HDC dc, int x, int y, UINT options, const RECT* area, const char* text, UINT length, const int* steps);
/// <summary>Draws digits and a minus, all the editor's marks have, in black.</summary>
BOOL TextOutA(HDC dc, int x, int y, const char* text, int length);
/// <summary>DeleteObject for a pen, or a bitmap CreateDIBSection made.</summary>
void portableDeleteDrawn(HGDIOBJ object);

/// <summary>What GetObject tells of a bitmap CreateDIBSection made.</summary>
struct BITMAP
{
    LONG bmWidth = 0;
    LONG bmHeight = 0;
    LONG bmWidthBytes = 0;
    WORD bmBitsPixel = 0;
    void* bmBits = nullptr;
};

struct DIBSECTION
{
    BITMAP dsBm;
};

inline constexpr int COLORONCOLOR = 3;
inline constexpr DWORD SRCCOPY = 0x00cc0020;

HDC CreateCompatibleDC(HDC like);
BOOL DeleteDC(HDC dc);
/// <summary>Makes a bitmap of 8 bits a pixel with <paramref name="info"/>'s size and colours, all 0.</summary>
/// <param name="bits">Where its pixels are.</param>
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO* info, UINT usage, void** bits, HANDLE section, DWORD offset);
/// <summary>GetObject for one: <paramref name="size"/>, or 0 for another object.</summary>
int GetObject(HGDIOBJ object, int size, DIBSECTION* section);
/// <summary>The colours of the bitmap <paramref name="dc"/> draws on.</summary>
UINT GetDIBColorTable(HDC dc, UINT first, UINT count, RGBQUAD* colors);
/// <summary>Copies a part of <paramref name="from"/>'s pixels at another size, each the nearest one.</summary>
BOOL StretchBlt(HDC to, int x, int y, int width, int height, HDC from, int fromX, int fromY, int fromWidth,
                int fromHeight, DWORD operation);
inline int SetStretchBltMode(HDC, int)
{
    return COLORONCOLOR;
}

inline BOOL GdiFlush()
{
    return TRUE;
}

#endif
