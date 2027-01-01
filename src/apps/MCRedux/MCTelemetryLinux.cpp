// From Lukas-tek-no-logic's Linux build, pull request 7. Built without the precompiled header, as the other platforms'
// backends.
#include "MCTelemetryBackend.h"

#include "MCCallsLinux.h"
#include "MCCrashRecord.h"
#include "MCCrashTrace.h"
#include "MCHttpGet.h"
#include "MCVersion.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <future>
#include <mutex>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <vector>

namespace
{
    constexpr std::string_view ServerUrl = MC_REPORTS_URL;
    constexpr std::string_view SecureScheme = "https://";
    /// <summary>The black box's file in the user folder.</summary>
    constexpr std::string_view BlackBoxName = "blackbox.bin";
    constexpr std::string_view ZoneFolder = "zoneinfo/";
    constexpr const char* ZoneTable = "/usr/share/zoneinfo/zone.tab";
    constexpr std::string_view Unknown = "unknown";
    /// <summary>A request waits this long for each step.</summary>
    constexpr std::chrono::seconds RequestStep{20};
    /// <summary>A reply's bytes kept, at most (the server's are a line).</summary>
    constexpr size_t MaxReplyBytes = 4096;
    constexpr double BytesPerGb = 1024.0 * 1024.0 * 1024.0;
    constexpr size_t CountryLetters = 2;
    /// <summary>The calls looked at from an error box, at most: a report keeps 40 frames.</summary>
    constexpr size_t MostStackCalls = 40;
    /// <summary>How long the game's thread has to say what it's in, and between looks.</summary>
    constexpr std::chrono::milliseconds AskWait{500};
    constexpr std::chrono::milliseconds AskLook{1};

    /// <summary>The game's thread asked for its calls, by a signal (<see cref="TakeCalls"/>).</summary>
    enum class MCAsk : uint8_t
    {
        Idle,
        Asked,
        Taking,
        Taken,
    };

    std::atomic<MCAsk> Ask = MCAsk::Idle;
    static_assert(std::atomic<MCAsk>::is_always_lock_free);
    std::array<uintptr_t, MostStackCalls> AskedCalls{};
    size_t AskedCount = 0;

    /// <summary>
    /// In the signal, on the game's thread: its calls, from the one it was in. No heap and no lock: it may hold them.
    /// </summary>
    void TakeCalls(int)
    {
        const int error = errno;
        MCAsk asked = MCAsk::Asked;

        if (Ask.compare_exchange_strong(asked, MCAsk::Taking))
        {
            AskedCount = 0;
            bool reached = false;
            MCCallsLinux::Walk(
                [&reached](uintptr_t call, bool interrupted)
                {
                    // Before the one interrupted are the handler's own.
                    reached = reached || interrupted;

                    if (reached)
                    {
                        AskedCalls[AskedCount++] = call;
                    }

                    return AskedCount < AskedCalls.size();
                });
            Ask.store(MCAsk::Taken);
        }

        errno = error;
    }

    /// <summary>The call at <paramref name="call"/>, as the reports have it.</summary>
    std::string CallText(uintptr_t call)
    {
        const MCCallsLinux::MCPlace place = MCCallsLinux::PlaceOf(call);
        return place.Known ? std::format("{} +0x{:x}", place.Module, place.Offset) : std::string(place.Module);
    }

    /// <summary>The highest processor a kernel is built for.</summary>
    constexpr int32_t MostCpus = 8192;

    std::string Trimmed(std::string_view text)
    {
        constexpr std::string_view Blank = " \t\r\n";
        const size_t first = text.find_first_not_of(Blank);
        return first == std::string_view::npos
                   ? std::string()
                   : std::string(text.substr(first, text.find_last_not_of(Blank) - first + 1));
    }

    /// <summary>A system file's first line, or empty.</summary>
    std::string FirstLine(const std::filesystem::path& path)
    {
        std::ifstream file(path);
        std::string line;
        std::getline(file, line);
        return Trimmed(line);
    }

    /// <summary>
    /// What a file of a "<paramref name="field"/>, then <paramref name="mark"/>, then its value" a line has for it, the
    /// first time; empty when it hasn't.
    /// </summary>
    std::string FieldOf(const char* path, std::string_view field, char mark)
    {
        std::ifstream file(path);

        for (std::string line; std::getline(file, line);)
        {
            if (const size_t at = line.find(mark);
                at != std::string::npos && Trimmed(std::string_view(line).substr(0, at)) == field)
            {
                return Trimmed(std::string_view(line).substr(at + 1));
            }
        }

        return {};
    }

    /// <summary>When the system started (seconds since 1970), or 0.</summary>
    int64_t StartedAt()
    {
        const std::string text = FieldOf("/proc/stat", "btime", ' ');
        int64_t started = 0;
        std::from_chars(text.data(), text.data() + text.size(), started);
        return started;
    }

    /// <summary>The computer's maker and model, as its firmware names them (as Windows' reports have them).</summary>
    std::string Model()
    {
        const std::filesystem::path firmware = "/sys/class/dmi/id";
        const std::string model =
            Trimmed(FirstLine(firmware / "sys_vendor") + " " + FirstLine(firmware / "product_name"));
        return model.empty() ? std::string(Unknown) : model;
    }

    std::string Processor()
    {
        const std::string name = FieldOf("/proc/cpuinfo", "model name", ':');
        return name.empty() ? std::string(Unknown) : name;
    }

    /// <summary>A whole number at the start of <paramref name="text"/>, stepped over; none when none is there.</summary>
    std::optional<int32_t> TakeNumber(std::string_view& text)
    {
        int32_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);

        if (error != std::errc())
        {
            return std::nullopt;
        }

        text.remove_prefix(static_cast<size_t>(end - text.data()));
        return number;
    }

    /// <summary>The processors in a kernel's list ("0-3,8").</summary>
    std::set<int32_t> CpuList(std::string_view list)
    {
        std::set<int32_t> cpus;

        while (const std::optional<int32_t> first = TakeNumber(list))
        {
            int32_t last = *first;

            if (list.starts_with('-'))
            {
                list.remove_prefix(1);
                last = std::min(TakeNumber(list).value_or(last), MostCpus);
            }

            for (int32_t cpu = *first; cpu <= last; cpu++)
            {
                cpus.insert(cpu);
            }

            if (!list.starts_with(','))
            {
                break;
            }

            list.remove_prefix(1);
        }

        return cpus;
    }

    /// <summary>The cores, not their threads: performance and efficiency ones (Intel's hybrids name theirs).</summary>
    std::pair<int32_t, int32_t> Cores()
    {
        const std::set<int32_t> efficient = CpuList(FirstLine("/sys/devices/cpu_atom/cpus"));
        // A core by its first thread.
        std::set<int32_t> performanceCores;
        std::set<int32_t> efficiencyCores;

        for (const int32_t cpu : CpuList(FirstLine("/sys/devices/system/cpu/online")))
        {
            const std::set<int32_t> threads =
                CpuList(FirstLine(std::format("/sys/devices/system/cpu/cpu{}/topology/thread_siblings_list", cpu)));
            (efficient.contains(cpu) ? efficiencyCores : performanceCores)
                .insert(threads.empty() ? cpu : *threads.begin());
        }

        if (performanceCores.empty())
        {
            return {static_cast<int32_t>(std::max(get_nprocs(), 1)), 0};
        }

        return {static_cast<int32_t>(performanceCores.size()), static_cast<int32_t>(efficiencyCores.size())};
    }

    /// <summary>Whether the computer runs on its battery now (a mouse's or a gamepad's own doesn't count).</summary>
    bool OnBattery()
    {
        std::error_code error;

        for (std::filesystem::directory_iterator at("/sys/class/power_supply", error), end; !error && at != end;
             at.increment(error))
        {
            if (FirstLine(at->path() / "type") == "Battery" && FirstLine(at->path() / "scope") != "Device" &&
                FirstLine(at->path() / "status") == "Discharging")
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>
    /// The computer's power now. Its firmware answers, which takes some laptops many milliseconds: never asked on the
    /// game's thread.
    /// </summary>
    MCTelemetry::MCPower ReadPower()
    {
        // Linux says no thermal state of the whole computer: nominal.
        return {.Battery = OnBattery(), .LowPower = FirstLine("/sys/firmware/acpi/platform_profile") == "low-power"};
    }

    /// <summary>The country of the system's region ("pl_PL.UTF-8": PL), as its programs are told it.</summary>
    std::string RegionCountry()
    {
        for (const char* const variable : {"LC_ALL", "LC_MESSAGES", "LANG"})
        {
            if (const char* const named = std::getenv(variable); named != nullptr && *named != '\0')
            {
                const std::string_view region = named;
                const size_t at = region.find('_');
                const std::string_view country =
                    at == std::string_view::npos ? std::string_view() : region.substr(at + 1, CountryLetters);
                const bool letters = country.size() == CountryLetters &&
                                     std::ranges::all_of(country, [](char c) { return c >= 'A' && c <= 'Z'; });
                return letters ? std::string(country) : std::string();
            }
        }

        return {};
    }

    /// <summary>
    /// The time zone ("Europe/Berlin") <paramref name="file"/> is of, by its place in the system's folder of them, its own
    /// or that of what it links to; empty when neither is there.
    /// </summary>
    std::string ZoneOfFile(const std::string& file)
    {
        std::error_code error;

        for (const std::string& path : {file, std::filesystem::read_symlink(file, error).string()})
        {
            if (const size_t at = path.rfind(ZoneFolder); at != std::string::npos)
            {
                return path.substr(at + ZoneFolder.size());
            }
        }

        return {};
    }

    /// <summary>The system's time zone ("Europe/Berlin"), or empty.</summary>
    std::string Zone()
    {
        if (const char* const set = std::getenv("TZ"); set != nullptr && *set != '\0')
        {
            const std::string named = *set == ':' ? set + 1 : set;
            return named.starts_with('/') ? ZoneOfFile(named) : named;
        }

        const std::string zone = ZoneOfFile("/etc/localtime");
        return zone.empty() ? FirstLine("/etc/timezone") : zone;
    }

    /// <summary>The country of time zone <paramref name="zone"/>, from the system's zone.tab.</summary>
    std::string ZoneCountry(std::string_view zone)
    {
        std::ifstream table(ZoneTable);

        // Each line: the country, the coordinates, the zone, and comments, apart by tabs.
        for (std::string line; std::getline(table, line);)
        {
            const size_t first = line.find('\t');
            const size_t second = first == std::string::npos ? first : line.find('\t', first + 1);

            if (line.starts_with('#') || second == std::string::npos)
            {
                continue;
            }

            const size_t third = line.find('\t', second + 1);

            if (std::string_view(line).substr(second + 1, third == std::string::npos ? third : third - second - 1) ==
                zone)
            {
                return line.substr(0, first);
            }
        }

        return {};
    }

    /// <summary>A value of the system's release file, without the quotes a shell takes it in.</summary>
    std::string ReleaseField(std::string_view field)
    {
        std::string value = FieldOf("/etc/os-release", field, '=');
        std::erase_if(value, [](char letter) { return letter == '"' || letter == '\''; });
        return value;
    }

    /// <summary>
    /// Has the disk keep room for <paramref name="file"/>'s first <paramref name="size"/> bytes, what's in them staying: a
    /// write to the mapping of one with none, on a full disk, ends the game (SIGBUS).
    /// </summary>
    /// <returns>0, or why it can't (an errno).</returns>
    int Reserve(int file, size_t size)
    {
        int error = 0;

        do
        {
            error = posix_fallocate(file, 0, static_cast<off_t>(size));
        } while (error == EINTR);

        return error;
    }

    /// <summary>The server's answer to a request: its status, and its reply cut at <see cref="MaxReplyBytes"/>.</summary>
    class MCAnswer final : public MCHttpSource::MCReply
    {
    public:
        bool Status(int status, std::string_view) override
        {
            Code = status;
            return true;
        }

        bool Body(std::span<const char> bytes) override
        {
            const auto kept = bytes.first(std::min(bytes.size(), MaxReplyBytes - Text.size()));
            Text.append(kept.begin(), kept.end());
            return Text.size() < MaxReplyBytes;
        }

        int32_t Code = 0;
        std::string Text;
    };

    /// <summary>The reports' backend on Linux: its requests go one after another, on a thread of their own.</summary>
    class MCLinuxBackend final : public MCTelemetry::MCBackend
    {
    public:
        MCLinuxBackend(std::string server, std::filesystem::path userFolder)
            : _Server(std::move(server)), _UserFolder(std::move(userFolder))
        {
            // A crash's calls go to a record of module names and offsets, which the next start sends.
            MCCrashTrace::SetRecordPath(_UserFolder / MCCrashRecord::FileName);
            // With it, the graphics driver's last error on the thread that crashed: not proof of the cause.
            MCCrashTrace::SetErrorKeeper([] { MCTelemetry::GameCrashed(SDL_GetError()); });
        }

        ~MCLinuxBackend() override
        {
            MCCrashTrace::SetErrorKeeper(nullptr);
            MCCrashTrace::SetRecordPath({});
            _Sender.request_stop();
            _Sender.join();

            if (_Map != MAP_FAILED)
            {
                msync(_Map, _MapSize, MS_ASYNC);
                munmap(_Map, _MapSize);
            }

            if (_File >= 0)
            {
                close(_File);
            }
        }

        MCLinuxBackend(const MCLinuxBackend&) = delete;
        MCLinuxBackend& operator=(const MCLinuxBackend&) = delete;

        MCTelemetry::MCMachine Machine() override
        {
            MCTelemetry::MCMachine machine;
            machine.Platform = "linux";
            machine.AppVersion = MC_VERSION_SHOWN;
            machine.Model = Model();
            machine.Cpu = Processor();
            std::tie(machine.PerformanceCores, machine.EfficiencyCores) = Cores();
            struct sysinfo memory{};

            if (sysinfo(&memory) == 0)
            {
                machine.MemoryGb = static_cast<int32_t>(
                    std::lround(static_cast<double>(memory.totalram) * memory.mem_unit / BytesPerGb));
            }

            machine.System = MCSystemVersion();
            return machine;
        }

        /// <summary>The last reading's (none of it until the first is in), and another begun for the next call.</summary>
        MCTelemetry::MCPower Power() override
        {
            if (_Reading.valid() && _Reading.wait_for(std::chrono::seconds::zero()) == std::future_status::ready)
            {
                _Power = _Reading.get();
            }

            if (!_Reading.valid())
            {
                _Reading = std::async(std::launch::async, ReadPower);
            }

            return _Power;
        }

        std::vector<std::string> LocalCountries() override
        {
            std::vector<std::string> countries = {RegionCountry(), ZoneCountry(Zone())};
            std::erase(countries, std::string());
            return countries;
        }

        int64_t Now() override
        {
            return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        }

        // (Awake is MCBackend's own: Linux's steady_clock, CLOCK_MONOTONIC, stops while the computer sleeps.)

        MCTelemetry::MCProcessorTimes ProcessorTimes() override
        {
            // The whole computer's isn't asked, as on the Mac: /proc/stat, which has it, lists every interrupt too, too
            // much to read at each frame, and /proc/uptime's short figure takes a wait for the disk for work.
            timespec used{};
            return {.Thread =
                        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &used) == 0
                            ? std::optional(std::chrono::seconds(used.tv_sec) + std::chrono::nanoseconds(used.tv_nsec))
                            : std::nullopt,
                    .Computer = std::nullopt};
        }

        void Request(std::string path, std::string body, std::stop_token withdrawn,
                     std::function<void(int32_t status, std::string reply)> done) override
        {
            {
                const std::scoped_lock lock(_Lock);
                _Requests.push_back({std::move(path), std::move(body), std::move(withdrawn), std::move(done)});
            }

            _Asked.notify_one();
        }

        std::span<std::byte> MapBlackBox(size_t size) override
        {
            const std::filesystem::path path = _UserFolder / BlackBoxName;
            _File = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, S_IRUSR | S_IWUSR);
            struct stat status{};

            // Port fix (Redux HD): another copy of the game running has the box: this one's lives in memory, as on Windows.
            // The lock goes with the file, as it closes. A file system that has no locks goes without.
            if (_File >= 0 && flock(_File, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK)
            {
                SDL_Log("Reports: another copy of the game has the black box: this one's lives in memory");
                close(_File);
                _File = -1;
                // The crash record is the first's too.
                MCCrashTrace::SetRecordPath({});
                return {};
            }

            // Another size is another layout: the box starts again (ftruncate zeroes what it adds).
            if (_File < 0 || fstat(_File, &status) != 0 ||
                (static_cast<size_t>(status.st_size) != size && ftruncate(_File, static_cast<off_t>(size)) != 0) ||
                (errno = Reserve(_File, size)) != 0 ||
                (_Map = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, _File, 0)) == MAP_FAILED)
            {
                SDL_Log("Reports: can't map the black box %s (%s): it lives in memory", path.c_str(),
                        std::strerror(errno));

                if (_File >= 0)
                {
                    close(_File);
                    _File = -1;
                }

                return {};
            }

            _MapSize = size;
            return {static_cast<std::byte*>(_Map), size};
        }

        std::optional<MCTelemetry::MCCrash> Crash(int64_t started) override
        {
            return MCCrashRecord::Read(_UserFolder / MCCrashRecord::FileName, started);
        }

        uint32_t Process() override { return static_cast<uint32_t>(getpid()); }

        void LastEnding(const MCTelemetry::MCRunEnd& run, std::function<void(MCTelemetry::MCEnding)> done) override
        {
            // The system keeps no word of a run it was told to end, but one it has started since may have ended with it.
            done({.ComputerEnded = StartedAt() > run.Alive});
        }

        std::vector<std::string> Stack() override
        {
            std::vector<std::string> calls;
            MCCallsLinux::Walk(
                [&calls](uintptr_t call, bool)
                {
                    calls.push_back(CallText(call));
                    return calls.size() < MostStackCalls;
                });
            return calls;
        }

        void WatchGame() override
        {
            _Game = gettid();
            struct sigaction before{};

            // A signal nobody minds, as it's ignored by itself (Go's runtime has it for the same); another's is left alone.
            if (sigaction(SIGURG, nullptr, &before) != 0 ||
                (before.sa_handler != SIG_DFL && before.sa_handler != SIG_IGN))
            {
                return;
            }

            struct sigaction action{};
            action.sa_handler = &TakeCalls;
            action.sa_flags = SA_RESTART | SA_ONSTACK;
            sigemptyset(&action.sa_mask);
            _Asks = sigaction(SIGURG, &action, nullptr) == 0;
        }

        std::vector<std::string> GameStack() override
        {
            if (gettid() == _Game)
            {
                return Stack();
            }

            // An answer that came too late for the last look.
            MCAsk late = MCAsk::Taken;
            Ask.compare_exchange_strong(late, MCAsk::Idle);
            MCAsk idle = MCAsk::Idle;

            if (!_Asks || !Ask.compare_exchange_strong(idle, MCAsk::Asked))
            {
                return {};
            }

            const bool asked = syscall(SYS_tgkill, getpid(), _Game, SIGURG) == 0;

            for (const auto end = std::chrono::steady_clock::now() + AskWait;
                 asked && Ask.load() != MCAsk::Taken && std::chrono::steady_clock::now() < end;)
            {
                std::this_thread::sleep_for(AskLook);
            }

            // One the system itself holds takes no signal: it's told not to, if it hasn't begun.
            if (MCAsk waiting = MCAsk::Asked;
                Ask.compare_exchange_strong(waiting, MCAsk::Idle) || waiting != MCAsk::Taken)
            {
                return {};
            }

            std::vector<std::string> calls;

            for (const uintptr_t call : std::span(AskedCalls).first(AskedCount))
            {
                calls.push_back(CallText(call));
            }

            Ask.store(MCAsk::Idle);
            return calls;
        }

    private:
        /// <summary>The game's thread (WatchGame), and whether the signal that asks it is ours.</summary>
        pid_t _Game = 0;
        bool _Asks = false;

        struct MCRequest
        {
            std::string Path;
            std::string Body;
            std::stop_token Withdrawn;
            std::function<void(int32_t, std::string)> Done;
        };

        void SendAll(const std::stop_token& stop)
        {
            for (;;)
            {
                MCRequest request;

                {
                    std::unique_lock lock(_Lock);

                    if (!_Asked.wait(lock, stop, [this] { return !_Requests.empty(); }) || stop.stop_requested())
                    {
                        return;
                    }

                    request = std::move(_Requests.front());
                    _Requests.pop_front();
                }

                Send(request, stop);
            }
        }

        void Send(const MCRequest& request, const std::stop_token& stop) const
        {
            const std::string url = std::format("{}/{}", _Server, request.Path);
            MCAnswer answer;
            // One for each request: once cancelled it sends no more.
            const std::unique_ptr<MCHttpSource::MCGet> transfer = MCMakeHttpGetWaiting(RequestStep);
            const auto cancel = [&transfer] { transfer->Cancel(); };
            const std::stop_callback withdrawn(request.Withdrawn, cancel);
            const std::stop_callback ending(stop, cancel);
            const auto sent =
                request.Body.empty()
                    ? transfer->Get(url, 0, answer)
                    : transfer->Post(url, {.ContentType = "application/json", .Body = request.Body, .UserAgent = {}},
                                     answer);

            if (stop.stop_requested())
            {
                // The backend goes: no one waits for the answer.
                return;
            }

            if (!sent && !request.Withdrawn.stop_requested())
            {
                SDL_Log("Reports: %s wasn't answered: %s", request.Path.c_str(), sent.error().Reason.c_str());
            }

            request.Done(sent ? answer.Code : 0, std::move(answer.Text));
        }

        /// <summary>The server's address, with no slash after it.</summary>
        std::string _Server;
        std::filesystem::path _UserFolder;
        int _File = -1;
        void* _Map = MAP_FAILED;
        size_t _MapSize = 0;
        MCTelemetry::MCPower _Power;
        std::future<MCTelemetry::MCPower> _Reading;
        std::mutex _Lock;
        std::condition_variable_any _Asked;
        std::deque<MCRequest> _Requests;
        /// <summary>Last: it uses the rest.</summary>
        std::jthread _Sender{[this](const std::stop_token& stop) { SendAll(stop); }};
    };
}

std::string MCSystemVersion()
{
    // The distribution and its number (some have none). The kernel's own release may have a name of the owner's in it.
    const std::string system = Trimmed(ReleaseField("NAME") + " " + ReleaseField("VERSION_ID"));
    return system.empty() ? "Linux" : system;
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder)
{
    if (ServerUrl.empty())
    {
        return nullptr;
    }

    auto backend = MCMakeTelemetryBackend(userFolder, ServerUrl);

    if (backend == nullptr)
    {
        SDL_Log("Reports: the build's MC_REPORTS_URL isn't an https address: no reports");
    }

    return backend;
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder,
                                                               std::string_view server)
{
    if (!server.starts_with(SecureScheme) || server.size() == SecureScheme.size())
    {
        return nullptr;
    }

    while (server.ends_with('/'))
    {
        server.remove_suffix(1);
    }

    return std::make_unique<MCLinuxBackend>(std::string(server), userFolder);
}
