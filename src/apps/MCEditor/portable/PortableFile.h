#pragma once

// MFC's CFile, CStdioFile, CMemFile and CArchive over the C library's files. A path takes either slash and is found
// whatever its case, as on Windows.

#include "PortableObject.h"

#include <cstdio>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#endif

/// <summary>
/// The file <paramref name="path"/> (UTF-8, either slash) names: as it is spelled when that's there, else each part of it
/// matched without regard to case; a part that isn't there yet is kept as written. A relative path is from
/// <see cref="setPortableFolder"/>'s folder.
/// </summary>
std::filesystem::path portablePath(const char* path);
/// <summary>Opens <paramref name="path"/> with the C library.</summary>
std::FILE* openStream(const std::filesystem::path& path, const char* mode);
/// <summary>The folder relative paths are from (the original's current folder); empty for the process's own.</summary>
void setPortableFolder(const char* path);
/// <summary>That folder, as it was set.</summary>
const char* portableFolder();

/// <summary>The current folder's calls (direct.h), on that folder: the program's own stays where it is.</summary>
int portableChdir(const char* path);
char* portableGetcwd(char* path, int size);
int portableMkdir(const char* path);
#define _chdir  portableChdir
#define _getcwd portableGetcwd
#define _mkdir  portableMkdir

/// <summary>A binary file.</summary>
class CFile : public CObject
{
public:
    /// <summary>Open's flags (MFC's values).</summary>
    enum OpenFlags : UINT
    {
        modeRead = 0x0000,
        modeWrite = 0x0001,
        modeReadWrite = 0x0002,
        shareCompat = 0x0000,
        shareExclusive = 0x0010,
        shareDenyWrite = 0x0020,
        shareDenyRead = 0x0030,
        shareDenyNone = 0x0040,
        modeNoInherit = 0x0080,
        modeCreate = 0x1000,
        modeNoTruncate = 0x2000,
        typeText = 0x4000,
        typeBinary = 0x8000
    };

    /// <summary>Where Seek counts from.</summary>
    enum SeekPosition
    {
        begin = 0,
        current = 1,
        end = 2
    };

    /// <summary>m_hFile of a closed file.</summary>
    static inline const HANDLE hFileNull = nullptr;

    CFile() = default;
    /// <summary>Opens <paramref name="path"/>, or throws a CFileException*.</summary>
    CFile(LPCTSTR path, UINT flags);
    ~CFile() override;

    /// <summary>Opens <paramref name="path"/>.</summary>
    /// <returns>False, with why in <paramref name="error"/>, when it doesn't.</returns>
    virtual BOOL Open(LPCTSTR path, UINT flags, CFileException* error = nullptr);
    virtual void Close();
    /// <summary>Closes it whatever happens.</summary>
    virtual void Abort();
    virtual UINT Read(void* data, UINT count);
    virtual void Write(const void* data, UINT count);
    /// <summary>
    /// A long is 4 bytes in the original's files, as on Windows, and 8 here (as are size_t and time_t, which are longs):
    /// what a file holds is read and written as an int32_t.
    /// </summary>
    UINT Read(long* data, UINT count) = delete;
    UINT Read(unsigned long* data, UINT count) = delete;
    void Write(const long* data, UINT count) = delete;
    void Write(const unsigned long* data, UINT count) = delete;
    virtual void Flush();
    virtual ULONGLONG Seek(LONGLONG offset, UINT from);
    virtual ULONGLONG GetPosition() const;
    virtual ULONGLONG GetLength() const;
    void SeekToBegin() { Seek(0, begin); }
    ULONGLONG SeekToEnd() { return Seek(0, end); }
    const CString& GetFilePath() const { return m_strFileName; }
    /// <summary>Deletes the file <paramref name="path"/>, or throws a CFileException*.</summary>
    static void Remove(LPCTSTR path);

    /// <summary>The file, hFileNull when closed.</summary>
    HANDLE m_hFile = hFileNull;

protected:
    /// <summary>The C library's file behind m_hFile; throws a CFileException* when it's closed, as every call does.</summary>
    std::FILE* Stream() const;
    /// <summary>Notes that the file is read (or written) next, moving between the two as the C library asks.</summary>
    void Turn(bool writes);

    CString m_strFileName;

    /// <summary>Whether it closes the file as it's destroyed.</summary>
    bool m_bCloseOnDelete = true;

private:
    /// <summary>Whether the last call wrote.</summary>
    bool wrote = false;
};

/// <summary>A text file: lines end in CR LF on disk and LF in the program (typeBinary leaves them).</summary>
class CStdioFile : public CFile
{
public:
    CStdioFile() = default;
    CStdioFile(LPCTSTR path, UINT flags);
    /// <summary>Over <paramref name="stream"/>, open and binary, which stays its owner's to close.</summary>
    explicit CStdioFile(std::FILE* stream);

    BOOL Open(LPCTSTR path, UINT flags, CFileException* error = nullptr) override;
    /// <summary>A line into <paramref name="line"/>, at most <paramref name="size"/> - 1 characters, its LF kept.</summary>
    /// <returns>Null at the end of the file.</returns>
    virtual LPTSTR ReadString(LPTSTR line, UINT size);
    /// <summary>A line into <paramref name="line"/>, without its line end.</summary>
    /// <returns>False at the end of the file.</returns>
    virtual BOOL ReadString(CString& line);
    virtual void WriteString(LPCTSTR text);

private:
    /// <summary>The next character, a CR LF as one LF, or EOF.</summary>
    int NextCharacter();

    bool text = true;
};

/// <summary>A file in memory.</summary>
class CMemFile : public CFile
{
public:
    explicit CMemFile(UINT growBytes = 1024);
    /// <summary>Over <paramref name="data"/>'s <paramref name="count"/> bytes, copied, to read.</summary>
    CMemFile(BYTE* data, UINT count, UINT growBytes = 0);

    BOOL Open(LPCTSTR path, UINT flags, CFileException* error = nullptr) override;
    void Close() override;
    void Abort() override;
    using CFile::Read;
    using CFile::Write;
    UINT Read(void* data, UINT count) override;
    void Write(const void* data, UINT count) override;
    void Flush() override {}
    ULONGLONG Seek(LONGLONG offset, UINT from) override;
    ULONGLONG GetPosition() const override { return position; }
    ULONGLONG GetLength() const override { return bytes.size(); }

private:
    std::vector<BYTE> bytes;
    size_t position = 0;
};

/// <summary>Values in a file one after another, little-endian, each at its Windows size (a long is 4 bytes).</summary>
class CArchive
{
public:
    enum Mode : UINT
    {
        store = 0,
        load = 1
    };

    /// <summary>On <paramref name="file"/>; the buffer is the file's own.</summary>
    CArchive(CFile* file, UINT mode, int bufferSize = 4096, void* buffer = nullptr);
    CArchive(const CArchive&) = delete;
    CArchive& operator=(const CArchive&) = delete;
    ~CArchive();

    bool IsStoring() const { return mode == store; }
    bool IsLoading() const { return mode == load; }
    CFile* GetFile() const { return file; }
    UINT Read(void* data, UINT count);
    void Write(const void* data, UINT count);
    /// <summary>
    /// A long is 4 bytes in the original's files, as on Windows, and 8 here (as are size_t and time_t, which are longs):
    /// what a file holds is read and written as an int32_t.
    /// </summary>
    UINT Read(long* data, UINT count) = delete;
    UINT Read(unsigned long* data, UINT count) = delete;
    void Write(const long* data, UINT count) = delete;
    void Write(const unsigned long* data, UINT count) = delete;
    void Flush();
    void Close();
    void Abort();
    /// <summary>A line of text, without its CR LF.</summary>
    /// <returns>False at the end.</returns>
    BOOL ReadString(CString& line);
    void WriteString(LPCTSTR text);

    CArchive& operator<<(BYTE value);
    CArchive& operator<<(char value);
    CArchive& operator<<(WORD value);
    CArchive& operator<<(short value);
    CArchive& operator<<(int value);
    CArchive& operator<<(unsigned int value);
    CArchive& operator<<(long value);
    CArchive& operator<<(float value);
    CArchive& operator<<(double value);
    CArchive& operator>>(BYTE& value);
    CArchive& operator>>(char& value);
    CArchive& operator>>(WORD& value);
    CArchive& operator>>(short& value);
    CArchive& operator>>(int& value);
    CArchive& operator>>(unsigned int& value);
    CArchive& operator>>(long& value);
    CArchive& operator>>(float& value);
    CArchive& operator>>(double& value);

private:
    /// <summary>Reads exactly <paramref name="count"/> bytes, or throws a CArchiveException*.</summary>
    void ReadAll(void* data, UINT count);

    CFile* file;
    UINT mode;
};
