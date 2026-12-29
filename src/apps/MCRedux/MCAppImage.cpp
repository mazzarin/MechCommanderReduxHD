#include "MCAppImage.h"

#include "MCSteamVariables.h"
#include "platform/MCUtf8Path.h"
#include "update/MCUpdateDisk.h"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <optional>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <vector>

#ifdef __linux__
#include <linux/close_range.h>
#include <sys/vfs.h>
#endif

extern char** environ;

namespace
{
    using std::chrono::steady_clock;

    /// <summary>What an AppImage's own starter tells the program in it: the file's path, and the folder it's opened at.</summary>
    constexpr const char* AppImageVariable = "APPIMAGE";
    constexpr const char* AppDirVariable = "APPDIR";

    /// <summary>
    /// AppImageLauncher's name for the file it starts: left set, the new file would open the old one and answer with its
    /// build. And the variable that keeps it from asking where to keep the new file, in front of a try with no window.
    /// </summary>
    constexpr std::string_view TargetVariable = "TARGET_APPIMAGE";
    constexpr std::string_view LauncherOffVariable = "APPIMAGELAUNCHER_DISABLE";
    /// <summary>An AppImage's starter unpacks it with this set, and mounts nothing.</summary>
    constexpr std::string_view UnpackVariable = "APPIMAGE_EXTRACT_AND_RUN";
    constexpr std::string_view VariableOn = "=1";
    /// <summary>Set, the starter keeps what it unpacks.</summary>
    constexpr const char* KeepVariable = "NO_CLEANUP";
    /// <summary>The folder a starter unpacks into, in the temporary one: this and the AppImage's MD5 in hex.</summary>
    constexpr std::string_view UnpackedPrefix = "appimage_extracted_";
    constexpr size_t UnpackedDigits = 32;
    /// <summary>The temporary folder a program is told to use, and a starter's where it's told of none.</summary>
    constexpr const char* TemporaryVariable = "TMPDIR";
    constexpr const char* UsualTemporary = "/tmp";

    /// <summary>A download's name beside the AppImage: hidden, its build between the AppImage's name and this.</summary>
    constexpr std::string_view PartSuffix = ".part";
    constexpr std::string_view LockSuffix = ".lock";

    /// <summary>How often a try looks at its program.</summary>
    constexpr std::chrono::milliseconds LookEvery{20};
    /// <summary>What a program ended by force leaves its helpers (the mount's) to end by themselves.</summary>
    constexpr std::chrono::milliseconds HelpersEnd{200};
    /// <summary>The end of what a try's program says that's kept.</summary>
    constexpr size_t MostSaid = 4096;
    /// <summary>A file's mode without its kind: what chmod sets.</summary>
    constexpr mode_t Permissions = 07777;
    constexpr int64_t NanosecondsPerSecond = 1'000'000'000;
    /// <summary>The first file that isn't the standard input, output or error.</summary>
    constexpr int FirstFile = STDERR_FILENO + 1;

    /// <summary>".Name.AppImage.": what the files kept beside the AppImage begin with.</summary>
    std::string HiddenName(const MCAppImage::MCFile& file)
    {
        return "." + MCFileSystem::ToUtf8(file.Path.filename()) + ".";
    }

    /// <summary>Whether <paramref name="folder"/> is an AppImage mounted: a FUSE file system.</summary>
    bool Mounted([[maybe_unused]] const std::filesystem::path& folder)
    {
#ifdef __linux__
        constexpr uint32_t FuseFileSystem = 0x65735546;
        struct statfs at{};
        return statfs(folder.c_str(), &at) == 0 && static_cast<uint32_t>(at.f_type) == FuseFileSystem;
#else
        return false;
#endif
    }

    /// <summary>
    /// Where the AppImage <paramref name="program"/> lies in is open, mounted or unpacked, links resolved. None, and
    /// why, when it lies in none.
    /// </summary>
    std::expected<std::filesystem::path, std::string> OpenFolder(const std::filesystem::path& program)
    {
        const char* const named = std::getenv(AppImageVariable);
        const char* const opened = std::getenv(AppDirVariable);

        if (named == nullptr || *named == '\0' || opened == nullptr || *opened == '\0')
        {
            return std::unexpected("this copy doesn't run from an AppImage");
        }

        // Links resolved: the program's path, its folder's and the file's are the real ones, whatever they were started
        // by.
        std::error_code error;
        std::filesystem::path folder = std::filesystem::canonical(opened, error);
        const std::filesystem::path running =
            error ? std::filesystem::path() : std::filesystem::canonical(program, error);

        if (error || std::ranges::mismatch(folder, running).in1 != folder.end())
        {
            return std::unexpected(std::format("the AppImage {} is another program's", named));
        }

        return folder;
    }

    /// <summary>Whether <paramref name="folder"/>'s name is one a starter gives what it unpacks.</summary>
    bool NamedByStarter(const std::filesystem::path& folder)
    {
        const std::string name = folder.filename().string();
        return name.starts_with(UnpackedPrefix) && name.size() == UnpackedPrefix.size() + UnpackedDigits &&
               std::ranges::all_of(std::string_view(name).substr(UnpackedPrefix.size()),
                                   [](unsigned char digit) { return std::isxdigit(digit) != 0; });
    }

    /// <summary>The folder <paramref name="program"/> lies in that a starter named, links resolved; empty for none.</summary>
    std::filesystem::path UnpackedFolder(const std::filesystem::path& program)
    {
        std::error_code error;
        std::filesystem::path folder = std::filesystem::canonical(program, error);

        while (folder.has_relative_path() && !NamedByStarter(folder))
        {
            folder = folder.parent_path();
        }

        return folder.has_relative_path() ? folder : std::filesystem::path();
    }

    /// <summary>Whether <paramref name="folder"/> itself, no link to it, is the one open as <paramref name="held"/>.</summary>
    bool IsHeld(const std::filesystem::path& folder, int held)
    {
        struct stat named{};
        struct stat opened{};
        return lstat(folder.c_str(), &named) == 0 && fstat(held, &opened) == 0 && named.st_dev == opened.st_dev &&
               named.st_ino == opened.st_ino;
    }

    /// <summary>
    /// Whether the folder open as <paramref name="held"/>, named <paramref name="name"/>, is what the starter unpacked to
    /// start <paramref name="program"/>: this user's, right where that starter unpacks, of an AppImage that's still there.
    /// </summary>
    bool UnpackedForThis(const std::filesystem::path& program, const std::filesystem::path& name, int held)
    {
        const auto file = MCAppImage::Of(program);
        const char* const temporary = std::getenv(TemporaryVariable);
        // As the starter puts the path together, and tells it in APPDIR: a folder of that name elsewhere isn't its doing.
        const std::string unpacked =
            std::format("{}/{}", temporary != nullptr ? temporary : UsualTemporary, name.string());
        struct stat at{};
        return file && file->Unpacked && std::getenv(AppDirVariable) == unpacked && IsHeld(unpacked, held) &&
               fstat(held, &at) == 0 && at.st_uid == getuid();
    }

    /// <summary><paramref name="name"/> is <paramref name="value"/> among <paramref name="variables"/>.</summary>
    void SetVariable(std::vector<std::string>& variables, std::string_view name, std::string_view value)
    {
        std::erase_if(variables,
                      [&](std::string_view variable) { return variable.substr(0, variable.find('=')) == name; });
        variables.push_back(std::format("{}={}", name, value));
    }

    /// <summary>
    /// This process's variables, as the new file is to have them, tried or started again: with Steam's, which this
    /// process goes without.
    /// </summary>
    std::vector<std::string> Variables(bool unpacked)
    {
        std::vector<std::string> variables;

        for (char* const* at = environ; at != nullptr && *at != nullptr; ++at)
        {
            const std::string_view variable = *at;
            const std::string_view name = variable.substr(0, variable.find('='));

            if (name != TargetVariable && name != LauncherOffVariable && (!unpacked || name != UnpackVariable))
            {
                variables.emplace_back(variable);
            }
        }

        variables.push_back(std::string(LauncherOffVariable) + std::string(VariableOn));

        if (unpacked)
        {
            variables.push_back(std::string(UnpackVariable) + std::string(VariableOn));
        }

        for (const auto& [name, before] : MCSteamVariables::TakenOut())
        {
            SetVariable(variables, name, before);
        }

        return variables;
    }

    /// <summary>
    /// A temporary folder for a try alone, deleted with all in it after: where the new file unpacks itself to start, no
    /// one else would clear it away (<see cref="MCAppImage::MCUnpackedCopy"/>) when it's refused, or ended by force.
    /// </summary>
    class MCTryFolder
    {
    public:
        MCTryFolder()
        {
            std::error_code error;
            std::string folder = (std::filesystem::temp_directory_path(error) / "mcredux-try-XXXXXX").string();

            if (!error && mkdtemp(folder.data()) != nullptr)
            {
                _Path = std::move(folder);
                return;
            }

            SDL_Log("Updater: no folder of its own for the try (%s)",
                    error ? error.message().c_str() : std::strerror(errno));
        }

        ~MCTryFolder()
        {
            std::error_code error;

            if (!_Path.empty() && std::filesystem::remove_all(_Path, error) == static_cast<uintmax_t>(-1))
            {
                SDL_Log("Updater: the try's folder, %s, isn't deleted (%s)", _Path.c_str(), error.message().c_str());
            }
        }

        MCTryFolder(const MCTryFolder&) = delete;
        MCTryFolder& operator=(const MCTryFolder&) = delete;

        /// <summary>The folder; empty when none could be made.</summary>
        const std::string& Path() const { return _Path; }

    private:
        std::string _Path;
    };

    /// <summary>The words as exec takes them, good while <paramref name="words"/> is.</summary>
    std::vector<char*> Pointers(std::vector<std::string>& words)
    {
        std::vector<char*> pointers;
        pointers.reserve(words.size() + 1);

        for (std::string& word : words)
        {
            pointers.push_back(word.data());
        }

        pointers.push_back(nullptr);
        return pointers;
    }

    /// <summary>
    /// <paramref name="start"/>, which returns the system's error, tried again for as long as <paramref name="busy"/>
    /// while the program is held open for writing (a process the game was starting as it was written may hold it for a
    /// moment).
    /// </summary>
    template <typename Start> int WhileBusy(std::chrono::milliseconds busy, Start&& start)
    {
        const auto until = steady_clock::now() + busy;

        for (;;)
        {
            if (const int error = start(); error != ETXTBSY || steady_clock::now() >= until)
            {
                return error;
            }

            std::this_thread::sleep_for(LookEvery);
        }
    }

    int64_t Nanoseconds(const timespec& time)
    {
        return static_cast<int64_t>(time.tv_sec) * NanosecondsPerSecond + time.tv_nsec;
    }

    /// <summary>Deletes the file or link at <paramref name="path"/>, never a folder; whether none is left.</summary>
    bool DeleteFile(const std::filesystem::path& path)
    {
        if (unlink(path.c_str()) == 0 || errno == ENOENT)
        {
            return true;
        }

        SDL_Log("Updater: %s can't be deleted (%s)", MCFileSystem::ToUtf8(path).c_str(), std::strerror(errno));
        return false;
    }

    /// <summary>
    /// The download at <paramref name="part"/> isn't the one checked any more: a file there goes, to be fetched whole.
    /// </summary>
    std::string Changed(MCUpdateDisk& disk, const std::filesystem::path& part, const MCAppImage::MCLooks& look)
    {
        const bool left = look(part) && !disk.Remove(part);
        SDL_Log("Updater: %s isn't as downloaded%s", MCFileSystem::ToUtf8(part).c_str(),
                left ? ", nor can it be deleted" : "");
        return std::string(MCAppImage::ChangedText);
    }

    /// <summary>
    /// For as long as this lasts, programs this process starts can be waited for: started by a program that ignored
    /// SIGCHLD the game ignores it too, and the system then clears away the ended with no word of how.
    /// </summary>
    class MCWaitedFor
    {
    public:
        MCWaitedFor()
        {
            if (sigaction(SIGCHLD, nullptr, &_Before) == 0 &&
                (_Before.sa_handler == SIG_IGN || (_Before.sa_flags & SA_NOCLDWAIT) != 0))
            {
                struct sigaction usual{};
                usual.sa_handler = SIG_DFL;
                _Changed = sigaction(SIGCHLD, &usual, nullptr) == 0;
            }
        }

        ~MCWaitedFor()
        {
            if (_Changed)
            {
                sigaction(SIGCHLD, &_Before, nullptr);
            }
        }

        MCWaitedFor(const MCWaitedFor&) = delete;
        MCWaitedFor& operator=(const MCWaitedFor&) = delete;

    private:
        struct sigaction _Before{};
        bool _Changed = false;
    };

    /// <summary>The pipe a try's program says its build through; both ends close with it.</summary>
    class MCPipe
    {
    public:
        MCPipe()
        {
            if (pipe(_Ends.data()) != 0)
            {
                _Ends.fill(None);
                return;
            }

            // Neither goes to another program, and reading what isn't there yet never waits.
            for (const int end : _Ends)
            {
                fcntl(end, F_SETFD, FD_CLOEXEC);
            }

            fcntl(_Ends[Reading], F_SETFL, O_NONBLOCK);
        }

        ~MCPipe()
        {
            Close(Reading);
            Close(Writing);
        }

        MCPipe(const MCPipe&) = delete;
        MCPipe& operator=(const MCPipe&) = delete;

        bool Made() const { return _Ends[Reading] != None; }
        int WriteEnd() const { return _Ends[Writing]; }
        /// <summary>The program has its own by now.</summary>
        void CloseWriteEnd() { Close(Writing); }

        /// <summary>Adds what the program said since to <paramref name="said"/>, whose end alone is kept.</summary>
        void ReadInto(std::string& said) const
        {
            std::array<char, MostSaid> piece{};

            for (;;)
            {
                const ssize_t read = ::read(_Ends[Reading], piece.data(), piece.size());

                if (read < 0 && errno == EINTR)
                {
                    continue;
                }

                if (read <= 0)
                {
                    return;
                }

                said.append(piece.data(), static_cast<size_t>(read));

                if (said.size() > MostSaid)
                {
                    said.erase(0, said.size() - MostSaid);
                }
            }
        }

    private:
        static constexpr int None = -1;
        static constexpr size_t Reading = 0;
        static constexpr size_t Writing = 1;

        void Close(size_t end)
        {
            if (_Ends[end] != None)
            {
                close(_Ends[end]);
                _Ends[end] = None;
            }
        }

        std::array<int, 2> _Ends{None, None};
    };

    /// <summary>
    /// Starts <paramref name="program"/> for a try: in a process group of its own, with nothing to read, its output into
    /// <paramref name="out"/> and none of the game's open files; unpacked, into <paramref name="temporary"/> (empty:
    /// the usual folder). The system's error, or 0.
    /// </summary>
    int Spawn(const std::filesystem::path& program, bool unpacked, const std::string& temporary, int out,
              pid_t& started)
    {
        std::vector<std::string> words = {program.string(), std::string(MCAppImage::StartsSwitch)};
        std::vector<std::string> variables = Variables(unpacked);

        if (!temporary.empty())
        {
            SetVariable(variables, TemporaryVariable, temporary);
        }

        const std::vector<char*> argv = Pointers(words);
        const std::vector<char*> envp = Pointers(variables);
        constexpr const char* Nothing = "/dev/null";

        posix_spawn_file_actions_t files;
        posix_spawnattr_t attributes;

        if (const int error = posix_spawn_file_actions_init(&files); error != 0)
        {
            return error;
        }

        if (const int error = posix_spawnattr_init(&attributes); error != 0)
        {
            posix_spawn_file_actions_destroy(&files);
            return error;
        }

        posix_spawn_file_actions_addopen(&files, STDIN_FILENO, Nothing, O_RDONLY, 0);
        posix_spawn_file_actions_adddup2(&files, out, STDOUT_FILENO);
        posix_spawn_file_actions_addopen(&files, STDERR_FILENO, Nothing, O_WRONLY, 0);
        posix_spawnattr_setpgroup(&attributes, 0);
#ifdef __APPLE__
        posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_CLOEXEC_DEFAULT);
#else
        posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
        posix_spawn_file_actions_addclosefrom_np(&files, FirstFile);
#endif

        const int error = posix_spawn(&started, program.c_str(), &files, &attributes, argv.data(), envp.data());
        posix_spawnattr_destroy(&attributes);
        posix_spawn_file_actions_destroy(&files);
        return error;
    }

    /// <summary>Whether <paramref name="child"/> has ended. It's left for <see cref="Reap"/>, so its number stays its own.</summary>
    bool Ended(pid_t child)
    {
        siginfo_t info{};

        if (waitid(P_PID, static_cast<id_t>(child), &info, WEXITED | WNOHANG | WNOWAIT) != 0)
        {
            return errno == ECHILD;
        }

        return info.si_pid == child;
    }

    /// <summary>Waits for <paramref name="child"/>'s end: how it ended, or none when the system can't say.</summary>
    std::optional<int> Reap(pid_t child)
    {
        int status = 0;

        while (waitpid(child, &status, 0) != child)
        {
            if (errno != EINTR)
            {
                return std::nullopt;
            }
        }

        return status;
    }

    /// <summary>
    /// Ends <paramref name="child"/>, a try's program, if it still runs, and all it started: told to first, which lets
    /// a mounted AppImage unmount, then by force. It's still to be reaped, so its group's number is no other's.
    /// </summary>
    void End(pid_t child, std::chrono::milliseconds wait)
    {
        kill(-child, SIGTERM);

        for (const auto until = steady_clock::now() + wait; !Ended(child) && steady_clock::now() < until;)
        {
            std::this_thread::sleep_for(LookEvery);
        }

        std::this_thread::sleep_for(HelpersEnd);
        kill(-child, SIGKILL);
    }

    /// <summary>The last line of <paramref name="said"/> with anything in it.</summary>
    std::string_view LastLine(std::string_view said)
    {
        const size_t end = said.find_last_not_of("\r\n");
        said = said.substr(0, end == std::string_view::npos ? 0 : end + 1);
        const size_t before = said.find_last_of("\r\n");
        return before == std::string_view::npos ? said : said.substr(before + 1);
    }

    /// <summary>Every file open closes as the process becomes another program.</summary>
    void CloseFilesAsItStarts()
    {
#ifdef __linux__
        if (close_range(FirstFile, ~0U, CLOSE_RANGE_CLOEXEC) == 0)
        {
            return;
        }

        SDL_Log("Updater: the open files are marked one by one (%s)", std::strerror(errno));
#endif
        const int most = getdtablesize();

        for (int file = FirstFile; file < most; ++file)
        {
            if (const int flags = fcntl(file, F_GETFD); flags >= 0)
            {
                fcntl(file, F_SETFD, flags | FD_CLOEXEC);
            }
        }
    }
}

std::string MCAppImage::StartsText(uint64_t build)
{
    return std::format("{}\n", build);
}

std::optional<MCAppImage::MCMark> MCAppImage::Look(const std::filesystem::path& path)
{
    struct stat at{};

    if (lstat(path.c_str(), &at) != 0 || !S_ISREG(at.st_mode))
    {
        return std::nullopt;
    }

#ifdef __APPLE__
    const timespec written = at.st_mtimespec;
    const timespec changed = at.st_ctimespec;
#else
    const timespec written = at.st_mtim;
    const timespec changed = at.st_ctim;
#endif
    return MCMark{.Device = static_cast<uint64_t>(at.st_dev),
                  .Number = static_cast<uint64_t>(at.st_ino),
                  .Size = static_cast<uint64_t>(at.st_size),
                  .Written = Nanoseconds(written),
                  .Changed = Nanoseconds(changed),
                  .Mode = static_cast<uint32_t>(at.st_mode),
                  .Runs = access(path.c_str(), X_OK) == 0};
}

std::expected<MCAppImage::MCFile, std::string> MCAppImage::Of(const std::filesystem::path& program)
{
    const auto folder = OpenFolder(program);

    if (!folder)
    {
        return std::unexpected(folder.error());
    }

    const char* const named = std::getenv(AppImageVariable);
    std::error_code error;
    MCFile file{.Path = std::filesystem::canonical(named, error), .Mark = {}, .Unpacked = !Mounted(*folder)};

    if (error)
    {
        return std::unexpected(std::format("the AppImage {} isn't there ({})", named, error.message()));
    }

    const std::optional<MCMark> mark = Look(file.Path);

    if (!mark)
    {
        return std::unexpected(std::format("the AppImage {} can't be looked at", named));
    }

    file.Mark = *mark;
    return file;
}

std::expected<MCAppImage::MCFile, std::string> MCAppImage::Running(const std::filesystem::path& program)
{
    auto file = Of(program);

    if (file && access(file->Path.parent_path().c_str(), W_OK | X_OK) != 0)
    {
        return std::unexpected(std::format("the folder of {} can't be written to ({})",
                                           MCFileSystem::ToUtf8(file->Path), std::strerror(errno)));
    }

    return file;
}

MCAppImage::MCUnpackedCopy::MCUnpackedCopy(const std::filesystem::path& program)
{
    const std::filesystem::path folder = UnpackedFolder(program);

    if (folder.empty())
    {
        return;
    }

    const int held = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

    if (held < 0 || flock(held, LOCK_SH | LOCK_NB) != 0)
    {
        SDL_Log("The game's unpacked copy, %s, can't be held (%s)", MCFileSystem::ToUtf8(folder).c_str(),
                std::strerror(errno));

        if (held >= 0)
        {
            close(held);
        }

        return;
    }

    _Held = held;

    if (std::getenv(KeepVariable) == nullptr && UnpackedForThis(program, folder.filename(), held))
    {
        _Folder = folder;
    }
}

void MCAppImage::MCUnpackedCopy::Clear()
{
    if (_Held < 0)
    {
        return;
    }

    if (!_Folder.empty() && flock(_Held, LOCK_EX | LOCK_NB) == 0 && IsHeld(_Folder, _Held))
    {
        // Under another name first: the same version started now unpacks anew, not into what's being deleted.
        std::filesystem::path going = _Folder;
        going += std::format(".{}", getpid());
        std::error_code error;
        std::filesystem::rename(_Folder, going, error);

        if (!error && IsHeld(going, _Held))
        {
            std::filesystem::remove_all(going, error);
        }
        else if (!error)
        {
            // Another took its place at that very moment: back it goes, as a game may run from it.
            std::filesystem::rename(going, _Folder, error);
        }

        if (error)
        {
            SDL_Log("The game's unpacked copy, %s, isn't deleted (%s)", MCFileSystem::ToUtf8(_Folder).c_str(),
                    error.message().c_str());
        }
    }

    close(_Held);
    _Held = -1;
}

MCAppImage::MCThere MCAppImage::There(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted, const MCLooks& look)
{
    const std::optional<MCMark> at = look(file.Path);

    // Not by its number, which some disks (exFAT) give anew while the game runs: no other file has all three.
    if (at && at->Size == file.Mark.Size && at->Written == file.Mark.Written && at->Changed == file.Mark.Changed)
    {
        return MCThere::Started;
    }

    if (!at || at->Size != wanted.Size || !at->Runs)
    {
        return MCThere::Other;
    }

    const auto hash = disk.Hash(file.Path);
    return hash && *hash == wanted.Sha256 ? MCThere::New : MCThere::Other;
}

std::filesystem::path MCAppImage::PartPath(const MCFile& file, uint64_t build)
{
    return file.Path.parent_path() / MCFileSystem::FromUtf8(std::format("{}{}{}", HiddenName(file), build, PartSuffix));
}

std::string MCAppImage::LockName(const MCFile& file)
{
    std::string name = HiddenName(file);
    name.pop_back();
    return name + std::string(LockSuffix);
}

std::expected<void, std::string> MCAppImage::ClearParts(const MCFile& file, uint64_t build)
{
    const std::string prefix = HiddenName(file);
    std::vector<std::filesystem::path> others;
    std::error_code error;

    for (std::filesystem::directory_iterator entry(file.Path.parent_path(), error), end; !error && entry != end;
         entry.increment(error))
    {
        const std::string name = MCFileSystem::ToUtf8(entry->path().filename());

        if (!name.starts_with(prefix) || !name.ends_with(PartSuffix) || name.size() < prefix.size() + PartSuffix.size())
        {
            continue;
        }

        const char* const digits = name.data() + prefix.size();
        const char* const last = name.data() + name.size() - PartSuffix.size();
        uint64_t other = 0;
        std::error_code unseen;

        if (const auto [read, failed] = std::from_chars(digits, last, other);
            failed == std::errc() && read == last && other != build &&
            !std::filesystem::is_directory(entry->symlink_status(unseen)))
        {
            others.push_back(entry->path());
        }
    }

    if (error)
    {
        SDL_Log("Updater: old downloads can't be looked for beside the AppImage (%s)", error.message().c_str());
    }

    for (const std::filesystem::path& path : others)
    {
        SDL_Log("Updater: %s, another build's download, goes", MCFileSystem::ToUtf8(path).c_str());
        DeleteFile(path);
    }

    if (const std::filesystem::path part = PartPath(file, build); !Look(part) && !DeleteFile(part))
    {
        return std::unexpected(std::format("{} is in the way", MCFileSystem::ToUtf8(part.filename())));
    }

    return {};
}

void MCAppImage::DropPart(const MCFile& file, uint64_t build)
{
    DeleteFile(PartPath(file, build));
}

std::expected<MCAppImage::MCMark, MCAppImage::MCFailedTry> MCAppImage::Try(MCUpdateDisk& disk, const MCFile& file,
                                                                           const MCNew& wanted, const MCWaits& waits,
                                                                           const std::stop_token& stop)
{
    using MCKind = MCFailedTry::MCKind;
    const std::filesystem::path program = PartPath(file, wanted.Build);
    const std::string name = MCFileSystem::ToUtf8(program);
    const auto untried = [&](std::string_view why)
    {
        SDL_Log("Updater: %s can't be tried (%.*s)", name.c_str(), static_cast<int>(why.size()), why.data());
        return std::unexpected(MCFailedTry{MCKind::Failed, std::format(UntriedFormat, why)});
    };

    if (chmod(program.c_str(), static_cast<mode_t>(file.Mark.Mode) & Permissions) != 0)
    {
        return untried(std::strerror(errno));
    }

    // The file itself, not what was hashed as it arrived: nothing runs whose bytes on the disk weren't checked, nor one
    // changed while they were.
    const std::optional<MCMark> mark = Look(program);
    const auto hash = disk.Hash(program);

    if (!hash)
    {
        return untried(hash.error());
    }

    if (!mark || *hash != wanted.Sha256 || Look(program) != mark)
    {
        return std::unexpected(MCFailedTry{MCKind::Failed, Changed(disk, program, Look)});
    }

    MCPipe pipe;

    if (!pipe.Made())
    {
        return untried(std::strerror(errno));
    }

    const MCWaitedFor waited;
    std::optional<MCTryFolder> temporary;

    if (file.Unpacked)
    {
        temporary.emplace();

        // Where no folder can be made (the disk of temporary files is full), nothing unpacks: the moment's fault.
        if (temporary->Path().empty())
        {
            return untried("no temporary folder can be made");
        }
    }

    const std::string unpacksInto = temporary ? temporary->Path() : std::string();
    pid_t child = 0;

    if (const int failed =
            WhileBusy(waits.Busy, [&] { return Spawn(program, file.Unpacked, unpacksInto, pipe.WriteEnd(), child); });
        failed != 0)
    {
        // Not a program this system can run, or what runs it isn't here; any other reason is this moment's.
        if ((failed != ENOEXEC && failed != ENOENT) || Look(program) != mark)
        {
            return untried(std::strerror(failed));
        }

        SDL_Log("Updater: %s doesn't start (%s)", name.c_str(), std::strerror(failed));
        return std::unexpected(MCFailedTry{});
    }

    pipe.CloseWriteEnd();
    std::string said;
    bool ended = Ended(child);

    for (const auto until = steady_clock::now() + waits.Answer;
         !ended && !stop.stop_requested() && steady_clock::now() < until; ended = Ended(child))
    {
        pipe.ReadInto(said);
        std::this_thread::sleep_for(LookEvery);
    }

    End(child, waits.End);
    const std::optional<int> status = Reap(child);
    pipe.ReadInto(said);

    if (!ended && stop.stop_requested())
    {
        return std::unexpected(MCFailedTry{MCKind::Stopped, {}});
    }

    // Changed as it ran, how it ended says nothing of the file checked.
    if (Look(program) != mark)
    {
        return std::unexpected(MCFailedTry{MCKind::Failed, Changed(disk, program, Look)});
    }

    if (!status)
    {
        return untried("how it ended isn't known");
    }

    if (!ended)
    {
        SDL_Log("Updater: %s didn't say its build in %lld ms: it was ended", name.c_str(),
                static_cast<long long>(waits.Answer.count()));
        return std::unexpected(MCFailedTry{});
    }

    if (!WIFEXITED(*status) || WEXITSTATUS(*status) != 0)
    {
        SDL_Log("Updater: %s failed (%s %d)", name.c_str(), WIFSIGNALED(*status) ? "ended by signal" : "its code",
                WIFSIGNALED(*status) ? WTERMSIG(*status) : WEXITSTATUS(*status));
        return std::unexpected(MCFailedTry{});
    }

    if (const std::string_view line = LastLine(said); line != std::to_string(wanted.Build))
    {
        SDL_Log("Updater: %s says it's \"%.*s\", not build %llu", name.c_str(), static_cast<int>(line.size()),
                line.data(), static_cast<unsigned long long>(wanted.Build));
        return std::unexpected(MCFailedTry{});
    }

    return *mark;
}

std::expected<void, std::string> MCAppImage::PutInPlace(MCUpdateDisk& disk, const MCFile& file, const MCNew& wanted,
                                                        const std::optional<MCMark>& tried, const MCLooks& look)
{
    const MCThere there = There(disk, file, wanted, look);

    if (there == MCThere::Other)
    {
        return std::unexpected(std::string(MovedText));
    }

    const std::filesystem::path part = PartPath(file, wanted.Build);
    const bool isIn = there == MCThere::New;

    // Checked again: a match's mission may have kept it waiting since it was tried.
    if (!isIn && disk.Hash(part) != wanted.Sha256)
    {
        return std::unexpected(Changed(disk, part, look));
    }

    // One in already too: the copy that put it in may have ended, or failed, before its flush.
    if (const std::filesystem::path& next = isIn ? file.Path : part; !disk.FlushFile(next))
    {
        return std::unexpected(std::format("{} can't be flushed", MCFileSystem::ToUtf8(next)));
    }

    if (!isIn)
    {
        // Last, after all that takes time: the file that goes in is the one tried, over the one started from.
        if (!tried || look(part) != tried)
        {
            return std::unexpected(Changed(disk, part, look));
        }

        if (There(disk, file, wanted, look) != MCThere::Started)
        {
            return std::unexpected(std::string(MovedText));
        }

        if (!disk.Rename(part, file.Path))
        {
            return std::unexpected(std::format("{} can't be replaced", MCFileSystem::ToUtf8(file.Path)));
        }
    }

    // Until this, a machine that stops may come back with the old file, whole: the game's files aren't armed for it.
    if (!disk.FlushFolder(file.Path.parent_path()))
    {
        return std::unexpected(std::format("{}'s folder can't be flushed", MCFileSystem::ToUtf8(file.Path)));
    }

    return {};
}

std::string MCAppImage::StartAgain(const std::filesystem::path& program, bool unpacked,
                                   std::span<const std::string> arguments, std::span<const std::string> added,
                                   const MCWaits& waits)
{
    std::vector<std::string> words = {program.string()};

    if (!arguments.empty())
    {
        words.insert(words.end(), arguments.begin() + 1, arguments.end());
    }

    words.insert(words.end(), added.begin(), added.end());
    std::vector<std::string> variables = Variables(unpacked);
    const std::vector<char*> argv = Pointers(words);
    const std::vector<char*> envp = Pointers(variables);
    CloseFilesAsItStarts();

    const int error = WhileBusy(waits.Busy,
                                [&]
                                {
                                    execve(program.c_str(), argv.data(), envp.data());
                                    return errno;
                                });
    std::string failed = std::format("{} doesn't start ({})", MCFileSystem::ToUtf8(program), std::strerror(error));
    SDL_Log("Updater: %s", failed.c_str());
    return failed;
}
