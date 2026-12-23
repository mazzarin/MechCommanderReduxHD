// Built without the precompiled header, as the other platforms' backends.
#include "MCCurl.h"
#include "MCTelemetryBackend.h"
#include "MCVersion.h"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <vector>

// The server: src/linux/CMakeLists.txt names it, empty by default (no reports).
#ifndef MC_REPORTS_URL
#define MC_REPORTS_URL ""
#endif

namespace
{
    constexpr std::string_view ServerUrl = MC_REPORTS_URL;
    constexpr std::string_view SecureScheme = "https://";
    /// <summary>The black box's file in the user folder.</summary>
    constexpr std::string_view BlackBoxName = "blackbox.bin";
    constexpr std::string_view ZoneFolder = "zoneinfo/";
    constexpr const char* ZoneTable = "/usr/share/zoneinfo/zone.tab";
    /// <summary>A request waits this long for each step.</summary>
    constexpr std::chrono::seconds RequestStep{20};
    /// <summary>A reply's bytes kept, at most (the server's are a line).</summary>
    constexpr size_t MaxReplyBytes = 4096;
    constexpr double BytesPerGb = 1024.0 * 1024.0 * 1024.0;
    constexpr size_t CountryLetters = 2;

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

    /// <summary>The computer's maker and model, as its firmware names them.</summary>
    std::string Model()
    {
        const std::filesystem::path firmware = "/sys/class/dmi/id";
        std::string model = Trimmed(FirstLine(firmware / "sys_vendor") + " " + FirstLine(firmware / "product_name"));

        if (model.empty())
        {
            // An Arm board's.
            model = Trimmed(FirstLine("/proc/device-tree/model").c_str());
        }

        return model.empty() ? "unknown" : model;
    }

    std::string Machine()
    {
        utsname names{};
        return uname(&names) == 0 ? names.machine : "unknown";
    }

    std::string Processor()
    {
        std::ifstream info("/proc/cpuinfo");

        for (std::string line; std::getline(info, line);)
        {
            if (line.starts_with("model name"))
            {
                return Trimmed(std::string_view(line).substr(std::min(line.find(':') + 1, line.size())));
            }
        }

        return Machine();
    }

    /// <summary>The processors in a kernel's list ("0-3,8").</summary>
    std::set<int> CpuList(const std::string& list)
    {
        std::set<int> cpus;
        const char* at = list.c_str();

        while (std::isdigit(static_cast<unsigned char>(*at)) != 0)
        {
            char* end = nullptr;
            const long first = std::strtol(at, &end, 10);
            const long last = *end == '-' ? std::strtol(end + 1, &end, 10) : first;

            for (long cpu = first; cpu <= last; cpu++)
            {
                cpus.insert(static_cast<int>(cpu));
            }

            at = *end == ',' ? end + 1 : end;
        }

        return cpus;
    }

    /// <summary>The cores, not their threads: performance and efficiency ones (Intel's hybrids name theirs).</summary>
    std::pair<int32_t, int32_t> Cores()
    {
        const std::set<int> efficient = CpuList(FirstLine("/sys/devices/cpu_atom/cpus"));
        // A core by its first thread.
        std::set<int> performanceCores;
        std::set<int> efficiencyCores;

        for (const int cpu : CpuList(FirstLine("/sys/devices/system/cpu/online")))
        {
            const std::set<int> threads = CpuList(
                FirstLine("/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/topology/thread_siblings_list"));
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

    /// <summary>The system's time zone ("Europe/Berlin"), or empty.</summary>
    std::string Zone()
    {
        if (const char* const named = std::getenv("TZ"); named != nullptr && *named != '\0')
        {
            return *named == ':' ? named + 1 : named;
        }

        std::error_code error;
        const std::string link = std::filesystem::read_symlink("/etc/localtime", error).string();
        const size_t at = link.rfind(ZoneFolder);
        return at == std::string::npos ? FirstLine("/etc/timezone") : link.substr(at + ZoneFolder.size());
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

    size_t TakeReply(char* data, size_t size, size_t count, void* user)
    {
        std::string& reply = *static_cast<std::string*>(user);
        const size_t bytes = size * count;
        reply.append(data, std::min(bytes, MaxReplyBytes - reply.size()));
        return bytes;
    }

    /// <summary>The reports' backend on Linux: its requests go one after another, on a thread of their own.</summary>
    class MCLinuxBackend final : public MCTelemetry::MCBackend
    {
    public:
        MCLinuxBackend(const MCCurl& curl, std::string server, std::filesystem::path userFolder)
            : _Curl(curl)
            , _Server(std::move(server))
            , _UserFolder(std::move(userFolder))
            , _Runner(curl)
            , _Sender([this](const std::stop_token& stop) { SendAll(stop); })
        {
        }

        ~MCLinuxBackend() override
        {
            _Sender.request_stop();
            _Runner.Cancel();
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

        MCTelemetry::MCPower Power() override
        {
            // Linux says no thermal state of the whole computer: nominal.
            return {.Battery = OnBattery(),
                    .LowPower = FirstLine("/sys/firmware/acpi/platform_profile") == "low-power"};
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

        void Request(std::string path, std::string body,
                     std::function<void(int32_t status, std::string reply)> done) override
        {
            {
                const std::scoped_lock lock(_Lock);
                _Requests.push_back({std::move(path), std::move(body), std::move(done)});
            }

            _Asked.notify_one();
        }

        std::span<std::byte> MapBlackBox(size_t size) override
        {
            const std::filesystem::path path = _UserFolder / BlackBoxName;
            _File = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, S_IRUSR | S_IWUSR);
            struct stat status{};

            // Another size is another layout: the box starts again (ftruncate zeroes what it adds).
            if (_File < 0 || fstat(_File, &status) != 0 ||
                (static_cast<size_t>(status.st_size) != size && ftruncate(_File, static_cast<off_t>(size)) != 0) ||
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

        std::optional<MCTelemetry::MCCrash> Crash(int64_t /*started*/) override
        {
            // Distributions keep their crashes each their own way (systemd-coredump, apport, none), so none is read.
            return std::nullopt;
        }

    private:
        struct MCRequest
        {
            std::string Path;
            std::string Body;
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

                Send(request);
            }
        }

        void Send(const MCRequest& request)
        {
            std::string reply;
            long status = 0;

            if (_Runner.Made())
            {
                _Runner.Fresh(_Server + "/" + request.Path);
                CURL* const easy = _Runner.Handle();
                MCCurlHeaders headers(_Curl);

                if (!request.Body.empty())
                {
                    headers.Add("Content-Type: application/json");
                    headers.Add("Expect:");
                    _Curl.EasySetopt(easy, CURLOPT_POST, 1L);
                    _Curl.EasySetopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.Body.size()));
                    _Curl.EasySetopt(easy, CURLOPT_POSTFIELDS, request.Body.data());
                }

                _Curl.EasySetopt(easy, CURLOPT_HTTPHEADER, headers.List());
                _Curl.EasySetopt(easy, CURLOPT_WRITEFUNCTION, &TakeReply);
                _Curl.EasySetopt(easy, CURLOPT_WRITEDATA, &reply);
                const MCCurlRunner::MCEnd end = _Runner.Run(RequestStep);

                if (end.Cancelled)
                {
                    // The backend goes: no one waits for the answer.
                    _Runner.Leave();
                    return;
                }

                if (end.Code == CURLE_OK)
                {
                    _Curl.EasyGetinfo(easy, CURLINFO_RESPONSE_CODE, &status);
                }

                _Runner.Leave();
            }

            request.Done(static_cast<int32_t>(status), std::move(reply));
        }

        const MCCurl& _Curl;
        std::string _Server;
        std::filesystem::path _UserFolder;
        int _File = -1;
        void* _Map = MAP_FAILED;
        size_t _MapSize = 0;
        MCCurlRunner _Runner;
        std::mutex _Lock;
        std::condition_variable_any _Asked;
        std::deque<MCRequest> _Requests;
        /// <summary>Last: it uses the rest.</summary>
        std::jthread _Sender;
    };
}

std::string MCSystemVersion()
{
    // The kernel's: distributions number their releases each their own way, or not at all.
    utsname names{};
    return uname(&names) == 0 ? names.release : "unknown";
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
        SDL_Log("Reports: the build's MC_REPORTS_URL isn't an https address, or there's no libcurl: no reports");
    }

    return backend;
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder,
                                                               std::string_view server)
{
    const MCCurl* const curl = MCCurl::Get();

    if (curl == nullptr || !server.starts_with(SecureScheme) || server.size() == SecureScheme.size())
    {
        return nullptr;
    }

    while (server.ends_with('/'))
    {
        server.remove_suffix(1);
    }

    return std::make_unique<MCLinuxBackend>(*curl, std::string(server), userFolder);
}
