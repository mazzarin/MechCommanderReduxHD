#pragma once

// Windows' files by handle, and views of them, that the editor's core reads the art's libraries, the packet files and
// a save's targets through. Windows has them; elsewhere they're here, over POSIX's. A path takes either slash and is
// found whatever its case.

#include "PortableTypes.h"

#ifndef _WIN32

inline constexpr DWORD GENERIC_READ = 0x80000000;
inline constexpr DWORD GENERIC_WRITE = 0x40000000;
inline constexpr DWORD DELETE = 0x00010000;
inline constexpr DWORD FILE_SHARE_READ = 0x01;
inline constexpr DWORD FILE_SHARE_WRITE = 0x02;
inline constexpr DWORD FILE_SHARE_DELETE = 0x04;
inline constexpr DWORD CREATE_NEW = 1;
inline constexpr DWORD CREATE_ALWAYS = 2;
inline constexpr DWORD OPEN_EXISTING = 3;
inline constexpr DWORD OPEN_ALWAYS = 4;
inline constexpr DWORD FILE_FLAG_DELETE_ON_CLOSE = 0x04000000;
inline constexpr DWORD FILE_BEGIN = 0;
inline constexpr DWORD FILE_CURRENT = 1;
inline constexpr DWORD FILE_END = 2;
inline constexpr DWORD PAGE_READONLY = 0x02;
inline constexpr DWORD FILE_MAP_READ = 0x04;
inline constexpr DWORD INVALID_FILE_SIZE = 0xffffffff;
inline constexpr DWORD INVALID_SET_FILE_POINTER = 0xffffffff;
/// <summary>The handle of a file that didn't open.</summary>
inline const HANDLE INVALID_HANDLE_VALUE = reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1));

// GetLastError's answers the calls here and in PortableTypes.h leave.
inline constexpr DWORD ERROR_SUCCESS = 0;
inline constexpr DWORD ERROR_FILE_NOT_FOUND = 2;
inline constexpr DWORD ERROR_PATH_NOT_FOUND = 3;
inline constexpr DWORD ERROR_ACCESS_DENIED = 5;
inline constexpr DWORD ERROR_INVALID_HANDLE = 6;
inline constexpr DWORD ERROR_GEN_FAILURE = 31;
inline constexpr DWORD ERROR_FILE_EXISTS = 80;
inline constexpr DWORD ERROR_INVALID_PARAMETER = 87;
inline constexpr DWORD ERROR_DISK_FULL = 112;
inline constexpr DWORD ERROR_ALREADY_EXISTS = 183;
inline constexpr DWORD ERROR_FILE_INVALID = 1006;

inline constexpr DWORD FORMAT_MESSAGE_FROM_SYSTEM = 0x1000;

/// <summary>Why the last call of this thread's that failed did.</summary>
DWORD GetLastError();
/// <summary>Sets that, as the calls do; <paramref name="error"/> is one of the constants above.</summary>
void SetLastError(DWORD error);
/// <summary>Sets that from <paramref name="error"/>, an errno value.</summary>
void setLastErrno(int error);
/// <summary>The words for <paramref name="error"/>, with FORMAT_MESSAGE_FROM_SYSTEM only.</summary>
/// <returns>Their length, 0 when there are none for it.</returns>
DWORD FormatMessageA(DWORD flags, const void* source, DWORD error, DWORD language, char* text, DWORD size,
                     void* arguments);

/// <summary>
/// Opens the file at <paramref name="path"/>. What others may do with it meanwhile (<paramref name="share"/>) isn't
/// kept: other systems have no such locks.
/// </summary>
HANDLE CreateFileA(const char* path, DWORD access, DWORD share, void* security, DWORD disposition, DWORD flags,
                   HANDLE pattern);
BOOL ReadFile(HANDLE file, void* buffer, DWORD size, DWORD* read, void* overlapped);
BOOL WriteFile(HANDLE file, const void* buffer, DWORD size, DWORD* written, void* overlapped);
DWORD SetFilePointer(HANDLE file, LONG distance, LONG* high, DWORD from);
DWORD GetFileSize(HANDLE file, DWORD* high);
/// <summary>A file's bytes to view, read only and whole.</summary>
HANDLE CreateFileMappingA(HANDLE file, void* security, DWORD protection, DWORD highSize, DWORD lowSize,
                          const char* name);
/// <summary>A view of <paramref name="size"/> bytes (0 for all) from a multiple of 64 KB on.</summary>
void* MapViewOfFile(HANDLE mapping, DWORD access, DWORD highOffset, DWORD lowOffset, size_t size);
BOOL UnmapViewOfFile(const void* view);
BOOL CloseHandle(HANDLE handle);

/// <summary>What FindFirstFileA fills.</summary>
struct WIN32_FIND_DATAA
{
    DWORD dwFileAttributes;
    DWORD nFileSizeLow;
    char cFileName[MAX_PATH];
};

using WIN32_FIND_DATA = WIN32_FIND_DATAA;

/// <summary>Finds the file or folder <paramref name="path"/> names; it has no wildcards.</summary>
HANDLE FindFirstFileA(const char* path, WIN32_FIND_DATAA* found);
BOOL FindClose(HANDLE find);

inline HANDLE FindFirstFile(const char* path, WIN32_FIND_DATA* found)
{
    return FindFirstFileA(path, found);
}

/// <summary>A time: the tenths of a microsecond since 1601, in two halves.</summary>
struct FILETIME
{
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
};

/// <summary>What GetFileAttributesExA fills, of which the core asks these.</summary>
struct WIN32_FILE_ATTRIBUTE_DATA
{
    DWORD dwFileAttributes;
    FILETIME ftLastWriteTime;
};

enum GET_FILEEX_INFO_LEVELS
{
    GetFileExInfoStandard
};

BOOL GetFileAttributesExA(const char* path, GET_FILEEX_INFO_LEVELS level, WIN32_FILE_ATTRIBUTE_DATA* data);
/// <returns>Below 0, 0 or above it as <paramref name="first"/> is before, at or after <paramref name="second"/>.</returns>
LONG CompareFileTime(const FILETIME* first, const FILETIME* second);

#endif
