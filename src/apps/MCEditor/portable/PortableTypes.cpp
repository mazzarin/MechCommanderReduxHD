#include "PortableTypes.h"

#ifndef _WIN32

#include "PortableFile.h"
#include "PortableHandle.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <string_view>
#include <system_error>

#include <sys/stat.h>
#include <unistd.h>

namespace
{
    /// <summary>What a character the code page lacks becomes.</summary>
    constexpr char UNMAPPED = '?';
    /// <summary>What a badly formed UTF-8 character becomes.</summary>
    constexpr wchar_t REPLACEMENT = 0xfffd;
    /// <summary>Windows-1252's first byte that isn't its Unicode code, and the first after them.</summary>
    constexpr unsigned FIRST_REMAPPED = 0x80;
    constexpr unsigned FIRST_LATIN = 0xa0;

    /// <summary>
    /// Windows-1252's 0x80-0x9f in Unicode; the five it doesn't define are the control characters of their value, as
    /// Windows converts them.
    /// </summary>
    constexpr wchar_t WINDOWS_1252[FIRST_LATIN - FIRST_REMAPPED] = {
        0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160,
        0x2039, 0x0152, 0x008d, 0x017d, 0x008f, 0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022,
        0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178};

    /// <summary>The UTF-8 character at the start of <paramref name="text"/>, stepped over.</summary>
    wchar_t takeUtf8(std::string_view& text)
    {
        const auto first = static_cast<unsigned char>(text.front());
        text.remove_prefix(1);

        if (first < 0x80)
        {
            return static_cast<wchar_t>(first);
        }

        const int more = first >= 0xf0 && first < 0xf8 ? 3 : first >= 0xe0 ? 2 : first >= 0xc2 ? 1 : 0;

        if (more == 0 || first >= 0xf8 || text.size() < static_cast<size_t>(more))
        {
            return REPLACEMENT;
        }

        uint32_t code = first & (0x3fu >> more);

        for (int i = 0; i < more; ++i)
        {
            const auto next = static_cast<unsigned char>(text[static_cast<size_t>(i)]);

            if ((next & 0xc0) != 0x80)
            {
                return REPLACEMENT;
            }

            code = code << 6 | (next & 0x3f);
        }

        text.remove_prefix(static_cast<size_t>(more));
        return static_cast<wchar_t>(code);
    }

    /// <summary><paramref name="character"/> added to <paramref name="text"/> in UTF-8.</summary>
    void appendUtf8(std::string& text, wchar_t character)
    {
        const auto code = static_cast<uint32_t>(character);

        if (code < 0x80)
        {
            text += static_cast<char>(code);
        }
        else if (code < 0x800)
        {
            text += static_cast<char>(0xc0 | code >> 6);
            text += static_cast<char>(0x80 | (code & 0x3f));
        }
        else if (code < 0x10000)
        {
            text += static_cast<char>(0xe0 | code >> 12);
            text += static_cast<char>(0x80 | (code >> 6 & 0x3f));
            text += static_cast<char>(0x80 | (code & 0x3f));
        }
        else
        {
            text += static_cast<char>(0xf0 | code >> 18);
            text += static_cast<char>(0x80 | (code >> 12 & 0x3f));
            text += static_cast<char>(0x80 | (code >> 6 & 0x3f));
            text += static_cast<char>(0x80 | (code & 0x3f));
        }
    }

    /// <summary><paramref name="character"/> in Windows-1252.</summary>
    char toWindows1252(wchar_t character)
    {
        const auto code = static_cast<uint32_t>(character);

        if (code < FIRST_REMAPPED || (code >= FIRST_LATIN && code < 0x100))
        {
            return static_cast<char>(code);
        }

        for (unsigned i = 0; i < std::size(WINDOWS_1252); ++i)
        {
            if (WINDOWS_1252[i] == character)
            {
                return static_cast<char>(FIRST_REMAPPED + i);
            }
        }

        return UNMAPPED;
    }

    /// <summary>
    /// Copies <paramref name="result"/> out as the two conversions do: only its length when <paramref name="size"/> is 0,
    /// and nothing when it doesn't fit.
    /// </summary>
    template <typename Text, typename Character> int copyOut(const Text& result, Character* out, int size)
    {
        if (size == 0)
        {
            return static_cast<int>(result.size());
        }

        if (static_cast<size_t>(size) < result.size())
        {
            return 0;
        }

        std::ranges::copy(result, out);
        return static_cast<int>(result.size());
    }

    /// <summary>The path <paramref name="path"/> names, for a call that answers whether it worked.</summary>
    std::filesystem::path place(const char* path)
    {
        return portablePath(path);
    }

    /// <summary>Whether a call worked, for its answer and GetLastError's.</summary>
    BOOL answer(const std::error_code& error)
    {
        if (!error)
        {
            return TRUE;
        }

        setLastErrno(error.default_error_condition().value());
        return FALSE;
    }

    /// <summary>funopen's write for a text file: what goes to <paramref name="file"/>, a CR before each LF.</summary>
    int writeText(void* file, const char* text, int size)
    {
        auto* const out = static_cast<std::FILE*>(file);

        for (const char character : std::string_view(text, static_cast<size_t>(size)))
        {
            if ((character == '\n' && std::fputc('\r', out) == EOF) || std::fputc(character, out) == EOF)
            {
                return -1;
            }
        }

        return size;
    }

    /// <summary>funopen's close.</summary>
    int closeText(void* file)
    {
        return std::fclose(static_cast<std::FILE*>(file));
    }

    /// <summary>
    /// What's written to <paramref name="file"/> in text mode, as a file of its own that owns it; null, and errno, when
    /// it can't be made.
    /// </summary>
    std::FILE* textFileOver(std::FILE* file)
    {
#ifdef __APPLE__
        return funopen(file, nullptr, writeText, nullptr, closeText);
#else
        // funopen under glibc's name; its write says 0, never less, for one that failed.
        const cookie_io_functions_t functions{.read = nullptr,
                                              .write = [](void* out, const char* text, size_t size) -> ssize_t
                                              { return std::max(writeText(out, text, static_cast<int>(size)), 0); },
                                              .seek = nullptr,
                                              .close = closeText};
        return fopencookie(file, "w", functions);
#endif
    }

    /// <summary>Digits in every radix up to 36.</summary>
    constexpr char DIGITS[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    constexpr int DECIMAL = 10;
}

int MultiByteToWideChar(UINT codePage, DWORD, const char* text, int length, wchar_t* wide, int wideSize)
{
    std::string_view rest(text, length < 0 ? std::strlen(text) + 1 : static_cast<size_t>(length));
    std::wstring result;

    while (!rest.empty())
    {
        if (codePage == CP_UTF8)
        {
            result += takeUtf8(rest);
            continue;
        }

        const auto byte = static_cast<unsigned char>(rest.front());
        rest.remove_prefix(1);
        result += byte >= FIRST_REMAPPED && byte < FIRST_LATIN ? WINDOWS_1252[byte - FIRST_REMAPPED]
                                                               : static_cast<wchar_t>(byte);
    }

    return copyOut(result, wide, wideSize);
}

int WideCharToMultiByte(UINT codePage, DWORD, const wchar_t* wide, int wideLength, char* text, int textSize,
                        const char*, BOOL*)
{
    const std::wstring_view source(wide, wideLength < 0 ? std::wcslen(wide) + 1 : static_cast<size_t>(wideLength));
    std::string result;

    for (const wchar_t character : source)
    {
        if (codePage == CP_UTF8)
        {
            appendUtf8(result, character);
        }
        else
        {
            result += toWindows1252(character);
        }
    }

    return copyOut(result, text, textSize);
}

DWORD GetFileAttributesA(const char* path)
{
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(place(path), error);

    if (error || !std::filesystem::exists(status))
    {
        return INVALID_FILE_ATTRIBUTES;
    }

    if (std::filesystem::is_directory(status))
    {
        return FILE_ATTRIBUTE_DIRECTORY;
    }

    const bool writable = (status.permissions() & std::filesystem::perms::owner_write) != std::filesystem::perms::none;
    return writable ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_READONLY;
}

BOOL DeleteFileA(const char* path)
{
    std::error_code error;
    const std::filesystem::path file = place(path);

    if (std::filesystem::is_directory(file, error))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    const bool removed = std::filesystem::remove(file, error);

    if (!removed && !error)
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }

    return answer(error);
}

BOOL MoveFileExA(const char* from, const char* to, DWORD flags)
{
    std::error_code error;
    const std::filesystem::path target = place(to);

    if ((flags & MOVEFILE_REPLACE_EXISTING) == 0 && std::filesystem::exists(target, error))
    {
        SetLastError(ERROR_FILE_EXISTS);
        return FALSE;
    }

    std::filesystem::rename(place(from), target, error);
    return answer(error);
}

BOOL CopyFileA(const char* from, const char* to, BOOL failIfExists)
{
    std::error_code error;
    const auto options =
        failIfExists != FALSE ? std::filesystem::copy_options::none : std::filesystem::copy_options::overwrite_existing;
    std::filesystem::copy_file(place(from), place(to), options, error);

    // Windows leaves no part of a copy there was no room for.
    if (error == std::errc::no_space_on_device || error == std::errc::file_too_large || error == std::errc::io_error)
    {
        std::error_code ignored;
        std::filesystem::remove(place(to), ignored);
    }

    return answer(error);
}

DWORD GetCurrentProcessId()
{
    return static_cast<DWORD>(getpid());
}

BOOL CreateDirectoryA(const char* path, void*)
{
    std::error_code error;

    if (!std::filesystem::create_directory(place(path), error) && !error)
    {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }

    return answer(error);
}

DWORD GetModuleFileNameA(HMODULE, char* path, DWORD size)
{
    if (size != 0)
    {
        *path = '\0';
    }

    return 0;
}

char* lstrcpyA(char* to, const char* from)
{
    return std::strcpy(to, from);
}

char* _itoa(int value, char* text, int radix)
{
    char* out = text;
    auto rest = static_cast<unsigned>(value);

    // Only decimal numbers have a sign.
    if (value < 0 && radix == DECIMAL)
    {
        *out++ = '-';
        rest = 0u - rest;
    }

    char* const first = out;

    do
    {
        *out++ = DIGITS[rest % static_cast<unsigned>(radix)];
        rest /= static_cast<unsigned>(radix);
    } while (rest != 0);

    *out = '\0';
    std::reverse(first, out);
    return text;
}

int _stricmp(const char* a, const char* b)
{
    return _strnicmp(a, b, SIZE_MAX);
}

int _strnicmp(const char* a, const char* b, size_t count)
{
    constexpr auto lower = [](char character)
    {
        return character >= 'A' && character <= 'Z' ? character - 'A' + 'a'
                                                    : static_cast<int>(static_cast<unsigned char>(character));
    };

    for (; count != 0; --count, ++a, ++b)
    {
        const int difference = lower(*a) - lower(*b);

        if (difference != 0 || *a == '\0')
        {
            return difference;
        }
    }

    return 0;
}

int _fileno(std::FILE* file)
{
    return fileno(file);
}

LONG _filelength(int descriptor)
{
    struct stat status = {};
    return fstat(descriptor, &status) == 0 ? static_cast<LONG>(status.st_size) : -1;
}

int fopen_s(std::FILE** file, const char* path, const char* mode)
{
    const std::string_view how = mode;
    *file = std::fopen(place(path).c_str(), mode);

    if (*file == nullptr)
    {
        return errno;
    }

    if (how.starts_with('w') && how.find('b') == std::string_view::npos)
    {
        std::FILE* const text = textFileOver(*file);

        if (text == nullptr)
        {
            const int error = errno;
            std::fclose(*file);
            *file = nullptr;
            return error;
        }

        *file = text;
    }

    return 0;
}

#endif
