#pragma once

// The C and C++ libraries' files as they are on Windows: a path with either slash, found whatever its case, and a text
// file's line ends CR LF in the file and LF in the program. EditorPath.h includes this in place of Windows' own.

#include "PortableFile.h"

#include <cstdio>
#include <sstream>

/// <summary><paramref name="path"/> for the standard library's calls.</summary>
inline std::filesystem::path filePath(LPCTSTR path)
{
    return portablePath(path);
}

/// <summary>std::fopen, for a binary <paramref name="mode"/>.</summary>
std::FILE* openFile(LPCTSTR path, const char* mode);

/// <summary>std::ifstream, read whole as it opens: text, whose CR LF reads as LF, unless opened as binary.</summary>
class FileIn : public std::istringstream
{
public:
    FileIn() = default;
    explicit FileIn(LPCTSTR path, std::ios::openmode mode = std::ios::in) { open(path, mode); }
    /// <summary>Opens the file; one that doesn't open leaves the stream failed.</summary>
    void open(LPCTSTR path, std::ios::openmode mode = std::ios::in);
    bool is_open() const { return _open; }

private:
    bool _open = false;
};

/// <summary>std::ofstream for text: the file gets CR LF for each LF. It's written by close.</summary>
class FileOut : public std::ostringstream
{
public:
    /// <summary>Makes the file, or writes it afresh; one that can't be leaves the stream failed.</summary>
    explicit FileOut(LPCTSTR path);
    ~FileOut() override;
    FileOut(const FileOut&) = delete;
    FileOut& operator=(const FileOut&) = delete;
    /// <summary>Writes and closes the file; the stream fails when that does.</summary>
    void close();
    bool is_open() const { return _file != nullptr; }

private:
    std::FILE* _file;
};
