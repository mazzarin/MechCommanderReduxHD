// Built without the precompiled header: Windows.h and MCCore's Win32 stand-ins can't meet.

#include "platform/MCTrash.h"

#include "platform/MCUtf8Path.h"

#include <chrono>
#include <format>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>
#else
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
    std::filesystem::path& TestsHome()
    {
        static std::filesystem::path home;
        return home;
    }

    /// <summary>A path as a .trashinfo has it: the bytes a URL can't hold as their numbers.</summary>
    std::string Escaped(std::string_view path)
    {
        constexpr std::string_view Kept = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.~/";
        std::string escaped;

        for (const char letter : path)
        {
            escaped += Kept.contains(letter)
                           ? std::string(1, letter)
                           : std::format("%{:02X}", static_cast<unsigned>(static_cast<unsigned char>(letter)));
        }

        return escaped;
    }

    /// <summary>Into the Trash at <paramref name="trash"/>, under a name no other in it has.</summary>
    std::error_code MoveInto(const std::filesystem::path& path, const std::filesystem::path& trash)
    {
        constexpr int32_t MostNames = 1000;
        std::error_code error;
        std::filesystem::create_directories(trash / "files", error);
        std::filesystem::create_directories(trash / "info", error);

        if (error)
        {
            return error;
        }

        for (int32_t number = 1; number <= MostNames; number++)
        {
            std::filesystem::path name = path.filename();

            if (number > 1)
            {
                name += std::format(".{}", number);
            }

            std::filesystem::path info = trash / "info" / name;
            info += ".trashinfo";

            if (std::filesystem::exists(trash / "files" / name, error) || std::filesystem::exists(info, error))
            {
                continue;
            }

            // What it's restored by is written first, as the specification asks.
            const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
            std::ofstream out(info, std::ios::binary);
            out << "[Trash Info]\nPath=" << Escaped(MCFileSystem::ToUtf8(std::filesystem::absolute(path, error)))
                << std::format("\nDeletionDate={:%Y-%m-%dT%H:%M:%S}\n", now);
            out.close();

            if (!out)
            {
                return std::make_error_code(std::errc::io_error);
            }

            std::filesystem::rename(path, trash / "files" / name, error);

            if (error)
            {
                std::error_code ignored;
                std::filesystem::remove(info, ignored);
            }

            return error;
        }

        return std::make_error_code(std::errc::file_exists);
    }
}

std::expected<void, std::string> MCTrash::PutInto(const std::filesystem::path& path, const std::filesystem::path& home,
                                                  const std::filesystem::path& onItsDisk)
{
    std::error_code error = MoveInto(path, home);

    if (error == std::errc::cross_device_link)
    {
        error = MoveInto(path, onItsDisk);
    }

    return error ? std::expected<void, std::string>(std::unexpected(error.message()))
                 : std::expected<void, std::string>();
}

#if defined(_WIN32)

static std::expected<void, std::string> PutInSystems(const std::filesystem::path& path)
{
    std::error_code error;
    // The list of what goes ends in a second null.
    std::wstring from = std::filesystem::absolute(path, error).make_preferred().wstring();
    from.push_back(L'\0');
    SHFILEOPSTRUCTW operation{};
    operation.wFunc = FO_DELETE;
    operation.pFrom = from.c_str();
    // Asked nothing, unless the Recycle Bin can't take it and it would be gone for good.
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT | FOF_NOERRORUI;
    const int result = SHFileOperationW(&operation);

    if (result != 0 || operation.fAnyOperationsAborted)
    {
        return std::unexpected(result != 0 ? std::format("the shell answers {:#x}", result) : "it was called off");
    }

    return {};
}

#elif defined(__APPLE__)

static std::expected<void, std::string> PutInSystems(const std::filesystem::path& path)
{
    // Foundation's NSFileManager trashItemAtURL, asked through the Objective-C runtime so this file is every system's.
    const std::string text = path.string();
    std::error_code error;
    const CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(text.data()),
                                                                 static_cast<CFIndex>(text.size()),
                                                                 std::filesystem::is_directory(path, error));
    const Class files = objc_getClass("NSFileManager");

    if (url == nullptr || files == nullptr)
    {
        return std::unexpected("its path can't be read");
    }

    const id manager = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(files, sel_registerName("defaultManager"));
    id failure = nullptr;
    const bool isDone = reinterpret_cast<BOOL (*)(id, SEL, CFURLRef, id*, id*)>(objc_msgSend)(
        manager, sel_registerName("trashItemAtURL:resultingItemURL:error:"), url, nullptr, &failure);
    CFRelease(url);
    return isDone ? std::expected<void, std::string>() : std::unexpected("the Finder's Trash doesn't take it");
}

#else

static std::expected<void, std::string> PutInSystems(const std::filesystem::path& path)
{
    const char* const data = std::getenv("XDG_DATA_HOME");
    const char* const user = std::getenv("HOME");

    if ((data == nullptr || *data != '/') && (user == nullptr || *user == '\0'))
    {
        return std::unexpected("there's no home folder");
    }

    const std::filesystem::path home =
        (data != nullptr && *data == '/' ? std::filesystem::path(data) : std::filesystem::path(user) / ".local/share") /
        "Trash";

    // The top folder of the disk it's on.
    const auto diskOf = [](const std::filesystem::path& folder)
    {
        struct stat info{};
        return stat(folder.c_str(), &info) == 0 ? static_cast<int64_t>(info.st_dev) : -1;
    };

    std::error_code error;
    std::filesystem::path top = std::filesystem::absolute(path, error).parent_path();

    while (top.has_relative_path() && diskOf(top.parent_path()) == diskOf(top))
    {
        top = top.parent_path();
    }

    return MCTrash::PutInto(path, home, top / std::format(".Trash-{}", getuid()));
}

#endif

std::expected<void, std::string> MCTrash::Put(const std::filesystem::path& path)
{
    return TestsHome().empty() ? PutInSystems(path) : PutInto(path, TestsHome(), TestsHome());
}

void MCTrash::SetForTests(const std::filesystem::path& home)
{
    TestsHome() = home;
}
