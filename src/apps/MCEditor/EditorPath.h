#pragma once

// Port-only (Redux HD): how the editor's core gives a path of its own (backslashes, any case) to the C and C++
// libraries' files, and reads and writes text whose lines end as Windows' do. Windows takes them as they are; elsewhere
// (mc_editor) portable/PortableText.h finds the file and turns the line ends.

#ifdef MC_EDITOR_PORTABLE

#include "portable/PortableText.h"

#else

#include <cstdio>
#include <filesystem>
#include <fstream>

/// <summary>A file read as a stream, and one written: text, unless opened with std::ios::binary.</summary>
using FileIn = std::ifstream;
using FileOut = std::ofstream;

/// <summary><paramref name="path"/> for the standard library's calls.</summary>
inline std::filesystem::path filePath(LPCTSTR path)
{
    return path;
}

/// <summary>std::fopen, for a binary <paramref name="mode"/>.</summary>
inline std::FILE* openFile(LPCTSTR path, const char* mode)
{
    return std::fopen(path, mode);
}

#endif
