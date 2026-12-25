#pragma once

// Windows' plain types, constants and file calls the editor's core uses: from <windows.h> on Windows, defined here
// elsewhere, with Windows' sizes (LONG and DWORD are 32 bits, whatever the system's long is).

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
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
// windows.h's old name for GetTickCount, in the way of COleDateTime's.
#undef GetCurrentTime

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

/// <summary>A size (Win32's SIZE).</summary>
struct tagSIZE
{
    LONG cx;
    LONG cy;
};

using SIZE = tagSIZE;

inline constexpr BOOL FALSE = 0;
inline constexpr BOOL TRUE = 1;
inline constexpr int MAX_PATH = 260;

/// <summary>The colour of <paramref name="red"/>, <paramref name="green"/> and <paramref name="blue"/>.</summary>
constexpr COLORREF RGB(int red, int green, int blue)
{
    return static_cast<BYTE>(red) | static_cast<BYTE>(green) << 8 | static_cast<BYTE>(blue) << 16;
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

int _stricmp(const char* a, const char* b);
int _strnicmp(const char* a, const char* b, size_t count);
/// <summary>fopen_s: <paramref name="path"/> with either slash, found whatever its case.</summary>
int fopen_s(std::FILE** file, const char* path, const char* mode);

#endif

// tchar.h's names, for a build with narrow text whatever the project's character set is.
using LPTSTR = char*;
using LPCTSTR = const char*;
#ifndef _T
#define _T(text) text
#endif
