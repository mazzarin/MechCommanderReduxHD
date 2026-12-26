#include "PortableHandle.h"

#ifndef _WIN32

#include "PortableFile.h"

#include <cerrno>
#include <cstring>
#include <compare>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
    /// <summary>What a file is made with before the user's mask: read and write for all.</summary>
    constexpr mode_t NEW_FILE_MODE = 0666;
    /// <summary>A FILETIME's units, and the seconds from its start, 1601, to 1970's.</summary>
    constexpr uint64_t TIME_UNITS_A_SECOND = 10'000'000;
    constexpr uint64_t NANOSECONDS_A_TIME_UNIT = 100;
    constexpr int64_t SECONDS_TO_1970 = 11'644'473'600;
    /// <summary>What a view's offset is a multiple of (Windows' allocation granularity).</summary>
    constexpr uint64_t VIEW_GRANULARITY = 0x10000;

    /// <summary>What a handle stands for: an open file, or one found; closing it deletes it.</summary>
    struct OpenHandle
    {
        OpenHandle() = default;
        virtual ~OpenHandle() = default;
        OpenHandle(const OpenHandle&) = delete;
        OpenHandle& operator=(const OpenHandle&) = delete;
    };

    /// <summary>An open file, or its bytes to view.</summary>
    struct OpenFile : OpenHandle
    {
        explicit OpenFile(int descriptor) : descriptor(descriptor) {}

        ~OpenFile() override
        {
            close(descriptor);

            if (!deletedOnClose.empty())
            {
                std::error_code ignored;
                std::filesystem::remove(deletedOnClose, ignored);
            }
        }

        int descriptor;
        /// <summary>The file, where closing it deletes it; else empty.</summary>
        std::filesystem::path deletedOnClose;
    };

    thread_local DWORD lastError = ERROR_SUCCESS;

    /// <summary>The views open and their sizes, which munmap asks for.</summary>
    std::mutex viewsMutex;
    std::map<const void*, size_t> views;

    /// <summary>The file <paramref name="handle"/> stands for, or null (GetLastError says so).</summary>
    OpenFile* fileOf(HANDLE handle)
    {
        auto* const file = handle == nullptr || handle == INVALID_HANDLE_VALUE
                               ? nullptr
                               : dynamic_cast<OpenFile*>(static_cast<OpenHandle*>(handle));

        if (file == nullptr)
        {
            SetLastError(ERROR_INVALID_HANDLE);
        }

        return file;
    }

    /// <summary><paramref name="handle"/>'s HANDLE, the caller's to close.</summary>
    HANDLE give(std::unique_ptr<OpenHandle> handle)
    {
        return handle.release();
    }

    /// <summary>The size of <paramref name="file"/>, or -1 (GetLastError says why).</summary>
    int64_t sizeOf(const OpenFile& file)
    {
        struct stat status = {};

        if (fstat(file.descriptor, &status) != 0)
        {
            setLastErrno(errno);
            return -1;
        }

        return status.st_size;
    }
}

DWORD GetLastError()
{
    return lastError;
}

void SetLastError(DWORD error)
{
    lastError = error;
}

void setLastErrno(int error)
{
    switch (error)
    {
        case 0:
        {
            SetLastError(ERROR_SUCCESS);
            break;
        }

        case ENOENT:
        {
            SetLastError(ERROR_FILE_NOT_FOUND);
            break;
        }

        case ENOTDIR:
        {
            SetLastError(ERROR_PATH_NOT_FOUND);
            break;
        }

        case EACCES:
        case EPERM:
        case EROFS:
        case EISDIR:
        {
            SetLastError(ERROR_ACCESS_DENIED);
            break;
        }

        case EEXIST:
        {
            SetLastError(ERROR_FILE_EXISTS);
            break;
        }

        case EBADF:
        {
            SetLastError(ERROR_INVALID_HANDLE);
            break;
        }

        case EINVAL:
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            break;
        }

        case ENOSPC:
        {
            SetLastError(ERROR_DISK_FULL);
            break;
        }

        default:
        {
            SetLastError(ERROR_GEN_FAILURE);
            break;
        }
    }
}

DWORD FormatMessageA(DWORD, const void*, DWORD error, DWORD, char* text, DWORD size, void*)
{
    const char* words = nullptr;

    switch (error)
    {
        case ERROR_FILE_NOT_FOUND:
        {
            words = "The system cannot find the file specified.\r\n";
            break;
        }

        case ERROR_PATH_NOT_FOUND:
        {
            words = "The system cannot find the path specified.\r\n";
            break;
        }

        case ERROR_ACCESS_DENIED:
        {
            words = "Access is denied.\r\n";
            break;
        }

        case ERROR_INVALID_HANDLE:
        {
            words = "The handle is invalid.\r\n";
            break;
        }

        case ERROR_DISK_FULL:
        {
            words = "There is not enough space on the disk.\r\n";
            break;
        }

        case ERROR_FILE_INVALID:
        {
            words = "The volume for a file has been externally altered so that the opened file is no longer valid.\r\n";
            break;
        }

        default:
            break;
    }

    if (words == nullptr || std::strlen(words) >= size)
    {
        return 0;
    }

    std::strcpy(text, words);
    return static_cast<DWORD>(std::strlen(words));
}

HANDLE CreateFileA(const char* path, DWORD access, DWORD, void*, DWORD disposition, DWORD flags, HANDLE)
{
    // Asking to delete it too asks no more of a file here: that's its folder's to allow.
    int how = (access & GENERIC_WRITE) == 0 ? O_RDONLY : (access & GENERIC_READ) == 0 ? O_WRONLY : O_RDWR;

    switch (disposition)
    {
        case CREATE_NEW:
        {
            how |= O_CREAT | O_EXCL;
            break;
        }

        case CREATE_ALWAYS:
        {
            how |= O_CREAT | O_TRUNC;
            break;
        }

        case OPEN_ALWAYS:
        {
            how |= O_CREAT;
            break;
        }

        default:
            break;
    }

    const std::filesystem::path file = portablePath(path);
    const int descriptor = open(file.c_str(), how | O_CLOEXEC, NEW_FILE_MODE);

    if (descriptor < 0)
    {
        setLastErrno(errno);
        return INVALID_HANDLE_VALUE;
    }

    auto opened = std::make_unique<OpenFile>(descriptor);
    struct stat status = {};

    // A folder opens to read here, which it doesn't on Windows.
    if (fstat(descriptor, &status) != 0 || S_ISDIR(status.st_mode))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }

    if ((flags & FILE_FLAG_DELETE_ON_CLOSE) != 0)
    {
        opened->deletedOnClose = file;
    }

    return give(std::move(opened));
}

BOOL ReadFile(HANDLE file, void* buffer, DWORD size, DWORD* read, void*)
{
    *read = 0;
    const OpenFile* const opened = fileOf(file);

    if (opened == nullptr)
    {
        return FALSE;
    }

    while (*read < size)
    {
        const ssize_t got = ::read(opened->descriptor, static_cast<char*>(buffer) + *read, size - *read);

        if (got < 0 && errno == EINTR)
        {
            continue;
        }

        if (got < 0)
        {
            setLastErrno(errno);
            return FALSE;
        }

        if (got == 0)
        {
            break;
        }

        *read += static_cast<DWORD>(got);
    }

    return TRUE;
}

BOOL WriteFile(HANDLE file, const void* buffer, DWORD size, DWORD* written, void*)
{
    *written = 0;
    const OpenFile* const opened = fileOf(file);

    if (opened == nullptr)
    {
        return FALSE;
    }

    while (*written < size)
    {
        const ssize_t put = write(opened->descriptor, static_cast<const char*>(buffer) + *written, size - *written);

        if (put < 0 && errno == EINTR)
        {
            continue;
        }

        if (put < 0)
        {
            setLastErrno(errno);
            return FALSE;
        }

        *written += static_cast<DWORD>(put);
    }

    return TRUE;
}

DWORD SetFilePointer(HANDLE file, LONG distance, LONG*, DWORD from)
{
    const OpenFile* const opened = fileOf(file);

    if (opened == nullptr)
    {
        return INVALID_SET_FILE_POINTER;
    }

    const int origin = from == FILE_BEGIN ? SEEK_SET : from == FILE_CURRENT ? SEEK_CUR : SEEK_END;
    const off_t position = lseek(opened->descriptor, distance, origin);

    if (position < 0)
    {
        setLastErrno(errno);
        return INVALID_SET_FILE_POINTER;
    }

    return static_cast<DWORD>(position);
}

DWORD GetFileSize(HANDLE file, DWORD* high)
{
    const OpenFile* const opened = fileOf(file);
    const int64_t size = opened == nullptr ? -1 : sizeOf(*opened);

    if (size < 0)
    {
        return INVALID_FILE_SIZE;
    }

    if (high != nullptr)
    {
        *high = static_cast<DWORD>(static_cast<uint64_t>(size) >> 32);
    }

    return static_cast<DWORD>(size);
}

HANDLE CreateFileMappingA(HANDLE file, void*, DWORD protection, DWORD, DWORD, const char*)
{
    const OpenFile* const opened = fileOf(file);

    if (opened == nullptr)
    {
        return nullptr;
    }

    if (protection != PAGE_READONLY)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }

    const int64_t size = sizeOf(*opened);

    if (size <= 0)
    {
        SetLastError(ERROR_FILE_INVALID);
        return nullptr;
    }

    // Its own, as the file may be closed first.
    const int descriptor = fcntl(opened->descriptor, F_DUPFD_CLOEXEC, 0);

    if (descriptor < 0)
    {
        setLastErrno(errno);
        return nullptr;
    }

    return give(std::make_unique<OpenFile>(descriptor));
}

void* MapViewOfFile(HANDLE mapping, DWORD, DWORD highOffset, DWORD lowOffset, size_t size)
{
    const OpenFile* const file = fileOf(mapping);
    const int64_t fileSize = file == nullptr ? -1 : sizeOf(*file);

    if (fileSize < 0)
    {
        return nullptr;
    }

    const uint64_t offset = static_cast<uint64_t>(highOffset) << 32 | lowOffset;

    if (offset % VIEW_GRANULARITY != 0 || offset >= static_cast<uint64_t>(fileSize) ||
        size > static_cast<uint64_t>(fileSize) - offset)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return nullptr;
    }

    const size_t length = size != 0 ? size : static_cast<size_t>(static_cast<uint64_t>(fileSize) - offset);
    void* const view = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, file->descriptor, static_cast<off_t>(offset));

    if (view == MAP_FAILED)
    {
        setLastErrno(errno);
        return nullptr;
    }

    const std::scoped_lock lock(viewsMutex);
    views[view] = length;
    return view;
}

BOOL UnmapViewOfFile(const void* view)
{
    const std::scoped_lock lock(viewsMutex);
    const auto found = views.find(view);

    if (found == views.end())
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    munmap(const_cast<void*>(view), found->second);
    views.erase(found);
    return TRUE;
}

BOOL CloseHandle(HANDLE handle)
{
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    delete static_cast<OpenHandle*>(handle);
    return TRUE;
}

HANDLE FindFirstFileA(const char* path, WIN32_FIND_DATAA* found)
{
    const DWORD attributes = GetFileAttributesA(path);

    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }

    found->dwFileAttributes = attributes;
    const std::filesystem::path file = portablePath(path);
    std::error_code error;
    const uintmax_t size = std::filesystem::file_size(file, error);
    // A folder has none.
    found->nFileSizeLow = error ? 0 : static_cast<DWORD>(size);
    std::snprintf(found->cFileName, sizeof(found->cFileName), "%s", file.filename().c_str());
    return give(std::make_unique<OpenHandle>());
}

BOOL FindClose(HANDLE find)
{
    return CloseHandle(find);
}

BOOL GetFileAttributesExA(const char* path, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA* data)
{
    struct stat status = {};

    if (stat(portablePath(path).c_str(), &status) != 0)
    {
        setLastErrno(errno);
        return FALSE;
    }

#ifdef __APPLE__
    const timespec& written = status.st_mtimespec;
#else
    const timespec& written = status.st_mtim;
#endif
    const uint64_t time = static_cast<uint64_t>(written.tv_sec + SECONDS_TO_1970) * TIME_UNITS_A_SECOND +
                          static_cast<uint64_t>(written.tv_nsec) / NANOSECONDS_A_TIME_UNIT;
    data->dwFileAttributes = GetFileAttributesA(path);
    data->ftLastWriteTime = {.dwLowDateTime = static_cast<DWORD>(time),
                             .dwHighDateTime = static_cast<DWORD>(time >> std::numeric_limits<DWORD>::digits)};
    return TRUE;
}

LONG CompareFileTime(const FILETIME* first, const FILETIME* second)
{
    const auto order = std::pair(first->dwHighDateTime, first->dwLowDateTime) <=>
                       std::pair(second->dwHighDateTime, second->dwLowDateTime);
    return order < 0 ? -1 : order > 0 ? 1 : 0;
}

#endif
