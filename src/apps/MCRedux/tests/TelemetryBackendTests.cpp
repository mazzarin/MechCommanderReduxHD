#include "stdafx.h"
#include "../MCCrashRecord.h"
#include "../MCCrashTrace.h"
#include "../MCTelemetryBackend.h"
#include "MCCommandPipe.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestTlsServer.h"
#include "MCTestTrust.h"
#include "MCTestVariable.h"
#include "MCTestVersion.h"
#include "fakes/MCFakeReports.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSocket.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <mutex>
#include <stop_token>
#include <thread>

#ifdef _WIN32
#include <intrin.h>
#include <process.h>
#endif

#ifdef __linux__
#include <sys/prctl.h>
#include <sys/stat.h>
#endif

// Port-only (the personal build): this platform's real reports backend (MCTelemetryMac.mm, MCTelemetryWin.cpp,
// MCTelemetryLinux.cpp), where TelemetryTests.cpp has a stand-in: what it reads of the computer, the black box it keeps,
// and, on Windows and Linux, the crash record MCCrashTrace writes. With --reports-server <address> (the fork's Windows
// build passes the reports Worker's), what reaches the server too; on Linux, what reaches a server of the test's own.

namespace
{
    constexpr std::string_view TestGroup = "mc_tests_reports";
    /// <summary>An address the backend is made with when the test sends nothing (never contacted).</summary>
    constexpr std::string_view UnusedServer = "https://reports.invalid";
    /// <summary>The option naming a server to send to, and the one a crashing run of this test gets.</summary>
    constexpr std::string_view ServerOption = "reports-server";
    constexpr std::string_view CrashFolderOption = "reports-crash-folder";
#ifdef _WIN32
    constexpr std::string_view ThisPlatform = "windows";
#elif defined(__linux__)
    constexpr std::string_view ThisPlatform = "linux";
#else
    constexpr std::string_view ThisPlatform = "mac";
#endif
    /// <summary>A black box's bytes, and the pattern written into it.</summary>
    constexpr size_t BoxBytes = 4096;
    constexpr uint8_t BoxPatternStep = 7;
    /// <summary>Seconds the backend's clock may differ from the test's.</summary>
    constexpr int64_t ClockSlackSeconds = 5;
    /// <summary>The system's thermal states run 0 (nominal) to 3 (critical).</summary>
    constexpr int32_t MaxThermal = 3;
    constexpr size_t CountryLetters = 2;
    /// <summary>How long a request may take: the backends wait 20 s a step.</summary>
    constexpr std::chrono::seconds AnswerWait{60};
    constexpr int32_t HttpOk = 200;
    constexpr int32_t HttpRefused = 400;
    /// <summary>JSON the server parses but keeps nothing of: not a report of its version.</summary>
    constexpr std::string_view NotAReport = R"({"v":0,"kind":"backend test"})";
    constexpr std::string_view RefusedReply = "Not a report this server reads";

    /// <summary>
    /// An error box's calls, <paramref name="calls"/>, taken here: each a module's name and an offset in it, no folder,
    /// this program's first.
    /// </summary>
    void CheckStack(const std::vector<std::string>& calls)
    {
        constexpr std::string_view OffsetMark = " +0x";
        constexpr std::string_view ThisProgram = "mc_tests";
        REQUIRE(calls.size() > size_t{1});
        CHECK(calls.front().starts_with(ThisProgram));

        for (const std::string& call : calls)
        {
            const MCTest::Scope scope(call);
            const size_t offset = call.find(OffsetMark);
            REQUIRE(offset != std::string::npos);
            CHECK(call.substr(0, offset).find_first_of("/\\") == std::string::npos);
        }
    }

    bool IsCountry(std::string_view code)
    {
        return code.size() == CountryLetters &&
               std::ranges::all_of(code, [](char letter) { return letter >= 'A' && letter <= 'Z'; });
    }

    uint8_t BoxByte(size_t at)
    {
        return static_cast<uint8_t>(at * BoxPatternStep + 1);
    }

    /// <summary>The backend's answer to a request: its status (0: none in time) and reply.</summary>
    std::pair<int32_t, std::string> Ask(MCTelemetry::MCBackend& backend, std::string path, std::string body)
    {
        // Shared: a late answer, after the wait gave up, still has somewhere to go.
        auto answer = std::make_shared<std::promise<std::pair<int32_t, std::string>>>();
        std::future<std::pair<int32_t, std::string>> answered = answer->get_future();
        backend.Request(std::move(path), std::move(body), {},
                        [answer](int32_t status, std::string reply) { answer->set_value({status, std::move(reply)}); });

        if (answered.wait_for(AnswerWait) != std::future_status::ready)
        {
            return {0, "no answer in time"};
        }

        return answered.get();
    }
}

namespace
{
    /// <summary>
    /// Port-only (Redux HD): the processor time a stretch of work takes is said, of this thread, and on Windows (unless it
    /// has over 64 processors) of the whole computer, which has at least this thread's.
    /// </summary>
    void CheckProcessorTimes(MCTelemetry::MCBackend& backend)
    {
        using Clock = std::chrono::steady_clock;
        // Windows counts by its clock's ticks: enough of them.
        constexpr std::chrono::milliseconds Enough{100};
        constexpr std::chrono::seconds Longest{20};
        const MCTelemetry::MCProcessorTimes start = backend.ProcessorTimes();
        REQUIRE(start.Thread.has_value());
        const Clock::time_point began = Clock::now();
        MCTelemetry::MCProcessorTimes used;

        while (used.Thread.value_or(std::chrono::nanoseconds{}) < Enough && Clock::now() - began < Longest)
        {
            used = backend.ProcessorTimes().Since(start);
            REQUIRE(used.Thread.has_value());
        }

        CHECK(*used.Thread >= Enough);
#ifndef _WIN32
        CHECK(!used.Computer.has_value());
#else
        if (used.Computer.has_value())
        {
            CHECK(used.Computer->Busy.count() > 0);
            CHECK(used.Computer->Busy <= used.Computer->Capacity);
        }
#endif
    }
}

TEST_CASE("reports' backend: this computer's model, processor, cores, memory, system, power and countries, and the "
          "black box kept from one run to the next")
{
    const MCScratchFolder folder(TestGroup, "backend");
    {
        const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
        REQUIRE(backend != nullptr);
        const MCTelemetry::MCMachine machine = backend->Machine();
        CHECK(machine.Platform == ThisPlatform);
        CHECK(machine.AppVersion == MCTestVersion::Shown());
        // Windows' is the maker and the model, a space between: one of them at least.
        CHECK(machine.Model.find_first_not_of(' ') != std::string::npos);
        CHECK(!machine.Cpu.empty());
        CHECK(machine.PerformanceCores > 0);
        CHECK(machine.EfficiencyCores >= 0);
        CHECK(machine.GpuCores >= 0);
        CHECK(machine.MemoryGb > 0);
        CHECK(!machine.System.empty());
        CHECK(!machine.System.contains('"'));

        const MCTelemetry::MCPower power = backend->Power();
        CHECK(power.Thermal >= 0);
        CHECK(power.Thermal <= MaxThermal);

        for (const std::string& country : backend->LocalCountries())
        {
            const MCTest::Scope scope(country);
            CHECK(IsCountry(country));
        }

        const int64_t now =
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        CHECK(std::abs(backend->Now() - now) <= ClockSlackSeconds);
        CheckProcessorTimes(*backend);
        // Nothing crashed since this run began.
        CHECK(!backend->Crash(backend->Now()).has_value());
        CheckStack(backend->Stack());

        const std::span<std::byte> box = backend->MapBlackBox(BoxBytes);
        REQUIRE(box.size() == BoxBytes);

        for (size_t at = 0; at < box.size(); ++at)
        {
            box[at] = std::byte{BoxByte(at)};
        }
    }

    // The next run's backend finds what the last left in the box.
    const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    REQUIRE(backend != nullptr);
    const std::span<std::byte> box = backend->MapBlackBox(BoxBytes);
    REQUIRE(box.size() == BoxBytes);
    size_t kept = 0;

    for (size_t at = 0; at < box.size(); ++at)
    {
        kept += box[at] == std::byte{BoxByte(at)} ? 1 : 0;
    }

    CHECK(kept == BoxBytes);
    CHECK(MCMakeTelemetryBackend(folder.Path(), "http://reports.invalid") == nullptr);
}

TEST_CASE("reports' backend: a crash's record is read as what failed and its calls, and not one from before the run")
{
    const MCScratchFolder folder(TestGroup, "record");
    const std::filesystem::path path = folder.Path() / MCCrashRecord::FileName;
    const int64_t now =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    CHECK(!MCCrashRecord::Read(path, now - ClockSlackSeconds).has_value());
    const auto write = [&path](std::string_view text)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << text;
        file.close();
        REQUIRE(file.good());
    };

    write("");
    CHECK(!MCCrashRecord::Read(path, now - ClockSlackSeconds).has_value());
    write("Crash: SIGSEGV at 0x0000000000001000 on thread 1\n\nmc_tests +0x10\nlibc.so.6 +0x20\n");
    const std::optional<MCTelemetry::MCCrash> crash = MCCrashRecord::Read(path, now - ClockSlackSeconds);
    REQUIRE(crash.has_value());
    CHECK_EQ(crash->What, std::string("Crash: SIGSEGV at 0x0000000000001000 on thread 1"));
    CHECK((crash->Frames == std::vector<std::string>{"mc_tests +0x10", "libc.so.6 +0x20"}));
    CHECK(!MCCrashRecord::Read(path, now + ClockSlackSeconds).has_value());

    // As Windows writes it (0.9.5 too): an empty line first, and a call's function where it's known.
    write("\nCrash: exception 0xc0000005 at 0x00007FF612341234 on thread 7 (reading 0x0)\nMCRedux +0x1234 Foo + 0x4\n");
    const std::optional<MCTelemetry::MCCrash> windows = MCCrashRecord::Read(path, now - ClockSlackSeconds);
    REQUIRE(windows.has_value());
    CHECK_EQ(windows->What, std::string("Crash: exception 0xc0000005 at 0x00007FF612341234 on thread 7 (reading 0x0)"));
    CHECK((windows->Frames == std::vector<std::string>{"MCRedux +0x1234 Foo + 0x4"}));
}

TEST_CASE("reports' backend: a crash's record cut short says nothing of the line it was cut in")
{
    const MCScratchFolder folder(TestGroup, "cut");
    const std::filesystem::path path = folder.Path() / MCCrashRecord::FileName;
    const auto readOf = [&path](std::string_view text)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << text;
        file.close();
        REQUIRE(file.good());
        return MCCrashRecord::Read(path, 0);
    };

    const std::optional<MCTelemetry::MCCrash> call = readOf("Crash: SIGSEGV\nmc_tests +0x10\nmc_tests +0x12");
    REQUIRE(call.has_value());
    CHECK((call->Frames == std::vector<std::string>{"mc_tests +0x10"}));
    CHECK(!readOf("Crash: SIGSEGV at 0x00").has_value());
}

namespace
{
    /// <summary>The option saying how the run below ends, and what it prints before its process's number.</summary>
    constexpr std::string_view EndOption = "reports-end";
    constexpr std::string_view ProcessWord = "process ";
    constexpr std::string_view AtOnce = "at once";
    constexpr std::string_view BlackBoxFile = "blackbox.bin";
    /// <summary>How long a heartbeat's first look may take.</summary>
    constexpr std::chrono::seconds HeartbeatWait{2};
    /// <summary>The game standing still, for long enough to count as frozen and be looked at.</summary>
    constexpr std::string_view Stuck = "stuck";
    constexpr std::chrono::seconds StuckFor{8};
#ifdef _WIN32
    /// <summary>winnt.h's FAST_FAIL_FATAL_APP_EXIT.</summary>
    constexpr unsigned int FastFailCode = 7;
#endif

    /// <summary>A run with this platform's backend and its heartbeat, as the game's, that ends without a quit.</summary>
    void EndAs(std::string_view end, const std::filesystem::path& folder)
    {
        MCTelemetry::SetBackend(MCMakeTelemetryBackend(folder, UnusedServer));
        MCTelemetry::StartHeartbeat();
        MCCrashTrace::LetSystemRecord();
        std::this_thread::sleep_for(end == Stuck ? StuckFor : HeartbeatWait);
#ifdef _WIN32
        std::cout << ProcessWord << _getpid() << std::endl;

        if (end == "fast fail")
        {
            __fastfail(FastFailCode);
        }

        if (end == "heap")
        {
            // In the CRT's heap, which is Windows' (new's is mimalloc's): a block of its own, not one of the small ones
            // kept in bulk, the word before it spoiled as an overrun does.
            constexpr size_t bytes = 0x5000;
            void* const block = std::malloc(bytes);
            constexpr uint64_t spoiled = ~uint64_t{0};
            std::memcpy(static_cast<std::byte*>(block) - sizeof(spoiled), &spoiled, sizeof(spoiled));
            std::free(block);
            std::cout << "the heap wasn't found broken" << std::endl;
        }
#endif
        std::_Exit(end == AtOnce ? EXIT_SUCCESS : EXIT_FAILURE);
    }

    /// <summary>The bytes of <paramref name="path"/>, as a stand-in backend's black box.</summary>
    std::shared_ptr<std::vector<std::byte>> BytesOf(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        REQUIRE(file.good());
        const std::string text(std::istreambuf_iterator<char>(file), {});
        const std::span<const std::byte> bytes = std::as_bytes(std::span(text));
        return std::make_shared<std::vector<std::byte>>(bytes.begin(), bytes.end());
    }
}

/// <summary>
/// Port-only (Redux HD): a run that ends with no word at all (told to end, as by the system) leaves this platform's black
/// box saying so, its heartbeat's look in it, and the next start reports it.
/// </summary>
TEST_CASE("reports' backend: a run that ends with no crash recorded is known at the next start by its heartbeat")
{
    if (const auto end = MCTest::Option(EndOption))
    {
        EndAs(*end, MCFileSystem::FromUtf8(MCTest::Option(CrashFolderOption).value_or("")));
        return;
    }

    const MCScratchFolder folder(TestGroup, "end");
    MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(CrashFolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                                  {std::string(EndOption), std::string(AtOnce)}})
        .get();
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    reports.Log->BlackBox = BytesOf(folder.Path() / BlackBoxFile);
    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::Frame(0.0);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(reports.Log->Requests[0].second.contains(R"("what":"No crash record: ended at once")"));
    REQUIRE_EQ(reports.Log->EndingsAsked.size(), size_t{1});
    CHECK(reports.Log->EndingsAsked[0].Process != 0);
    CHECK(reports.Log->EndingsAsked[0].Alive > reports.Log->EndingsAsked[0].Started);
}

/// <summary>
/// Port-only (Redux HD): a run that stood still to its end leaves the calls it was in, taken from its heartbeat's thread:
/// from the system's wait out to this program's.
/// </summary>
TEST_CASE("reports' backend: a frozen run's calls are known at the next start")
{
    if (const auto end = MCTest::Option(EndOption))
    {
        EndAs(*end, MCFileSystem::FromUtf8(MCTest::Option(CrashFolderOption).value_or("")));
        return;
    }

    const MCScratchFolder folder(TestGroup, "stuck");
    MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(CrashFolderOption), MCFileSystem::ToUtf8(folder.Path())},
                                                  {std::string(EndOption), std::string(Stuck)}})
        .get();
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    reports.Log->BlackBox = BytesOf(folder.Path() / BlackBoxFile);
    reports.Restart();
    MCTelemetry::Start();
    MCTelemetry::Frame(0.0);
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    const std::string& sent = reports.Log->Requests[0].second;
    const MCTest::Scope shown(sent);
    // Too short for a start to count as frozen, and its calls said all the same.
    CHECK(sent.contains(R"("what":"No crash record: ended at once")"));
    // The wait first, which is the system's; then this program's calls, out to its start.
    const size_t frames = sent.find(R"("frames":[")");
    REQUIRE(frames != std::string::npos);
    CHECK(!std::string_view(sent).substr(frames + std::string_view(R"("frames":[")").size()).starts_with("mc_tests"));
    size_t ours = 0;

    for (size_t at = sent.find("mc_tests +0x"); at != std::string::npos; at = sent.find("mc_tests +0x", at + 1))
    {
        ours++;
    }

    CHECK(ours >= 3);
}

/// <summary>
/// Port fix (Redux HD): a second copy of the game open at once has its own black box, in memory: it would have taken the
/// first's for a run that ended badly, and written over it.
/// </summary>
TEST_CASE("reports' backend: a second copy open at once leaves the first's black box alone")
{
    const MCScratchFolder folder(TestGroup, "two");
    auto first = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    const auto second = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK_EQ(first->MapBlackBox(BoxBytes).size(), BoxBytes);
    CHECK(second->MapBlackBox(BoxBytes).empty());
    // Closed, it's the next copy's.
    first.reset();
    CHECK_EQ(second->MapBlackBox(BoxBytes).size(), BoxBytes);
}

#ifdef _WIN32
/// <summary>
/// Port-only (Redux HD): what Windows ends without asking the crash handler: a broken heap leaves the record all the same
/// (a vectored handler's), a fast fail Windows' own event, read back by the run's process.
/// </summary>
TEST_CASE("reports' backend: a broken heap leaves a crash record, and a fast fail is read from Windows' event log")
{
    if (const auto end = MCTest::Option(EndOption))
    {
        EndAs(*end, MCFileSystem::FromUtf8(MCTest::Option(CrashFolderOption).value_or("")));
        return;
    }

    // The run ended so, and what it printed.
    const auto endOf = [](std::string_view end, const std::filesystem::path& folder, MCTelemetry::MCRunEnd& run)
    {
        std::string output = MCTest::StartPeer(MCTest::CurrentTestName(),
                                               {{std::string(CrashFolderOption), MCFileSystem::ToUtf8(folder)},
                                                {std::string(EndOption), std::string(end)}})
                                 .get()
                                 .second;
        const size_t at = output.find(ProcessWord);
        REQUIRE(at != std::string::npos);
        run.Process = static_cast<uint32_t>(std::stoul(output.substr(at + ProcessWord.size())));
        return output;
    };

    // Windows' own event of it, which the backend waits for.
    const auto loggedOf = [](MCTelemetry::MCBackend& backend, const MCTelemetry::MCRunEnd& run)
    {
        auto answer = std::make_shared<std::promise<MCTelemetry::MCEnding>>();
        std::future<MCTelemetry::MCEnding> answered = answer->get_future();
        backend.LastEnding(run, [answer](MCTelemetry::MCEnding ending) { answer->set_value(std::move(ending)); });
        return answered.get().Record;
    };
#ifndef _DEBUG
    {
        const MCScratchFolder folder(TestGroup, "heap");
        const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
        MCTelemetry::MCRunEnd run{.Started = backend->Now()};
        const MCTest::Scope printed("the run printed:\n" + endOf("heap", folder.Path(), run));
        run.Alive = backend->Now();

        // One shown to no handler still has Windows' event.
        if (const std::optional<MCTelemetry::MCCrash> crash = backend->Crash(run.Started); crash.has_value())
        {
            CHECK(crash->What.starts_with("Crash: exception 0xc0000374"));
            CHECK(std::ranges::any_of(crash->Frames,
                                      [](const std::string& frame) { return frame.starts_with("mc_tests +0x"); }));
            CHECK(std::ranges::none_of(crash->Frames, [](const std::string& frame) { return frame.contains('\\'); }));
        }
        else
        {
            const std::optional<MCTelemetry::MCCrash> logged = loggedOf(*backend, run);
            REQUIRE(logged.has_value());
            // Windows ends such a run in one of two ways, by chance: as a broken heap, or by a fast fail of its own.
            CHECK((logged->What == "Windows: exception 0xc0000374" || logged->What == "Windows: exception 0xc0000409"));
        }
    }
#endif
    const MCScratchFolder folder(TestGroup, "fastfail");
    const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    MCTelemetry::MCRunEnd run{.Started = backend->Now()};
    endOf("fast fail", folder.Path(), run);
    run.Alive = backend->Now();
    CHECK(!backend->Crash(run.Started).has_value());
    const std::optional<MCTelemetry::MCCrash> logged = loggedOf(*backend, run);

    if (!logged.has_value())
    {
        MCTest::ReportSkip("this Windows recorded no application error");
        return;
    }

    CHECK_EQ(logged->What, std::string("Windows: exception 0xc0000409"));
    REQUIRE_EQ(logged->Frames.size(), size_t{1});
    CHECK(logged->Frames.front().starts_with("mc_tests +0x"));
}

// The Mac's crashes are the system's own reports (~/Library/Logs/DiagnosticReports), which a test's crash would add
// to: there the backend's reading of them is left to a real crash.
TEST_CASE("reports' backend: a crash leaves MCCrashTrace's record in the user folder, which the next start reads")
{
    // The driver's error on the crashing thread, which the black box keeps.
    constexpr std::string_view driverError = "vkQueueSubmit VK_ERROR_DEVICE_LOST";

    if (const auto crashFolder = MCTest::Option(CrashFolderOption))
    {
        // The crashing run: its backend points the crash handler at the user folder, as the game's does.
        MCTelemetry::SetBackend(MCMakeTelemetryBackend(MCFileSystem::FromUtf8(*crashFolder), UnusedServer));
        SDL_SetError("%s", driverError.data());
        std::abort();
    }

    const MCScratchFolder folder(TestGroup, "crash");
    const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    REQUIRE(backend != nullptr);
    const int64_t started = backend->Now();
    wchar_t* program = nullptr;
    REQUIRE(_get_wpgmptr(&program) == 0);
    REQUIRE(program != nullptr);
    // cmd.exe drops the first and last quote of a command that starts with one, so the whole is quoted again.
    const std::wstring command =
        std::format(L"\"\"{}\" --only \"{}\" --{} \"{}\" 2>&1\"", program,
                    MCFileSystem::FromUtf8(MCTest::CurrentTestName()).native(),
                    MCFileSystem::FromUtf8(CrashFolderOption).native(), folder.Path().native());
    MCCommandPipe pipe(_wpopen(command.c_str(), L"r"));
    REQUIRE(pipe != nullptr);
    std::string output;
    std::array<char, BoxBytes> chunk{};

    for (size_t read = 0; (read = std::fread(chunk.data(), 1, chunk.size(), pipe.get())) > 0;)
    {
        output.append(chunk.data(), read);
    }

    const int status = _pclose(pipe.release());
    const MCTest::Scope printed("the crashing run printed:\n" + output);
    CHECK(status != 0);

    const std::optional<MCTelemetry::MCCrash> crash = backend->Crash(started);
    REQUIRE(crash.has_value());
    // abort() is raised as the CRT's failure (MCCrashTrace's 0xE0435254).
    CHECK(crash->What.starts_with("Crash: exception 0xe0435254"));
    CHECK(
        std::ranges::any_of(crash->Frames, [](const std::string& frame) { return frame.starts_with("mc_tests +0x"); }));
    CHECK(std::ranges::none_of(crash->Frames, [](const std::string& frame) { return frame.contains('\\'); }));
    CHECK(!crash->What.contains('\\'));

    // It's near the box's start: this many bytes of it are enough.
    const std::span<std::byte> box = backend->MapBlackBox(BoxBytes);
    REQUIRE(box.size() == BoxBytes);
    CHECK(std::string_view(reinterpret_cast<const char*>(box.data()), box.size()).contains(driverError));
}
#elifdef __linux__
namespace
{
    /// <summary>The option saying how a crashing run of the test crashes: the name of one of <see cref="CrashKinds"/>.</summary>
    constexpr std::string_view CrashKindOption = "reports-crash-kind";
    /// <summary>What the crashing run's reporter leaves in its folder.</summary>
    constexpr std::string_view ReportedName = "reported.txt";
    /// <summary>An address nothing is at.</summary>
    constexpr uintptr_t Nowhere = 0x10;
    /// <summary>A step of <see cref="FillStack"/>'s, and more of them than any stack holds.</summary>
    constexpr size_t StackStepBytes = 4096;
    constexpr int32_t StackSteps = 1 << 24;

    void WriteNowhere()
    {
        volatile uintptr_t at = Nowhere;
        *reinterpret_cast<volatile int32_t*>(at) = 1;
    }

    void ReadNowhere()
    {
        volatile uintptr_t at = Nowhere;
        static_cast<void>(*reinterpret_cast<volatile int32_t*>(at));
    }

    void CallNowhere()
    {
        volatile uintptr_t at = Nowhere;
        reinterpret_cast<void (*)()>(at)();
    }

    [[gnu::noinline]] int32_t FillStack(int32_t left)
    {
        std::array<volatile char, StackStepBytes> room;
        room[0] = static_cast<char>(left);
        return left == 0 ? 0 : FillStack(left - 1) + room[0];
    }

    /// <summary>A way to crash, and what its record says of it.</summary>
    struct MCCrashKind
    {
        std::string_view Name;
        void (*Crash)();
        /// <summary>How the first line starts and ends, and the module the first call is in.</summary>
        std::string_view Starts;
        std::string_view Ends;
        std::string_view FirstModule;
    };

    constexpr std::array CrashKinds = {
        MCCrashKind{"abort", [] { std::abort(); }, "Crash: SIGABRT at 0x", "", "libc.so.6 +0x"},
        MCCrashKind{"write", &WriteNowhere, "Crash: SIGSEGV at 0x", " (writing 0x10)", "mc_tests +0x"},
        MCCrashKind{"read", &ReadNowhere, "Crash: SIGSEGV at 0x", " (reading 0x10)", "mc_tests +0x"},
        MCCrashKind{"call", &CallNowhere, "Crash: SIGSEGV at 0x0000000000000010 on", " (reading 0x10)", "? +0x10"},
        MCCrashKind{"stack", [] { static_cast<void>(FillStack(StackSteps)); }, "Crash: SIGSEGV at 0x",
                    " (stack overflow)", "mc_tests +0x"},
        MCCrashKind{"thread", [] { std::thread(&WriteNowhere).join(); }, "Crash: SIGSEGV at 0x", " (writing 0x10)",
                    "mc_tests +0x"},
    };

    /// <summary>The crashing run: its backend points the crash handler at the user folder, as the game's does.</summary>
    void CrashAs(std::string_view kind, const std::filesystem::path& folder)
    {
        // No core dump of a crash that's meant, nor a system's report of it (which a limit of none doesn't stop).
        REQUIRE(prctl(PR_SET_DUMPABLE, 0) == 0);
        const auto backend = MCMakeTelemetryBackend(folder, UnusedServer);
        MCCrashTrace::SetReporter([folder] { std::ofstream(folder / ReportedName) << "reported"; });
        const auto found = std::ranges::find(CrashKinds, kind, &MCCrashKind::Name);
        REQUIRE(found != CrashKinds.end());
        found->Crash();
        FAIL("it didn't crash");
    }
}

TEST_CASE("reports' backend: a crash leaves MCCrashTrace's record in the user folder, which the next start reads: an "
          "abort, a read, write or call of nothing, a stack run out, on any thread")
{
    if (const auto crashFolder = MCTest::Option(CrashFolderOption))
    {
        CrashAs(MCTest::Option(CrashKindOption).value_or(""), MCFileSystem::FromUtf8(*crashFolder));
        return;
    }

    for (const MCCrashKind& kind : CrashKinds)
    {
        const MCTest::Scope scope(kind.Name);
        const MCScratchFolder folder(TestGroup, "crash");
        const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
        REQUIRE(backend != nullptr);
        const int64_t started = backend->Now();
        const auto [passed, output] =
            MCTest::StartPeer(MCTest::CurrentTestName(),
                              {{std::string(CrashFolderOption), MCFileSystem::ToUtf8(folder.Path())},
                               {std::string(CrashKindOption), std::string(kind.Name)}})
                .get();
        const MCTest::Scope printed("the crashing run printed:\n" + output);
        CHECK(!passed);
        CHECK(std::filesystem::exists(folder.Path() / ReportedName));
        const std::optional<MCTelemetry::MCCrash> crash = backend->Crash(started);
        REQUIRE(crash.has_value());
        CHECK(crash->What.starts_with(kind.Starts));
        CHECK(crash->What.ends_with(kind.Ends));
        // The same is on stderr, for a player who starts the game in a terminal.
        CHECK(output.contains(crash->What));
        REQUIRE(!crash->Frames.empty());
        CHECK(crash->Frames.front().starts_with(kind.FirstModule));
        CHECK(std::ranges::any_of(crash->Frames,
                                  [](const std::string& frame) { return frame.starts_with("mc_tests +0x"); }));
        CHECK(std::ranges::none_of(crash->Frames, [](const std::string& frame) { return frame.contains('/'); }));
    }
}

/// <summary>
/// The black box's file has its room on the disk before it's written: on a full one, a box with holes in it (made as the
/// disk filled, or never written) ended every start of the game as it was first written.
/// </summary>
TEST_CASE("reports' backend: the black box has its room on the disk as it's mapped")
{
    constexpr std::string_view BlackBoxName = "blackbox.bin";
    // What stat counts a file's room in, whatever the disk's own blocks are.
    constexpr size_t StatBlock = 512;
    const MCScratchFolder folder(TestGroup, "room");
    const std::filesystem::path path = folder.Path() / BlackBoxName;
    REQUIRE(std::ofstream(path).good());
    std::filesystem::resize_file(path, BoxBytes);
    const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    REQUIRE(backend != nullptr);
    CHECK_EQ(backend->MapBlackBox(BoxBytes).size(), BoxBytes);
    struct stat status{};
    REQUIRE_EQ(stat(path.c_str(), &status), 0);
    CHECK(static_cast<size_t>(status.st_blocks) * StatBlock >= BoxBytes);
}

/// <summary>
/// The question that must come before anything is sent (Germany's) hangs on the time zone where the region says nothing: a
/// zone TZ gives as a file's whole path was no zone, and the server was asked for the country first.
/// </summary>
TEST_CASE("reports' backend: the time zone's country is known however TZ says the zone")
{
    constexpr std::string_view Zones = "/usr/share/zoneinfo/";
    constexpr std::string_view Berlin = "Europe/Berlin";

    if (!std::filesystem::exists(std::format("{}zone.tab", Zones)))
    {
        MCTest::ReportSkip("this system has no table of the time zones' countries");
        return;
    }

    using MCCountries = std::vector<std::string>;
    const MCScratchFolder folder(TestGroup, "zone");
    const std::filesystem::path link = folder.Path() / "localtime";
    std::filesystem::create_symlink(std::format("{}{}", Zones, Berlin), link);
    const MCVariable region("LC_ALL", "C");
    const auto backend = MCMakeTelemetryBackend(folder.Path(), UnusedServer);
    REQUIRE(backend != nullptr);
    const auto countries = [&backend](const std::optional<std::string>& zone)
    {
        const MCVariable set("TZ", zone);
        return backend->LocalCountries();
    };

    for (const std::string& zone :
         {std::string(Berlin), std::format(":{}", Berlin), std::format("{}{}", Zones, Berlin),
          std::format(":{}{}", Zones, Berlin), std::format(":{}", MCFileSystem::ToUtf8(link))})
    {
        const MCTest::Scope scope(zone);
        CHECK((countries(zone) == MCCountries{"DE"}));
    }

    for (const std::string& zone : {std::string("Nowhere/Nothing"), std::string(":/nowhere"), std::string("CET-1CEST")})
    {
        const MCTest::Scope scope(zone);
        CHECK(countries(zone).empty());
    }

    // Unset, it's the computer's own, which most systems keep as a link.
    if (constexpr const char* Own = "/etc/localtime"; std::filesystem::is_symlink(Own))
    {
        CHECK((countries(std::nullopt) == countries(std::format(":{}", Own))));
    }
}

TEST_CASE("reports' backend: what's asked and reported goes to a server whose certificate is trusted, to no other, and "
          "isn't waited for as the backend goes")
{
    using MCTestTls::MCTlsServer;
    constexpr std::string_view Region = R"({"country":"PL","ask":false})";
    constexpr std::string_view Http = "http/1.1";
    constexpr std::chrono::seconds EndsWithin{5};
    const MCScratchFolder folder(TestGroup, "sent");
    const auto backendFor = [&folder](const MCTlsServer& server)
    { return MCMakeTelemetryBackend(folder.Path(), std::format("https://localhost:{}/", server.Port())); };
    // What a server was asked, and its answer.
    std::mutex lock;
    std::string asked;
    const auto answering = [&](std::string status, std::string_view body)
    {
        return [&lock, &asked, status = std::move(status), body](const std::string& head)
        {
            const std::scoped_lock guard(lock);
            asked = head;
            return std::format("HTTP/1.1 {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}", status, body.size(),
                               body);
        };
    };

    {
        const MCTestTls::MCTrusting trusting(folder, MCTestTls::TestAuthorityPem);

        {
            const MCTlsServer server({.Alpn = std::string(Http), .AnswerTo = answering("200 OK", Region)});
            const auto [status, reply] = Ask(*backendFor(server), "region", {});
            CHECK_EQ(status, HttpOk);
            CHECK_EQ(reply, std::string(Region));
            const std::scoped_lock guard(lock);
            CHECK(asked.starts_with("GET /region HTTP/1.1\r\n"));
        }

        {
            const MCTlsServer server(
                {.Alpn = std::string(Http), .AnswerTo = answering("400 Bad Request", RefusedReply)});
            const auto [status, reply] = Ask(*backendFor(server), "report", std::string(NotAReport));
            CHECK_EQ(status, HttpRefused);
            CHECK_EQ(reply, std::string(RefusedReply));
            const std::scoped_lock guard(lock);
            const MCTest::Scope scope(asked);
            CHECK(asked.starts_with("POST /report HTTP/1.1\r\n"));
            CHECK(asked.contains("\r\nContent-Type: application/json\r\n"));
            CHECK(asked.contains(std::format("\r\nContent-Length: {}\r\n", NotAReport.size())));
        }

        const MCTlsServer silent({.Alpn = std::string(Http), .Speaks = false});
        const auto start = std::chrono::steady_clock::now();
        backendFor(silent)->Request("region", {}, {}, [](int32_t, const std::string&) {});
        CHECK(std::chrono::steady_clock::now() - start < EndsWithin);
    }

    const MCTestTls::MCTrusting trusting(folder, MCTestTls::OtherAuthorityPem);
    const MCTlsServer server({.Alpn = std::string(Http), .AnswerTo = answering("200 OK", Region)});
    const auto [status, reply] = Ask(*backendFor(server), "region", {});
    CHECK_EQ(status, 0);
    CHECK_EQ(reply, std::string());
}
#endif

#ifndef _WIN32
namespace
{
    /// <summary>A server on this computer that takes connections and never says a word.</summary>
    class MCSilentServer
    {
    public:
        MCSilentServer() : _Listener(_Sockets.ListenTcpOn(MCSocket::LoopbackIp, 0))
        {
            REQUIRE(_Listener != MCSocket::InvalidHandle);
        }

        ~MCSilentServer()
        {
            std::ranges::for_each(_Taken, [this](MCSocket::Handle socket) { _Sockets.Close(socket); });
            _Sockets.Close(_Listener);
        }

        MCSilentServer(const MCSilentServer&) = delete;
        MCSilentServer& operator=(const MCSilentServer&) = delete;

        std::string Address() { return std::format("https://127.0.0.1:{}", _Sockets.LocalPort(_Listener)); }

        /// <summary>
        /// The connections made to it so far, as soon as they're <paramref name="count"/>, or after
        /// <paramref name="most"/>.
        /// </summary>
        size_t Connections(size_t count, std::chrono::milliseconds most)
        {
            const auto until = std::chrono::steady_clock::now() + most;

            while (_Taken.size() < count && std::chrono::steady_clock::now() < until)
            {
                std::array<MCSocketTransport::MCWaiting, 1> waiting{MCSocketTransport::MCWaiting{_Listener, false}};
                MCSocketTransport::Wait(waiting, MCTestTls::ServerLoopMs);
                MCSocket::Address from;

                if (const MCSocket::Handle socket = _Sockets.AcceptTcp(_Listener, from);
                    socket != MCSocket::InvalidHandle)
                {
                    _Taken.push_back(socket);
                }
            }

            return _Taken.size();
        }

    private:
        MCSocketTransport _Sockets;
        MCSocket::Handle _Listener;
        std::vector<MCSocket::Handle> _Taken;
    };
}

/// <summary>
/// Port-only (Redux HD): the player turns REPORTS off while the server is slow to answer: the reports on their way end at
/// once, those behind them (Linux sends one at a time) never begin, and the next one goes. Not for Windows, whose requests
/// are timed by the system's own calls: there nothing of a report's body is sent once it's withdrawn (MCTelemetryWin.cpp).
/// </summary>
TEST_CASE("reports' backend: nothing more goes of the requests withdrawn, on their way or waiting for their turn")
{
    constexpr size_t Reports = 3;
    constexpr std::chrono::milliseconds Quiet{500};
    constexpr std::chrono::seconds EndsWithin{5};
    const MCScratchFolder folder(TestGroup, "withdrawn");
    const MCTestTls::MCTrusting trusting(folder, MCTestTls::TestAuthorityPem);
    MCSilentServer server;
    const auto backend = MCMakeTelemetryBackend(folder.Path(), server.Address());
    REQUIRE(backend != nullptr);
    std::vector<std::future<int32_t>> answers;
    const auto report = [&](const std::stop_source& leave)
    {
        auto answer = std::make_shared<std::promise<int32_t>>();
        answers.push_back(answer->get_future());
        backend->Request("report", std::string(NotAReport), leave.get_token(),
                         [answer](int32_t status, const std::string&) { answer->set_value(status); });
    };

    std::stop_source leave;

    for (size_t at = 0; at < Reports; ++at)
    {
        report(leave);
    }

    REQUIRE(server.Connections(1, AnswerWait) > 0);
    const size_t begun = server.Connections(Reports, Quiet);
    leave.request_stop();

    for (std::future<int32_t>& answer : answers)
    {
        REQUIRE(answer.wait_for(EndsWithin) == std::future_status::ready);
        CHECK_EQ(answer.get(), 0);
    }

    CHECK_EQ(server.Connections(begun + 1, Quiet), begun);

    report(std::stop_source());
    CHECK_EQ(server.Connections(begun + 1, AnswerWait), begun + 1);
}
#endif

TEST_CASE("tool: --reports-server <address> checks this platform's requests reach the reports server: the region it "
          "answers, and a report it refuses")
{
    const auto server = MCTest::Option(ServerOption);

    if (!server.has_value())
    {
        return;
    }

    const MCScratchFolder folder(TestGroup, "server");
    const auto backend = MCMakeTelemetryBackend(folder.Path(), *server);
    REQUIRE(backend != nullptr);

    // The region: nothing in the request; the country and whether to ask in the reply.
    const auto [regionStatus, region] = Ask(*backend, "region", {});
    const MCTest::Scope regionScope("the region's reply: " + region);
    CHECK(regionStatus == HttpOk);
    CHECK(region.contains(R"("country":")"));
    CHECK(region.contains(R"("ask":)"));

    // A POST the server parses as JSON (so the body arrived whole) but keeps nothing of.
    const auto [reportStatus, reply] = Ask(*backend, "report", std::string(NotAReport));
    const MCTest::Scope reportScope("the report's reply: " + reply);
    CHECK(reportStatus == HttpRefused);
    CHECK(reply.starts_with(RefusedReply));
}
