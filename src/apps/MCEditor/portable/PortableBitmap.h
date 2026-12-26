#pragma once

// The bitmaps of the editor's resource script for a build without its resources (the marks on a briefing map, the
// objectives' flag, the tools' cursors): the calls the core reads them with, over the copies editor_resources.cmake puts
// in the library. On Windows too, where the program's own resources aren't the editor's.

#include "PortableTypes.h"

/// <summary>LoadImageA for a bitmap <paramref name="name"/> (MAKEINTRESOURCEA) of the script's, else null.</summary>
HANDLE portableLoadImage(HINSTANCE module, const char* name, UINT type, int width, int height, UINT flags);
/// <summary>
/// GetDIBits for one of them: its rows into <paramref name="bits"/>, top down when <paramref name="info"/>'s height is
/// negative, and its colours into <paramref name="info"/>.
/// </summary>
/// <returns>The rows copied.</returns>
int portableGetDIBits(HDC dc, HBITMAP bitmap, UINT start, UINT lines, void* bits, BITMAPINFO* info, UINT usage);
/// <summary>DeleteObject: the bitmaps are the library's own, so only what PortableDraw.h made goes.</summary>
BOOL portableDeleteObject(HGDIOBJ object);
/// <summary>GetDC and ReleaseDC of the screen, which the calls above ask for and don't use.</summary>
HDC portableGetDC(HWND window);
int portableReleaseDC(HWND window, HDC dc);

#define LoadImageA   portableLoadImage
#define GetDIBits    portableGetDIBits
#define DeleteObject portableDeleteObject
#define GetDC        portableGetDC
#define ReleaseDC    portableReleaseDC

#ifndef _WIN32

#define LoadImage            LoadImageA
#define MAKEINTRESOURCEA(id) reinterpret_cast<const char*>(static_cast<uintptr_t>(static_cast<WORD>(id)))
#define MAKEINTRESOURCE      MAKEINTRESOURCEA

inline HMODULE GetModuleHandleA(const char*)
{
    return nullptr;
}

inline HMODULE GetModuleHandle(const char* name)
{
    return GetModuleHandleA(name);
}

#endif
