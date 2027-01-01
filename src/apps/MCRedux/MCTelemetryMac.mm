// Built without the precompiled header: Objective-C++, and Foundation and MCCore's Win32 stand-ins can't meet.
#include "MCTelemetryBackend.h"
#include "MCVersion.h"

#import <Foundation/Foundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <SDL3/SDL_log.h>
#include <cxxabi.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <pthread.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace
{
    /// <summary>The Info.plist key naming the server (empty: no reports).</summary>
    NSString* const ServerKey = @"MCReportsURL";
    /// <summary>The black box's file in the user folder.</summary>
    constexpr std::string_view BlackBoxName = "blackbox.bin";
    /// <summary>The calls looked at from an error box, at most: a report keeps 40 frames.</summary>
    constexpr size_t MostStackCalls = 40;
    /// <summary>An address's own bits: the system's libraries sign the ones they return to in those above.</summary>
    constexpr uintptr_t AddressBits = 0x0000'7fff'ffff'ffff;
    /// <summary>The system's crash reports, and the time zones' countries.</summary>
    NSString* const CrashFolder = @"Library/Logs/DiagnosticReports";
    NSString* const CrashExtension = @"ips";
    constexpr const char* ZoneTable = "/usr/share/zoneinfo/zone.tab";
    /// <summary>A request waits this long for the server.</summary>
    constexpr NSTimeInterval RequestSeconds = 20.0;
    /// <summary>Our own user agent: the system's default names the macOS version, which isn't for the server.</summary>
    NSString* const UserAgent = @"MechCommander Redux";
    /// <summary>A reply's bytes kept, at most (the server's are a line).</summary>
    constexpr size_t MaxReplyBytes = 4096;
    constexpr double BytesPerGb = 1024.0 * 1024.0 * 1024.0;

    /// <summary>When the system started (seconds since 1970), or 0.</summary>
    int64_t StartedAt()
    {
        timeval started{};
        size_t size = sizeof(started);
        return sysctlbyname("kern.boottime", &started, &size, nullptr, 0) == 0 ? started.tv_sec : 0;
    }

    std::string Utf8(NSString* text)
    {
        return text != nil ? std::string(text.UTF8String) : std::string();
    }

    /// <summary>A sysctl string ("hw.model"), or empty.</summary>
    std::string SysctlText(const char* name)
    {
        size_t size = 0;

        if (sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size == 0)
        {
            return {};
        }

        std::string text(size, '\0');

        if (sysctlbyname(name, text.data(), &size, nullptr, 0) != 0)
        {
            return {};
        }

        text.resize(std::strlen(text.c_str()));
        return text;
    }

    /// <summary>A sysctl number, or 0.</summary>
    template <typename T> T SysctlNumber(const char* name)
    {
        T value = 0;
        size_t size = sizeof(value);
        return sysctlbyname(name, &value, &size, nullptr, 0) == 0 ? value : 0;
    }

    /// <summary>The graphics chip's cores, as Apple's GPU driver gives them (0 elsewhere).</summary>
    int32_t GpuCores()
    {
        io_iterator_t services = IO_OBJECT_NULL;

        if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("AGXAccelerator"), &services) !=
            KERN_SUCCESS)
        {
            return 0;
        }

        int32_t cores = 0;

        for (io_object_t service = IOIteratorNext(services); service != IO_OBJECT_NULL;
             service = IOIteratorNext(services))
        {
            if (cores == 0)
            {
                if (CFTypeRef value = IORegistryEntryCreateCFProperty(service, CFSTR("gpu-core-count"),
                                                                      kCFAllocatorDefault, 0);
                    value != nullptr)
                {
                    if (CFGetTypeID(value) == CFNumberGetTypeID())
                    {
                        CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt32Type, &cores);
                    }

                    CFRelease(value);
                }
            }

            IOObjectRelease(service);
        }

        IOObjectRelease(services);
        return cores;
    }

    /// <summary>Whether the Mac runs on its battery now.</summary>
    bool OnBattery()
    {
        CFTypeRef info = IOPSCopyPowerSourcesInfo();

        if (info == nullptr)
        {
            return false;
        }

        const CFStringRef source = IOPSGetProvidingPowerSourceType(info);
        const bool battery =
            source != nullptr && CFStringCompare(source, CFSTR(kIOPMBatteryPowerKey), 0) == kCFCompareEqualTo;
        CFRelease(info);
        return battery;
    }

    /// <summary>The country of time zone <paramref name="zone"/> ("Europe/Berlin": DE), from the system's zone.tab.</summary>
    std::string ZoneCountry(std::string_view zone)
    {
        std::ifstream table(ZoneTable);
        std::string line;

        // Each line: the country, the coordinates, the zone, and comments, apart by tabs.
        while (std::getline(table, line))
        {
            if (line.empty() || line.front() == '#')
            {
                continue;
            }

            const size_t first = line.find('\t');
            const size_t second = first == std::string::npos ? first : line.find('\t', first + 1);

            if (second == std::string::npos)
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

    /// <summary>
    /// A frame as the reports have it: the image's name (no path), the offset in it, and its symbol if known.
    /// </summary>
    std::string FrameText(std::string_view image, uint64_t offset, std::string_view symbol, uint64_t symbolOffset)
    {
        std::string text = std::format("{} +0x{:x}", image, offset);

        if (!symbol.empty())
        {
            text += std::format(" {} + {}", symbol, symbolOffset);
        }

        return text;
    }

    /// <summary>The C++ name <paramref name="symbol"/> stands for, or itself when it stands for none.</summary>
    std::string Demangled(const char* symbol)
    {
        int status = 0;
        const std::unique_ptr<char, decltype(&std::free)> name(
            abi::__cxa_demangle(symbol, nullptr, nullptr, &status), &std::free);
        return name != nullptr ? std::string(name.get()) : std::string(symbol);
    }

    /// <summary>Where the function <paramref name="address"/> is in starts; null for one not known.</summary>
    const void* FunctionOf(uintptr_t address)
    {
        Dl_info found{};
        return dladdr(reinterpret_cast<const void*>(address), &found) != 0 ? found.dli_saddr : nullptr;
    }

    /// <summary>The call at <paramref name="call"/>, as the reports have it.</summary>
    std::string CallText(uintptr_t call)
    {
        Dl_info found{};

        if (dladdr(reinterpret_cast<const void*>(call), &found) == 0 || found.dli_fname == nullptr)
        {
            return FrameText("?", 0, {}, 0);
        }

        const std::string_view path = found.dli_fname;
        const bool named = found.dli_sname != nullptr;
        return FrameText(path.substr(path.rfind('/') + 1), call - reinterpret_cast<uintptr_t>(found.dli_fbase),
                         named ? Demangled(found.dli_sname) : std::string(),
                         named ? call - reinterpret_cast<uintptr_t>(found.dli_saddr) : 0);
    }

    /// <summary>A frame of a crash report (<see cref="FrameText"/>).</summary>
    std::string CrashFrame(NSDictionary* frame, NSArray* images)
    {
        NSNumber* imageIndex = [frame[@"imageIndex"] isKindOfClass:NSNumber.class] ? frame[@"imageIndex"] : nil;
        NSNumber* offset = [frame[@"imageOffset"] isKindOfClass:NSNumber.class] ? frame[@"imageOffset"] : nil;
        std::string image = "?";

        if (imageIndex != nil && imageIndex.unsignedIntegerValue < images.count)
        {
            if (NSDictionary* used = images[imageIndex.unsignedIntegerValue];
                [used isKindOfClass:NSDictionary.class] && [used[@"name"] isKindOfClass:NSString.class])
            {
                image = Utf8(used[@"name"]);
            }
        }

        NSString* symbol = [frame[@"symbol"] isKindOfClass:NSString.class] ? frame[@"symbol"] : nil;
        NSNumber* at = [frame[@"symbolLocation"] isKindOfClass:NSNumber.class] ? frame[@"symbolLocation"] : nil;
        return FrameText(image, offset != nil ? offset.unsignedLongLongValue : 0,
                         symbol != nil ? Utf8(symbol) : std::string(), at != nil ? at.unsignedLongLongValue : 0);
    }

    /// <summary>
    /// The crash in the system's report <paramref name="path"/> (an .ips: a line of JSON about it, then the report's
    /// JSON): the exception, and the failing thread's frames. Paths are left out: only images' names are kept.
    /// </summary>
    std::optional<MCTelemetry::MCCrash> ReadCrash(NSString* path)
    {
        NSData* data = [NSData dataWithContentsOfFile:path];
        const char* bytes = static_cast<const char*>(data.bytes);
        const char* newline = bytes != nullptr ? static_cast<const char*>(std::memchr(bytes, '\n', data.length)) : nullptr;

        if (newline == nullptr)
        {
            return std::nullopt;
        }

        const NSUInteger start = static_cast<NSUInteger>(newline - bytes) + 1;
        NSError* error = nil;
        NSDictionary* report =
            [NSJSONSerialization JSONObjectWithData:[data subdataWithRange:NSMakeRange(start, data.length - start)]
                                            options:0
                                              error:&error];

        if (![report isKindOfClass:NSDictionary.class])
        {
            SDL_Log("Reports: can't read the crash report %s (%s)", path.UTF8String,
                    error.localizedDescription.UTF8String);
            return std::nullopt;
        }

        MCTelemetry::MCCrash crash;

        if (NSDictionary* exception = report[@"exception"]; [exception isKindOfClass:NSDictionary.class])
        {
            for (NSString* key in @[ @"type", @"signal", @"subtype" ])
            {
                if (NSString* part = exception[key]; [part isKindOfClass:NSString.class])
                {
                    crash.What += (crash.What.empty() ? "" : " ") + Utf8(part);
                }
            }
        }

        NSArray* threads = report[@"threads"];
        NSArray* images = [report[@"usedImages"] isKindOfClass:NSArray.class] ? report[@"usedImages"] : @[];
        NSNumber* faulting =
            [report[@"faultingThread"] isKindOfClass:NSNumber.class] ? report[@"faultingThread"] : nil;

        if ([threads isKindOfClass:NSArray.class] && faulting != nil && faulting.unsignedIntegerValue < threads.count)
        {
            NSDictionary* thread = threads[faulting.unsignedIntegerValue];
            NSArray* frames = [thread isKindOfClass:NSDictionary.class] ? thread[@"frames"] : nil;

            for (NSDictionary* frame in [frames isKindOfClass:NSArray.class] ? frames : @[])
            {
                if ([frame isKindOfClass:NSDictionary.class])
                {
                    crash.Frames.push_back(CrashFrame(frame, images));
                }
            }
        }

        return crash;
    }

    /// <summary>The newest of the system's reports of this app's crashes written since <paramref name="started"/>, if any.</summary>
    std::optional<MCTelemetry::MCCrash> CrashSince(int64_t started)
    {
        NSString* folder = [NSHomeDirectory() stringByAppendingPathComponent:CrashFolder];
        NSString* prefix = [NSProcessInfo.processInfo.processName stringByAppendingString:@"-"];
        NSString* newest = nil;
        NSDate* newestDate = [NSDate dateWithTimeIntervalSince1970:static_cast<NSTimeInterval>(started)];

        // The newest of this app's reports written since the run started.
        for (NSString* name in [NSFileManager.defaultManager contentsOfDirectoryAtPath:folder error:nil])
        {
            if (![name hasPrefix:prefix] || ![name.pathExtension isEqualToString:CrashExtension])
            {
                continue;
            }

            NSString* path = [folder stringByAppendingPathComponent:name];
            NSDate* modified = [NSFileManager.defaultManager attributesOfItemAtPath:path error:nil].fileModificationDate;

            if (modified != nil && [modified compare:newestDate] != NSOrderedAscending)
            {
                newest = path;
                newestDate = modified;
            }
        }

        return newest != nil ? ReadCrash(newest) : std::nullopt;
    }

    /// <summary>The reports' backend on the Mac.</summary>
    class MCMacBackend final : public MCTelemetry::MCBackend
    {
    public:
        MCMacBackend(NSURL* server, std::filesystem::path userFolder)
            : _Server(server), _UserFolder(std::move(userFolder))
        {
            // No cookies or cache kept: each request stands alone.
            NSURLSessionConfiguration* configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
            configuration.HTTPShouldSetCookies = NO;
            configuration.timeoutIntervalForRequest = RequestSeconds;
            _Session = [NSURLSession sessionWithConfiguration:configuration];
        }

        ~MCMacBackend() override
        {
            [_Session invalidateAndCancel];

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

        MCMacBackend(const MCMacBackend&) = delete;
        MCMacBackend& operator=(const MCMacBackend&) = delete;

        MCTelemetry::MCMachine Machine() override
        {
            MCTelemetry::MCMachine machine;
            machine.Platform = "mac";
            // As shown, "0.2.1 (528)", as Windows' is: version.cmake writes it with the Info.plist's version and build.
            machine.AppVersion = MC_VERSION_SHOWN;
            machine.Model = SysctlText("hw.model");
            machine.Cpu = SysctlText("machdep.cpu.brand_string");
            machine.PerformanceCores = SysctlNumber<int32_t>("hw.perflevel0.physicalcpu");
            machine.EfficiencyCores = SysctlNumber<int32_t>("hw.perflevel1.physicalcpu");

            if (machine.PerformanceCores == 0)
            {
                machine.PerformanceCores = SysctlNumber<int32_t>("hw.physicalcpu");
            }

            machine.GpuCores = GpuCores();
            machine.MemoryGb =
                static_cast<int32_t>(std::lround(static_cast<double>(SysctlNumber<uint64_t>("hw.memsize")) / BytesPerGb));
            machine.System = MCSystemVersion();
            return machine;
        }

        MCTelemetry::MCPower Power() override
        {
            NSProcessInfo* process = NSProcessInfo.processInfo;
            return {.Thermal = static_cast<int32_t>(process.thermalState),
                    .Battery = OnBattery(),
                    .LowPower = process.lowPowerModeEnabled == YES};
        }

        std::vector<std::string> LocalCountries() override
        {
            std::vector<std::string> countries;

            if (NSString* region = [NSLocale.currentLocale objectForKey:NSLocaleCountryCode];
                [region isKindOfClass:NSString.class])
            {
                countries.push_back(Utf8(region));
            }

            if (std::string zone = ZoneCountry(Utf8(NSTimeZone.localTimeZone.name)); !zone.empty())
            {
                countries.push_back(std::move(zone));
            }

            return countries;
        }

        int64_t Now() override
        {
            return std::chrono::duration_cast<std::chrono::seconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                .count();
        }

        std::chrono::nanoseconds Awake() override
        {
            // The uptime clock stops while the Mac sleeps; steady_clock's (CLOCK_MONOTONIC_RAW) runs on.
            return std::chrono::nanoseconds(clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
        }

        MCTelemetry::MCProcessorTimes ProcessorTimes() override
        {
            // 0 when the clock can't be read; a thread that calls this has used some.
            const uint64_t used = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
            return {.Thread = used != 0 ? std::optional(std::chrono::nanoseconds(used)) : std::nullopt,
                    .Computer = std::nullopt};
        }

        void Request(std::string path, std::string body, std::stop_token withdrawn,
                     std::function<void(int32_t status, std::string reply)> done) override
        {
            if (withdrawn.stop_requested())
            {
                done(0, {});
                return;
            }

            NSURL* url = [_Server URLByAppendingPathComponent:@(path.c_str())];
            NSMutableURLRequest* request =
                [NSMutableURLRequest requestWithURL:url
                                        cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                    timeoutInterval:RequestSeconds];
            [request setValue:UserAgent forHTTPHeaderField:@"User-Agent"];

            if (!body.empty())
            {
                request.HTTPMethod = @"POST";
                [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
                request.HTTPBody = [NSData dataWithBytes:body.data() length:body.size()];
            }

            auto reply = std::make_shared<std::function<void(int32_t, std::string)>>(std::move(done));
            // Cancels the task once the request is withdrawn, which answers it with an error.
            auto canceller = std::make_shared<std::optional<std::stop_callback<std::function<void()>>>>();
            NSURLSessionDataTask* task =
                [_Session dataTaskWithRequest:request
                            completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                              // It holds the task, which holds this block.
                              canceller->reset();
                              int32_t status = 0;

                              if (error == nil && [response isKindOfClass:NSHTTPURLResponse.class])
                              {
                                  status = static_cast<int32_t>(static_cast<NSHTTPURLResponse*>(response).statusCode);
                              }

                              std::string text;

                              if (data != nil)
                              {
                                  text.assign(static_cast<const char*>(data.bytes),
                                              std::min<size_t>(data.length, MaxReplyBytes));
                              }

                              (*reply)(status, std::move(text));
                            }];
            canceller->emplace(std::move(withdrawn), [task] { [task cancel]; });
            [task resume];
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
                return {};
            }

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

        std::optional<MCTelemetry::MCCrash> Crash(int64_t started) override { return CrashSince(started); }

        uint32_t Process() override { return static_cast<uint32_t>(getpid()); }

        void LastEnding(const MCTelemetry::MCRunEnd& run, std::function<void(MCTelemetry::MCEnding)> done) override
        {
            // The system's report of a crash can come some seconds after it: looked for a while, off the game's thread.
            // It keeps no word of a run it was told to end, but one it has started since may have ended with it.
            auto reply = std::make_shared<std::function<void(MCTelemetry::MCEnding)>>(std::move(done));
            // A copy of its own: a block keeps a reference as one.
            const MCTelemetry::MCRunEnd ended = run;
            const int looks = ended.Looks(Now());
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
              std::optional<MCTelemetry::MCCrash> crash = CrashSince(ended.Started);

              for (int look = 0; !crash.has_value() && look < looks; look++)
              {
                  std::this_thread::sleep_for(MCTelemetry::RecordLook);
                  crash = CrashSince(ended.Started);
              }

              (*reply)({.Record = std::move(crash), .ComputerEnded = StartedAt() > ended.Alive});
            });
        }

        std::vector<std::string> Stack() override
        {
            std::array<void*, MostStackCalls> returns{};
            const int count = backtrace(returns.data(), static_cast<int>(returns.size()));
            std::vector<std::string> calls;

            for (void* const after : std::span(returns).first(static_cast<size_t>(std::max(count, 0))))
            {
                // The call, not what follows it: one that never returns can be the last of its function.
                calls.push_back(CallText(reinterpret_cast<uintptr_t>(after) - 1));
            }

            return calls;
        }

        void WatchGame() override
        {
            const pthread_t self = pthread_self();
            _Game = pthread_mach_thread_np(self);
            _GameStackTop = reinterpret_cast<uintptr_t>(pthread_get_stackaddr_np(self));
            _GameStackWords = pthread_get_stacksize_np(self) / sizeof(uintptr_t);
            // Only as much of it is ever touched as the game's stack is deep.
            _GameStack = std::make_unique_for_overwrite<uintptr_t[]>(_GameStackWords);
        }

        std::vector<std::string> GameStack() override
        {
            if (_Game == MACH_PORT_NULL)
            {
                return {};
            }

            if (_Game == pthread_mach_thread_np(pthread_self()))
            {
                return Stack();
            }

#if defined(__arm64__)
            arm_thread_state64_t state{};
            mach_msg_type_number_t size = ARM_THREAD_STATE64_COUNT;
            constexpr thread_state_flavor_t flavor = ARM_THREAD_STATE64;
#else
            x86_thread_state64_t state{};
            mach_msg_type_number_t size = x86_THREAD_STATE64_COUNT;
            constexpr thread_state_flavor_t flavor = x86_THREAD_STATE64;
#endif
            uintptr_t bottom = 0;
            size_t words = 0;

            // Nothing between the two may take a lock or the heap: the game may hold them.
            if (thread_suspend(_Game) != KERN_SUCCESS)
            {
                return {};
            }

            if (thread_get_state(_Game, flavor, reinterpret_cast<thread_state_t>(&state), &size) == KERN_SUCCESS)
            {
#if defined(__arm64__)
                bottom = arm_thread_state64_get_sp(state);
#else
                bottom = state.__rsp;
#endif
                words = bottom < _GameStackTop ? (_GameStackTop - bottom) / sizeof(uintptr_t) : 0;
                words = words <= _GameStackWords ? words : 0;
                std::memcpy(_GameStack.get(), reinterpret_cast<const void*>(bottom), words * sizeof(uintptr_t));
            }

            thread_resume(_Game);

            if (words == 0)
            {
                return {};
            }

            // Each function's frame holds its caller's, and after it where it returns to.
#if defined(__arm64__)
            uintptr_t frame = arm_thread_state64_get_fp(state);
            const uintptr_t stoodAt = arm_thread_state64_get_pc(state);
            const uintptr_t link = arm_thread_state64_get_lr(state) & AddressBits;
#else
            uintptr_t frame = state.__rbp;
            const uintptr_t stoodAt = state.__rip;
            const uintptr_t link = 0;
#endif
            std::vector<std::string> calls = {CallText(stoodAt)};

            for (bool isFirst = true; calls.size() < MostStackCalls; isFirst = false)
            {
                const size_t at = frame >= bottom ? (frame - bottom) / sizeof(uintptr_t) : words;

                if (frame % sizeof(uintptr_t) != 0 || at + 1 >= words)
                {
                    break;
                }

                const uintptr_t caller = _GameStack[at + 1] & AddressBits;

                // A function that calls nothing, as a wait in the system, keeps no frame: who called it is in the register,
                // which in any other holds a place in the function itself.
                if (isFirst && link != 0 && link != caller && FunctionOf(link - 1) != FunctionOf(stoodAt))
                {
                    calls.push_back(CallText(link - 1));
                }

                if (caller == 0)
                {
                    break;
                }

                calls.push_back(CallText(caller - 1));
                // Outwards only: a broken one ends the walk.
                frame = _GameStack[at] > frame ? _GameStack[at] : 0;
            }

            return calls;
        }

    private:
        NSURL* _Server;
        NSURLSession* _Session;
        std::filesystem::path _UserFolder;
        int _File = -1;
        void* _Map = MAP_FAILED;
        size_t _MapSize = 0;
        /// <summary>The game's thread (WatchGame), where its stack starts, and a copy's room.</summary>
        mach_port_t _Game = MACH_PORT_NULL;
        uintptr_t _GameStackTop = 0;
        size_t _GameStackWords = 0;
        std::unique_ptr<uintptr_t[]> _GameStack;
    };
}

std::string MCSystemVersion()
{
    const NSOperatingSystemVersion system = NSProcessInfo.processInfo.operatingSystemVersion;
    return std::format("{}.{}", system.majorVersion, system.minorVersion);
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder)
{
    @autoreleasepool
    {
        NSString* server = NSBundle.mainBundle.infoDictionary[ServerKey];

        if (![server isKindOfClass:NSString.class] || server.length == 0)
        {
            return nullptr;
        }

        auto backend = MCMakeTelemetryBackend(userFolder, Utf8(server));

        if (backend == nullptr)
        {
            SDL_Log("Reports: the Info.plist's %s isn't an https address: no reports", ServerKey.UTF8String);
        }

        return backend;
    }
}

std::unique_ptr<MCTelemetry::MCBackend> MCMakeTelemetryBackend(const std::filesystem::path& userFolder,
                                                               std::string_view server)
{
    @autoreleasepool
    {
        NSString* address = [[NSString alloc] initWithBytes:server.data()
                                                     length:server.size()
                                                   encoding:NSUTF8StringEncoding];
        NSURL* url = address != nil ? [NSURL URLWithString:address] : nil;

        if (url == nil || ![url.scheme isEqualToString:@"https"])
        {
            return nullptr;
        }

        return std::make_unique<MCMacBackend>(url, userFolder);
    }
}
