#pragma once

// Windows' plain types, constants and file calls the editor's core uses: from <windows.h> on Windows, defined here
// elsewhere, with Windows' sizes (LONG and DWORD are 32 bits, whatever the system's long is).

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
// Without OLE's headers, whose VARIANT and Var* functions PortableVariant.h has its own of.
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h's names in the way of the stand-ins' own: COleDateTime's, CString's and CWnd's.
#undef GetCurrentTime
#undef LoadString
#undef MessageBox

#else

// RECT, POINT and SYSTEMTIME, which the game's own code uses too.
#include "platform/MCWin32Defs.h"

using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = unsigned int;
using USHORT = uint16_t;
using ULONG = uint32_t;
using LONG = int32_t;
using LONGLONG = int64_t;
using ULONGLONG = uint64_t;
using BOOL = int;
using PUINT = UINT*;
using LPSTR = char*;
using LPCSTR = const char*;
using LPCWSTR = const wchar_t*;
using HRESULT = int32_t;
using LCID = uint32_t;
using COLORREF = DWORD;
using LPARAM = intptr_t;
using WPARAM = uintptr_t;
using HANDLE = void*;
using HINSTANCE = struct HINSTANCE__*;
using HMODULE = HINSTANCE;
using HWND = struct HWND__*;
using HDC = struct HDC__*;
using HBITMAP = struct HBITMAP__*;
using HGDIOBJ = void*;
using LRESULT = intptr_t;
using INT_PTR = intptr_t;

/// <summary>A size (Win32's SIZE).</summary>
struct tagSIZE
{
    LONG cx;
    LONG cy;
};

using SIZE = tagSIZE;

/// <summary>A palette's colour.</summary>
struct tagPALETTEENTRY
{
    BYTE peRed;
    BYTE peGreen;
    BYTE peBlue;
    BYTE peFlags;
};

using PALETTEENTRY = tagPALETTEENTRY;

/// <summary>A palette: its colours follow the first.</summary>
struct tagLOGPALETTE
{
    WORD palVersion;
    WORD palNumEntries;
    PALETTEENTRY palPalEntry[1];
};

using LOGPALETTE = tagLOGPALETTE;

/// <summary>A bitmap's colour.</summary>
struct tagRGBQUAD
{
    BYTE rgbBlue;
    BYTE rgbGreen;
    BYTE rgbRed;
    BYTE rgbReserved;
};

using RGBQUAD = tagRGBQUAD;

/// <summary>A bitmap's size and format, as its file holds them.</summary>
struct tagBITMAPINFOHEADER
{
    DWORD biSize;
    LONG biWidth;
    LONG biHeight;
    WORD biPlanes;
    WORD biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG biXPelsPerMeter;
    LONG biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
};

using BITMAPINFOHEADER = tagBITMAPINFOHEADER;
static_assert(sizeof(BITMAPINFOHEADER) == 40);

/// <summary>The same with its colours, which follow the first.</summary>
struct tagBITMAPINFO
{
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD bmiColors[1];
};

using BITMAPINFO = tagBITMAPINFO;

inline constexpr DWORD BI_RGB = 0;
inline constexpr UINT DIB_RGB_COLORS = 0;
inline constexpr UINT IMAGE_BITMAP = 0;
inline constexpr UINT LR_CREATEDIBSECTION = 0x2000;

inline constexpr BOOL FALSE = 0;
inline constexpr BOOL TRUE = 1;
inline constexpr int MAX_PATH = 260;

/// <summary>The colour of <paramref name="red"/>, <paramref name="green"/> and <paramref name="blue"/>.</summary>
constexpr COLORREF RGB(int red, int green, int blue)
{
    return static_cast<BYTE>(red) | static_cast<BYTE>(green) << 8 | static_cast<BYTE>(blue) << 16;
}

/// <summary>A colour's parts.</summary>
constexpr BYTE GetRValue(COLORREF color)
{
    return static_cast<BYTE>(color);
}

constexpr BYTE GetGValue(COLORREF color)
{
    return static_cast<BYTE>(color >> 8);
}

constexpr BYTE GetBValue(COLORREF color)
{
    return static_cast<BYTE>(color >> 16);
}

/// <summary>Whether <paramref name="result"/> says a call worked.</summary>
constexpr bool SUCCEEDED(HRESULT result)
{
    return result >= 0;
}

/// <summary>Whether <paramref name="result"/> says a call failed.</summary>
constexpr bool FAILED(HRESULT result)
{
    return result < 0;
}

inline constexpr HRESULT S_OK = 0;
inline constexpr HRESULT DISP_E_TYPEMISMATCH = static_cast<HRESULT>(0x80020005);
inline constexpr HRESULT DISP_E_OVERFLOW = static_cast<HRESULT>(0x8002000a);

// The code pages the core converts between.
inline constexpr UINT CP_ACP = 0;
inline constexpr UINT CP_UTF8 = 65001;

inline constexpr LCID LOCALE_USER_DEFAULT = 0x0400;
inline constexpr LCID LOCALE_INVARIANT = 0x007f;

// MessageBox's styles and answers.
inline constexpr UINT MB_OK = 0x00;
inline constexpr UINT MB_OKCANCEL = 0x01;
inline constexpr UINT MB_YESNOCANCEL = 0x03;
inline constexpr UINT MB_YESNO = 0x04;
inline constexpr UINT MB_TYPEMASK = 0x0f;
inline constexpr UINT MB_ICONMASK = 0xf0;
inline constexpr UINT MB_ICONHAND = 0x10;
inline constexpr UINT MB_ICONERROR = MB_ICONHAND;
inline constexpr UINT MB_ICONSTOP = MB_ICONHAND;
inline constexpr UINT MB_ICONQUESTION = 0x20;
inline constexpr UINT MB_ICONEXCLAMATION = 0x30;
inline constexpr UINT MB_ICONWARNING = MB_ICONEXCLAMATION;
inline constexpr UINT MB_ICONINFORMATION = 0x40;
inline constexpr UINT MB_DEFBUTTON2 = 0x100;
inline constexpr int IDOK = 1;
inline constexpr int IDCANCEL = 2;
inline constexpr int IDYES = 6;
inline constexpr int IDNO = 7;

inline constexpr DWORD INVALID_FILE_ATTRIBUTES = 0xffffffff;
inline constexpr DWORD FILE_ATTRIBUTE_READONLY = 0x01;
inline constexpr DWORD FILE_ATTRIBUTE_HIDDEN = 0x02;
inline constexpr DWORD FILE_ATTRIBUTE_SYSTEM = 0x04;
inline constexpr DWORD FILE_ATTRIBUTE_DIRECTORY = 0x10;
inline constexpr DWORD FILE_ATTRIBUTE_NORMAL = 0x80;
inline constexpr DWORD MOVEFILE_REPLACE_EXISTING = 0x01;

template <typename... T> constexpr void UNREFERENCED_PARAMETER(const T&...)
{
}

/// <summary>MultiByteToWideChar, for CP_UTF8 and Windows-1252 (CP_ACP too: the editor's text is 1999's).</summary>
int MultiByteToWideChar(UINT codePage, DWORD flags, const char* text, int length, wchar_t* wide, int wideSize);
/// <summary>WideCharToMultiByte, for the same code pages; a character the page lacks becomes "?".</summary>
int WideCharToMultiByte(UINT codePage, DWORD flags, const wchar_t* wide, int wideLength, char* text, int textSize,
                        const char* defaultCharacter, BOOL* usedDefault);

/// <summary>The attributes of the file or folder at <paramref name="path"/>, or INVALID_FILE_ATTRIBUTES.</summary>
DWORD GetFileAttributesA(const char* path);
/// <summary>Deletes the file at <paramref name="path"/>.</summary>
BOOL DeleteFileA(const char* path);
/// <summary>Renames <paramref name="from"/> to <paramref name="to"/>, over a file there with MOVEFILE_REPLACE_EXISTING.</summary>
BOOL MoveFileExA(const char* from, const char* to, DWORD flags);
/// <summary>Copies <paramref name="from"/> to <paramref name="to"/>.</summary>
BOOL CopyFileA(const char* from, const char* to, BOOL failIfExists);
/// <summary>Makes the folder <paramref name="path"/>, in a folder that's there.</summary>
BOOL CreateDirectoryA(const char* path, void* security);
/// <summary>The number the system has this program under.</summary>
DWORD GetCurrentProcessId();

/// <summary>Moves <paramref name="rect"/>.</summary>
inline BOOL OffsetRect(RECT* rect, int x, int y)
{
    *rect = {rect->left + x, rect->top + y, rect->right + x, rect->bottom + y};
    return TRUE;
}

/// <summary>Moves <paramref name="rect"/>'s sides out.</summary>
inline BOOL InflateRect(RECT* rect, int x, int y)
{
    *rect = {rect->left - x, rect->top - y, rect->right + x, rect->bottom + y};
    return TRUE;
}

/// <summary>What <paramref name="first"/> and <paramref name="second"/> share.</summary>
/// <returns>FALSE, with an empty one, when that's nothing.</returns>
inline BOOL IntersectRect(RECT* shared, const RECT* first, const RECT* second)
{
    return IntersectRect(*shared, *first, *second);
}

inline DWORD GetFileAttributes(const char* path)
{
    return GetFileAttributesA(path);
}

inline BOOL DeleteFile(const char* path)
{
    return DeleteFileA(path);
}

inline BOOL MoveFileEx(const char* from, const char* to, DWORD flags)
{
    return MoveFileExA(from, to, flags);
}

/// <summary>
/// The path of the program, which has the editor's folder: none here, so the text is left empty. A program that uses
/// the core says where the game's folder is (SetEditorDataPath).
/// </summary>
DWORD GetModuleFileNameA(HMODULE module, char* path, DWORD size);
char* lstrcpyA(char* to, const char* from);

int _stricmp(const char* a, const char* b);
int _strnicmp(const char* a, const char* b, size_t count);
/// <summary><paramref name="value"/> in <paramref name="radix"/> (10 or 16) into <paramref name="text"/>.</summary>
char* _itoa(int value, char* text, int radix);
/// <summary>The same into a buffer of its size.</summary>
template <size_t Size> int _itoa_s(int value, char (&text)[Size], int radix)
{
    static_assert(Size > 11, "too small for every int");
    _itoa(value, text, radix);
    return 0;
}

/// <summary><paramref name="from"/> after <paramref name="text"/>, which has room for it.</summary>
template <size_t Size> int strcat_s(char (&text)[Size], const char* from)
{
    std::snprintf(text + std::strlen(text), Size - std::strlen(text), "%s", from);
    return 0;
}

int _fileno(std::FILE* file);
/// <summary>The size of the open file <paramref name="descriptor"/>.</summary>
LONG _filelength(int descriptor);
/// <summary>
/// fopen_s: <paramref name="path"/> with either slash, found whatever its case. A file opened as text ("w") gets
/// Windows' line ends, CR LF for each LF, as the game's files have.
/// </summary>
int fopen_s(std::FILE** file, const char* path, const char* mode);

#endif

// tchar.h's names, for a build with narrow text whatever the project's character set is.
using LPTSTR = char*;
using LPCTSTR = const char*;
#ifndef _T
#define _T(text) text
#endif

/// <summary>A size with MFC's constructors.</summary>
class CSize : public tagSIZE
{
public:
    CSize() : tagSIZE{} {}
    CSize(int width, int height) : tagSIZE{width, height} {}
    CSize(const SIZE& size) : tagSIZE(size) {}
};

/// <summary>A point with MFC's constructors and difference.</summary>
class CPoint : public POINT
{
public:
    CPoint() : POINT{} {}
    CPoint(int x, int y) : POINT{x, y} {}
    CPoint(const POINT& point) : POINT(point) {}

    CSize operator-(const POINT& from) const { return {static_cast<int>(x - from.x), static_cast<int>(y - from.y)}; }
};

/// <summary>The pointer as an hourglass while this lives: the system's own shows it without one.</summary>
class CWaitCursor
{
public:
    CWaitCursor() {}
    ~CWaitCursor() {}
};
