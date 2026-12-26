#include "PortableFile.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <system_error>
#include <type_traits>

namespace
{
    /// <summary>The bit of a file's permissions that lets its owner write it.</summary>
    constexpr UINT ACCESS_MASK = CFile::modeWrite | CFile::modeReadWrite;

    /// <summary>The folder relative paths are from, in UTF-8.</summary>
    std::string currentFolder;

    /// <summary>The path <paramref name="text"/> spells in UTF-8.</summary>
    std::filesystem::path fromUtf8(const std::string& text)
    {
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }

    /// <summary>Whether two names are one with their ASCII letters' case ignored.</summary>
    bool sameName(const std::filesystem::path& a, const std::filesystem::path& b)
    {
        const std::u8string first = a.u8string();
        const std::u8string second = b.u8string();
        constexpr auto lower = [](char8_t c) { return c >= u8'A' && c <= u8'Z' ? static_cast<char8_t>(c + 32) : c; };
        return std::ranges::equal(first, second, {}, lower, lower);
    }

    /// <summary>The name in <paramref name="folder"/> that is <paramref name="name"/>, or itself when none is.</summary>
    std::filesystem::path nameIn(const std::filesystem::path& folder, const std::filesystem::path& name)
    {
        std::error_code error;

        if (std::filesystem::exists(folder / name, error))
        {
            return name;
        }

        for (std::filesystem::directory_iterator entry(folder.empty() ? std::filesystem::path(".") : folder, error),
             end;
             !error && entry != end; entry.increment(error))
        {
            if (sameName(entry->path().filename(), name))
            {
                return entry->path().filename();
            }
        }

        return name;
    }

    /// <summary>The C library's mode for <paramref name="flags"/> when the file is there, or is to be made.</summary>
    const char* streamMode(UINT flags, bool create)
    {
        if (create)
        {
            return "w+b";
        }

        return (flags & ACCESS_MASK) == CFile::modeRead ? "rb" : "r+b";
    }

    /// <summary>MFC's cause for the C library's <paramref name="error"/>.</summary>
    int causeOf(int error)
    {
        switch (error)
        {
            case ENOENT:
                return CFileException::fileNotFound;
            case ENOTDIR:
                return CFileException::badPath;
            case EACCES:
            case EPERM:
            case EISDIR:
            case EROFS:
                return CFileException::accessDenied;
            case EMFILE:
            case ENFILE:
                return CFileException::tooManyOpenFiles;
            case ENOSPC:
                return CFileException::diskFull;
            case EIO:
                return CFileException::hardIO;
            default:
                return CFileException::genericException;
        }
    }
}

std::FILE* openStream(const std::filesystem::path& path, const char* mode)
{
#ifdef _WIN32
    const std::wstring wideMode(mode, mode + std::strlen(mode));
    std::FILE* file = nullptr;
    return _wfopen_s(&file, path.c_str(), wideMode.c_str()) == 0 ? file : nullptr;
#else
    return std::fopen(path.c_str(), mode);
#endif
}

std::filesystem::path portablePath(const char* path)
{
    std::string text = path != nullptr ? path : "";
    std::ranges::replace(text, '\\', '/');
    std::filesystem::path whole = fromUtf8(text);

    if (whole.is_relative() && !currentFolder.empty())
    {
        whole = fromUtf8(currentFolder) / whole;
    }

    std::error_code error;

    if (std::filesystem::exists(whole, error))
    {
        return whole;
    }

    std::filesystem::path found = whole.root_path();

    for (const std::filesystem::path& part : whole.relative_path())
    {
        // A trailing slash's empty part.
        if (part.empty())
        {
            continue;
        }

        found /= nameIn(found, part);
    }

    return found;
}

void setPortableFolder(const char* path)
{
    const std::filesystem::path folder =
        path != nullptr && *path != '\0' ? portablePath(path) : std::filesystem::path();
    const std::u8string text = folder.u8string();
    currentFolder.assign(text.begin(), text.end());
}

const char* portableFolder()
{
    return currentFolder.c_str();
}

int portableChdir(const char* path)
{
    std::error_code error;

    if (!std::filesystem::is_directory(portablePath(path), error))
    {
        errno = ENOENT;
        return -1;
    }

    setPortableFolder(path);
    return 0;
}

char* portableGetcwd(char* path, int size)
{
    std::error_code error;
    const std::u8string own = std::filesystem::current_path(error).u8string();
    const std::string folder = currentFolder.empty() ? std::string(own.begin(), own.end()) : currentFolder;

    if (folder.empty() || folder.size() >= static_cast<size_t>(size))
    {
        errno = ERANGE;
        return nullptr;
    }

    std::memcpy(path, folder.c_str(), folder.size() + 1);
    return path;
}

int portableMkdir(const char* path)
{
    return CreateDirectoryA(path, nullptr) != FALSE ? 0 : -1;
}

CFile::CFile(LPCTSTR path, UINT flags)
{
    CFileException error;

    if (!CFile::Open(path, flags, &error))
    {
        throw new CFileException(error.m_cause, error.m_lOsError, error.m_strFileName);
    }
}

CFile::~CFile()
{
    if (m_bCloseOnDelete)
    {
        CFile::Abort();
    }
    else if (m_hFile != hFileNull)
    {
        std::fflush(Stream());
    }
}

BOOL CFile::Open(LPCTSTR path, UINT flags, CFileException* error)
{
    Close();
    m_strFileName = path;
    const std::filesystem::path file = portablePath(path);
    std::error_code ignored;
    const bool there = std::filesystem::exists(file, ignored);
    const bool create = (flags & modeCreate) != 0 && (!there || (flags & modeNoTruncate) == 0);
    std::FILE* stream = nullptr;
    int failure = ENOENT;

    if (std::filesystem::is_directory(file, ignored))
    {
        failure = EISDIR;
    }
    else
    {
        stream = openStream(file, streamMode(flags, create));
        failure = errno;
    }

    if (stream == nullptr)
    {
        if (error != nullptr)
        {
            error->m_cause = causeOf(failure);
            error->m_lOsError = failure;
            error->m_strFileName = path;
        }

        return FALSE;
    }

    m_hFile = stream;
    wrote = false;
    return TRUE;
}

void CFile::Close()
{
    if (m_hFile == hFileNull)
    {
        return;
    }

    std::FILE* const stream = Stream();
    m_hFile = hFileNull;

    if (std::fclose(stream) != 0)
    {
        throw new CFileException(causeOf(errno), errno, m_strFileName);
    }
}

void CFile::Abort()
{
    if (m_hFile != hFileNull)
    {
        std::fclose(Stream());
        m_hFile = hFileNull;
    }
}

std::FILE* CFile::Stream() const
{
    if (m_hFile == hFileNull)
    {
        throw new CFileException(CFileException::invalidFile, EBADF, m_strFileName);
    }

    return static_cast<std::FILE*>(m_hFile);
}

void CFile::Turn(bool writes)
{
    if (wrote != writes)
    {
        std::fseek(Stream(), 0, SEEK_CUR);
        wrote = writes;
    }
}

UINT CFile::Read(void* data, UINT count)
{
    Turn(false);
    const size_t read = std::fread(data, 1, count, Stream());

    if (read < count && std::ferror(Stream()) != 0)
    {
        throw new CFileException(CFileException::hardIO, errno, m_strFileName);
    }

    return static_cast<UINT>(read);
}

void CFile::Write(const void* data, UINT count)
{
    Turn(true);

    if (std::fwrite(data, 1, count, Stream()) != count)
    {
        throw new CFileException(causeOf(errno), errno, m_strFileName);
    }
}

void CFile::Flush()
{
    if (m_hFile != hFileNull && std::fflush(Stream()) != 0)
    {
        throw new CFileException(causeOf(errno), errno, m_strFileName);
    }
}

ULONGLONG CFile::Seek(LONGLONG offset, UINT from)
{
    const int origin = from == begin ? SEEK_SET : from == current ? SEEK_CUR : SEEK_END;

    if (std::fseek(Stream(), static_cast<long>(offset), origin) != 0)
    {
        throw new CFileException(CFileException::badSeek, errno, m_strFileName);
    }

    return GetPosition();
}

ULONGLONG CFile::GetPosition() const
{
    return static_cast<ULONGLONG>(std::ftell(Stream()));
}

ULONGLONG CFile::GetLength() const
{
    const long at = std::ftell(Stream());
    std::fseek(Stream(), 0, SEEK_END);
    const long length = std::ftell(Stream());
    std::fseek(Stream(), at, SEEK_SET);
    return static_cast<ULONGLONG>(length);
}

void CFile::Remove(LPCTSTR path)
{
    std::error_code error;

    if (!std::filesystem::remove(portablePath(path), error))
    {
        const int failure = error ? error.value() : ENOENT;
        throw new CFileException(causeOf(failure), failure, path);
    }
}

CStdioFile::CStdioFile(LPCTSTR path, UINT flags) : CFile(path, flags), text((flags & typeBinary) == 0)
{
}

CStdioFile::CStdioFile(std::FILE* stream) : text(false)
{
    m_hFile = stream;
    m_bCloseOnDelete = false;
}

BOOL CStdioFile::Open(LPCTSTR path, UINT flags, CFileException* error)
{
    text = (flags & typeBinary) == 0;
    return CFile::Open(path, flags, error);
}

int CStdioFile::NextCharacter()
{
    const int character = std::fgetc(Stream());

    if (character == EOF && std::ferror(Stream()) != 0)
    {
        throw new CFileException(CFileException::hardIO, errno, m_strFileName);
    }

    if (!text || character != '\r')
    {
        return character;
    }

    const int next = std::fgetc(Stream());

    if (next == '\n')
    {
        return next;
    }

    std::ungetc(next, Stream());
    return character;
}

LPTSTR CStdioFile::ReadString(LPTSTR line, UINT size)
{
    Turn(false);
    UINT length = 0;

    while (length + 1 < size)
    {
        const int character = NextCharacter();

        if (character == EOF)
        {
            break;
        }

        line[length++] = static_cast<char>(character);

        if (character == '\n')
        {
            break;
        }
    }

    if (length == 0)
    {
        // fgets leaves the buffer as it was at the end of the file.
        return nullptr;
    }

    line[length] = '\0';
    return line;
}

BOOL CStdioFile::ReadString(CString& line)
{
    Turn(false);
    line.Empty();
    bool any = false;

    for (int character = NextCharacter(); character != EOF; character = NextCharacter())
    {
        any = true;

        if (character == '\n')
        {
            break;
        }

        line += static_cast<char>(character);
    }

    return any ? TRUE : FALSE;
}

void CStdioFile::WriteString(LPCTSTR string)
{
    std::string line;

    for (const char* p = string; *p != '\0'; ++p)
    {
        if (text && *p == '\n')
        {
            line += '\r';
        }

        line += *p;
    }

    Write(line.data(), static_cast<UINT>(line.size()));
}

CMemFile::CMemFile(UINT)
{
}

CMemFile::CMemFile(BYTE* data, UINT count, UINT) : bytes(data, data + count)
{
}

BOOL CMemFile::Open(LPCTSTR, UINT, CFileException*)
{
    return FALSE;
}

void CMemFile::Close()
{
    bytes.clear();
    position = 0;
}

void CMemFile::Abort()
{
    Close();
}

UINT CMemFile::Read(void* data, UINT count)
{
    const size_t left = position < bytes.size() ? bytes.size() - position : 0;
    const size_t read = (std::min)(left, static_cast<size_t>(count));

    if (read != 0)
    {
        std::memcpy(data, bytes.data() + position, read);
        position += read;
    }

    return static_cast<UINT>(read);
}

void CMemFile::Write(const void* data, UINT count)
{
    if (count == 0)
    {
        return;
    }

    bytes.resize((std::max)(bytes.size(), position + count));
    std::memcpy(bytes.data() + position, data, count);
    position += count;
}

ULONGLONG CMemFile::Seek(LONGLONG offset, UINT from)
{
    const auto base = static_cast<LONGLONG>(from == begin ? 0 : from == current ? position : bytes.size());

    if (base + offset < 0)
    {
        throw new CFileException(CFileException::badSeek);
    }

    position = static_cast<size_t>(base + offset);
    return position;
}

CArchive::CArchive(CFile* file, UINT mode, int, void*) : file(file), mode(mode)
{
}

CArchive::~CArchive() = default;

UINT CArchive::Read(void* data, UINT count)
{
    return file->Read(data, count);
}

void CArchive::Write(const void* data, UINT count)
{
    file->Write(data, count);
}

void CArchive::Flush()
{
    file->Flush();
}

void CArchive::Close()
{
    Flush();
}

void CArchive::Abort()
{
}

BOOL CArchive::ReadString(CString& line)
{
    line.Empty();
    bool any = false;

    for (char character = 0; file->Read(&character, 1) == 1;)
    {
        any = true;

        if (character == '\n')
        {
            break;
        }

        line += character;
    }

    line.TrimRight('\r');
    return any ? TRUE : FALSE;
}

void CArchive::WriteString(LPCTSTR text)
{
    Write(text, static_cast<UINT>(std::strlen(text)));
}

void CArchive::ReadAll(void* data, UINT count)
{
    if (file->Read(data, count) != count)
    {
        throw new CArchiveException(CArchiveException::endOfFile, file->GetFilePath());
    }
}

CArchive& CArchive::operator<<(BYTE value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(char value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(WORD value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(short value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(int value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(unsigned int value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(long value)
{
    return *this << static_cast<int>(value);
}

CArchive& CArchive::operator<<(float value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator<<(double value)
{
    Write(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(BYTE& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(char& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(WORD& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(short& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(int& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(unsigned int& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(long& value)
{
    int read = 0;
    *this >> read;
    value = read;
    return *this;
}

CArchive& CArchive::operator>>(float& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}

CArchive& CArchive::operator>>(double& value)
{
    ReadAll(&value, sizeof(value));
    return *this;
}
