// The Mac's shared installer's download (MCSetupPlaceMac.h): POSIX calls alone, in an Objective-C++ file so the Windows
// project, which builds every .cpp in this folder, never meets it.
#include "MCSetupPlaceMac.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstring>
#include <format>
#include <system_error>
#include <vector>

namespace
{
    using namespace MCCurrentSetup;

    /// <summary>The package's name in its folder: Installer shows the package's own title, not this.</summary>
    constexpr std::string_view FileName = "MechCommander Redux HD.pkg";
    /// <summary>The mark macOS puts on what's downloaded, which has Installer ask for Open Anyway.</summary>
    constexpr const char* QuarantineMark = "com.apple.quarantine";
    /// <summary>mkdtemp's six letters it fills in.</summary>
    constexpr std::string_view FolderLetters = "XXXXXX";
    /// <summary>Read only, by the player alone.</summary>
    constexpr mode_t HeldMode = S_IRUSR;
    constexpr mode_t WrittenMode = S_IRUSR | S_IWUSR;
    constexpr size_t ReadBytes = size_t{1} << 20;

    /// <summary>What <paramref name="error"/> (an errno) means for the player: a full disk, or the reason.</summary>
    MCFailure Failed(int error, std::string_view doing)
    {
        if (error == ENOSPC || error == EDQUOT)
        {
            return {.Problem = MCProblem::NoRoom, .Reason = std::format("{}: {}", doing, std::strerror(error))};
        }

        return {.Problem = MCProblem::NotSaved, .Reason = std::format("{}: {}", doing, std::strerror(error))};
    }

    /// <summary>
    /// Whether <paramref name="folder"/> is one this installer made: named as mkdtemp names them, a folder of the player's
    /// (not a link), holding the package at most. Anything else is left, whatever its name.
    /// </summary>
    bool Ours(const std::filesystem::path& folder)
    {
        const std::string name = folder.filename().string();

        if (name.size() != MCSetupPlaceMac::FolderPrefix.size() + FolderLetters.size() ||
            !name.starts_with(MCSetupPlaceMac::FolderPrefix) ||
            !std::ranges::all_of(name.substr(MCSetupPlaceMac::FolderPrefix.size()),
                                 [](unsigned char letter) { return std::isalnum(letter) != 0; }))
        {
            return false;
        }

        struct stat about{};

        if (lstat(folder.c_str(), &about) != 0 || !S_ISDIR(about.st_mode) || about.st_uid != getuid())
        {
            return false;
        }

        std::error_code error;
        std::filesystem::directory_iterator inside(folder, error);

        for (; !error && inside != std::filesystem::directory_iterator(); inside.increment(error))
        {
            if (inside->path().filename() != FileName || inside->is_symlink(error) || !inside->is_regular_file(error))
            {
                return false;
            }
        }

        return !error;
    }

    /// <summary>
    /// Deletes the package in <paramref name="folder"/>, then the folder if that left it empty: anything else put there
    /// stays, and so does the folder. Tidying only: what can't go now goes on a later run.
    /// </summary>
    void RemovePackage(const std::filesystem::path& folder)
    {
        std::error_code later;
        std::filesystem::remove(folder / FileName, later);
        std::filesystem::remove(folder, later);
    }

    /// <summary>Closes <paramref name="descriptor"/> if it's open.</summary>
    void Close(int& descriptor)
    {
        if (descriptor >= 0)
        {
            close(descriptor);
            descriptor = -1;
        }
    }
}

MCSetupPlaceMac::MCSetupPlaceMac(std::filesystem::path temp) : _Temp(std::move(temp)) {}

MCSetupPlaceMac::~MCSetupPlaceMac()
{
    Clear();
}

std::filesystem::path MCSetupPlaceMac::Temp()
{
    // macOS's per-user temp folder (/var/folders/.../T/), which only its user can open. None is no folder at all, never a
    // shared one: the download is then refused.
    std::array<char, PATH_MAX> path{};
    const size_t length = confstr(_CS_DARWIN_USER_TEMP_DIR, path.data(), path.size());

    if (length == 0 || length > path.size())
    {
        return {};
    }

    return std::filesystem::path(path.data());
}

std::expected<void, MCFailure> MCSetupPlaceMac::Start()
{
    Clear();

    if (_Temp.empty())
    {
        return std::unexpected(MCFailure{.Problem = MCProblem::NotSaved, .Reason = "macOS gave no temp folder of yours"});
    }

    // Made by mkdtemp: a new name, and open to the player alone.
    std::string folder = (_Temp / std::format("{}{}", FolderPrefix, FolderLetters)).string();

    if (mkdtemp(folder.data()) == nullptr)
    {
        return std::unexpected(Failed(errno, std::format("making a folder in {}", _Temp.string())));
    }

    _Folder = folder;
    _File = _Folder / FileName;
    _Descriptor = open(_File.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, WrittenMode);

    if (_Descriptor < 0)
    {
        return std::unexpected(Failed(errno, "making the download's file"));
    }

    return {};
}

std::expected<void, MCFailure> MCSetupPlaceMac::Write(std::span<const char> bytes)
{
    if (_Descriptor < 0 || _Held)
    {
        return std::unexpected(MCFailure{.Problem = MCProblem::NotSaved, .Reason = "the download isn't open"});
    }

    while (!bytes.empty())
    {
        const ssize_t written = write(_Descriptor, bytes.data(), bytes.size());

        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            return std::unexpected(Failed(errno, "writing the download"));
        }

        bytes = bytes.subspan(static_cast<size_t>(written));
    }

    return {};
}

std::expected<MCHeld, MCFailure> MCSetupPlaceMac::Hold()
{
    if (_Descriptor < 0 || _Held)
    {
        return std::unexpected(MCFailure{.Problem = MCProblem::NotSaved, .Reason = "the download isn't open"});
    }

    // The mark first (it needs the file writable): nothing is opened before the check, and one that fails goes.
    if (fremovexattr(_Descriptor, QuarantineMark, 0) != 0 && errno != ENOATTR)
    {
        return std::unexpected(Failed(errno, "taking the download's mark off"));
    }

    if (fsync(_Descriptor) != 0 || fchmod(_Descriptor, HeldMode) != 0)
    {
        return std::unexpected(Failed(errno, "finishing the download"));
    }

    Close(_Descriptor);
    _Held = true;

    // Read back from the disk, so what's checked is what Installer will read.
    const int reading = open(_File.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);

    if (reading < 0)
    {
        return std::unexpected(Failed(errno, "reading the download back"));
    }

    MCSha256::MCHasher hasher;
    std::vector<char> buffer(ReadBytes);
    uint64_t size = 0;

    for (;;)
    {
        const ssize_t got = read(reading, buffer.data(), buffer.size());

        if (got < 0 && errno == EINTR)
        {
            continue;
        }

        if (got < 0)
        {
            const int error = errno;
            close(reading);
            return std::unexpected(Failed(error, "reading the download back"));
        }

        if (got == 0)
        {
            break;
        }

        hasher.Add(std::span<const char>(buffer.data(), static_cast<size_t>(got)));
        size += static_cast<uint64_t>(got);
    }

    close(reading);
    return MCHeld{.Size = size, .Sha256 = hasher.Finish()};
}

std::expected<std::filesystem::path, MCFailure> MCSetupPlaceMac::Ready(const MCChecked& checked) const
{
    if (!_Held || !checked.In(*this))
    {
        return std::unexpected(
            MCFailure{.Problem = MCProblem::NotStarted, .Reason = "the package isn't the one downloaded and checked"});
    }

    return _File;
}

void MCSetupPlaceMac::Clear()
{
    Close(_Descriptor);
    _Held = false;

    if (!_Folder.empty())
    {
        // A read-only file goes from its folder: it's the folder that's written. What can't go now ClearOld takes a day
        // later, so there's nothing more to do here.
        RemovePackage(_Folder);
        _Folder.clear();
        _File.clear();
    }
}

void MCSetupPlaceMac::KeepFresh() const
{
    // Tidying only: a folder that can't be marked may go a day after it was made.
    if (!_Folder.empty())
    {
        utimes(_Folder.c_str(), nullptr);
    }
}

void MCSetupPlaceMac::ClearOld(const std::filesystem::path& temp, std::chrono::hours age)
{
    // Tidying only: a folder it can't read or delete now is tried again on the next run.
    if (temp.empty())
    {
        return;
    }

    std::error_code error;
    const auto now = std::filesystem::file_time_type::clock::now();
    std::filesystem::directory_iterator entry(temp, error);

    for (; !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
    {
        // Its own first, by name and without following links: nothing else in the folder is looked into.
        if (!Ours(entry->path()))
        {
            continue;
        }

        std::error_code entryError;
        const auto written = entry->last_write_time(entryError);

        if (!entryError && now - written >= age)
        {
            RemovePackage(entry->path());
        }
    }
}
