#include "MCTest.h"
#include "../MCCrashTrace.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <source_location>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#ifndef _WIN32
#include <sys/wait.h>

#include "../../MCEditor/MapCommand.h"
#endif

#include "iface/MCKeyBindings.h"
#include "lib/MCFatal.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCCoopCampaign.h"
#include "main/MCMapTrial.h"
#include "main/MCPrefs.h"
#include "MCPort.h"
#include "platform/MCAllocator.h"
#include "platform/MCDrawRecorder.h"
#include "platform/MCFileSystem.h"
#include "platform/MCKeptScreen.h"
#include "platform/MCKeptWorld.h"
#include "platform/MCUtf8Path.h"
#include "sprite/MCHdArt.h"

namespace
{
    /// <summary>Whether a test was skipped, and for want of what: the game's files, or something of this machine's.</summary>
    enum class Skip : uint8_t
    {
        No,
        NoGame,
        Machine,
    };

    struct RunState
    {
        std::vector<std::string> Scopes;
        /// <summary>The open expected-assert scopes, innermost last.</summary>
        std::vector<std::reference_wrapper<MCTest::ExpectAssert>> ExpectedAsserts;
        std::string_view Current;
        /// <summary>Where the running test is declared.</summary>
        std::string_view CurrentFile;
        int CurrentLine = 0;
        /// <summary>The checks passed and failed; atomic, as a test's server's thread checks too.</summary>
        std::atomic<size_t> Passes = 0;
        std::atomic<size_t> Failures = 0;
        /// <summary>The time the running test has (MCTest::TestTime).</summary>
        std::optional<std::chrono::seconds> Life;
        /// <summary>Whether the running test said it can't run here (MCTest::ReportSkip, ReportMissingGame).</summary>
        Skip Skipped = Skip::No;
    };

    RunState& State()
    {
        static RunState state;
        return state;
    }

    /// <summary>
    /// With MC_TEST_DRAW_HELPERS=n in the environment (its isolated tests' too), the software renderer's held draws are
    /// shared with n helpers in every test, however few pixels they write; without, as on the machine it runs on.
    /// </summary>
    void ShareDrawsAsAsked()
    {
        constexpr const char* Switch = "MC_TEST_DRAW_HELPERS";
        const char* const asked = std::getenv(Switch);

        if (asked == nullptr)
        {
            return;
        }

        const std::string_view text(asked);
        size_t helpers = 0;

        if (const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), helpers);
            error != std::errc() || end != text.data() + text.size())
        {
            std::cerr << std::format("{}=\"{}\" isn't a number of helpers\n", Switch, text);
            std::exit(EXIT_FAILURE);
        }

        MCDrawRecorder::ShareAs({.Helpers = helpers, .LeastPixels = 1});
    }

    /// <summary>
    /// The option saying what a test does whose game files are missing, and its one value: it fails, where it's skipped
    /// without (a release's own runs give it, so none of the game's tests goes unrun unseen).
    /// </summary>
    constexpr std::string_view MissingGameOption = "missing-game";
    constexpr std::string_view MissingGameFails = "fail";

    /// <summary>The options given (<c>--name value</c>), by name without the dashes.</summary>
    std::vector<std::pair<std::string, std::string>>& Options()
    {
        static std::vector<std::pair<std::string, std::string>> options;
        return options;
    }

    std::string Lower(std::string_view text)
    {
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lower;
    }

    /// <summary>
    /// The running test skipped for want of <paramref name="what"/>, unless it is already (its helpers ask for what's
    /// missing again); whether it wasn't.
    /// </summary>
    bool SkipFirst(Skip what)
    {
        if (State().Skipped != Skip::No)
        {
            return false;
        }

        State().Skipped = what;
        return true;
    }

    void SaySkipped(std::string_view reason)
    {
        std::cout << "  (skipped: " << reason << ")\n";
    }

    /// <summary>Whether a test runs: no filters, or its name holds any filter, ignoring case.</summary>
    bool Selected(const MCTest::TestCase& test, const std::vector<std::string>& filters)
    {
        if (filters.empty())
        {
            return true;
        }

        const std::string name = Lower(test.Name);
        return std::ranges::any_of(filters,
                                   [&](const std::string& filter) { return name.find(filter) != std::string::npos; });
    }
}

namespace MCTest
{
    std::vector<TestCase>& Registry()
    {
        static std::vector<TestCase> registry;
        return registry;
    }

    Registrar::Registrar(std::string_view name, std::function<void()> body, std::string_view file, int line,
                         bool isolated)
    {
        Registry().push_back({name, std::move(body), file, line, isolated});
    }

    /// <summary>What <see cref="AtEnd"/> registered, in its order.</summary>
    std::vector<std::function<void()>>& EndRuns()
    {
        static std::vector<std::function<void()>> runs;
        return runs;
    }

    void AtEnd(std::function<void()> run)
    {
        EndRuns().push_back(std::move(run));
    }

    Scope::Scope(std::string_view text)
    {
        State().Scopes.emplace_back(text);
    }

    Scope::~Scope()
    {
        State().Scopes.pop_back();
    }

    void ReportFailure(std::string_view file, int line, std::string_view message)
    {
        RunState& state = State();
        ++state.Failures;
        std::cout << "  " << file << "(" << line << "): " << message << "\n";

        for (const std::string& scope : state.Scopes)
        {
            std::cout << "    in " << scope << "\n";
        }
    }

    void ReportPass()
    {
        ++State().Passes;
    }

    void ReportSkip(std::string_view reason)
    {
        if (SkipFirst(Skip::Machine))
        {
            SaySkipped(reason);
        }
    }

    void ReportMissingGame(std::string_view reason)
    {
        if (!SkipFirst(Skip::NoGame))
        {
            return;
        }

        if (Option(MissingGameOption).has_value())
        {
            const RunState& state = State();
            ReportFailure(state.CurrentFile, state.CurrentLine,
                          std::format("the game's files are missing: {}", reason));
        }
        else
        {
            SaySkipped(reason);
        }
    }

    ExpectAssert::ExpectAssert(std::string_view text, int32_t count, const std::source_location& where)
        : _Text(Lower(text)), _Count(count), _Where(where)
    {
        State().ExpectedAsserts.emplace_back(*this);
    }

    ExpectAssert::~ExpectAssert()
    {
        std::vector<std::reference_wrapper<ExpectAssert>>& open = State().ExpectedAsserts;
        std::erase_if(open, [this](const ExpectAssert& expected) { return &expected == this; });

        if (_Count == AnyCount || _Seen == _Count)
        {
            ReportPass();
        }
        else
        {
            ReportFailure(_Where.file_name(), static_cast<int>(_Where.line()),
                          std::format("expected {} assert(s) holding \"{}\", saw {}", _Count, _Text, _Seen));
        }
    }

    void ReportAssert(std::string_view report, std::string_view file, int line)
    {
        const std::string lower = Lower(report);
        std::vector<std::reference_wrapper<ExpectAssert>>& open = State().ExpectedAsserts;

        for (auto expected = open.rbegin(); expected != open.rend(); ++expected)
        {
            if (lower.find(expected->get()._Text) != std::string::npos)
            {
                expected->get()._Seen++;
                return;
            }
        }

        ReportFailure(file, line, std::format("Assert failed: {}", report));
    }
}

std::optional<std::string_view> MCTest::Option(std::string_view name)
{
    for (const auto& [key, value] : Options())
    {
        if (key == name)
        {
            return value;
        }
    }

    return std::nullopt;
}

std::string_view MCTest::CurrentTestName()
{
    return State().Current;
}

std::optional<std::chrono::seconds> MCTest::TestTime()
{
    return State().Life;
}

namespace
{
    /// <summary>The runner's own option (not passed on to isolated tests' processes): how many isolated tests run at
    /// once.</summary>
    constexpr std::string_view JobsOption = "--jobs";
    /// <summary>The runner's own option: the temporary folder this process runs in (a worker's).</summary>
    constexpr std::string_view TempFolderOption = "--temp-folder";
    /// <summary>The runner's own option: this process runs only the selected tests that share a process (the ones
    /// run beside the isolated tests' workers).</summary>
    constexpr std::string_view InProcessOption = "--in-process";
    /// <summary>The runner's own option: the seconds a test has, after which its process ends as failed, naming it (a
    /// tool has as long as it needs: LifeOf). A run gives it to the processes it starts.</summary>
    constexpr std::string_view EndAfterOption = "--end-after";
    /// <summary>
    /// The runner's own option: what starts this run's last line, by which the run that started it knows the line from
    /// that of another process it printed (<see cref="NewEndMark"/>); without, nothing.
    /// </summary>
    constexpr std::string_view EndMarkOption = "--end-mark";
    /// <summary>
    /// The runner's own option: a file the run adds the tests it skipped to, by name and by why, as Markdown: a GitHub
    /// run's summary (GITHUB_STEP_SUMMARY), so tests that no longer run there show.
    /// </summary>
    constexpr std::string_view SkipsToOption = "--skips-to";
    /// <summary>The most a peer's process runs: past every wait of its test together, on a loaded machine.</summary>
    constexpr std::chrono::seconds PeerLife{600};
    /// <summary>
    /// The seconds a test has when <see cref="EndAfterOption"/> doesn't say: past a peer's (<see cref="PeerLife"/>), whose
    /// own end its test then reports, and five times the slowest's on the Mac beside eleven others (171 s, 22 Dec). Without
    /// it, a test that never ended held its run and the machine (76 minutes once), and nothing said which it was. A test
    /// started by hand with <c>--only</c> has none: a sweep or a debugger takes as long as it takes.
    /// </summary>
    constexpr std::chrono::seconds TestLife{900};
    /// <summary>The most a process out of time waits to say so: what hangs may hold its output too.</summary>
    constexpr std::chrono::seconds LastWordsTime{2};
    /// <summary>What a process out of time exits with (as the command timeout does), and no other end of one.</summary>
    constexpr int OutOfTimeStatus = 124;
    /// <summary>
    /// How much longer than a test's time a run waits for a word of the process it runs in. That one ends itself, naming
    /// it; this is for one that can't, or that left a process of its own holding its output.
    /// </summary>
    constexpr std::chrono::seconds RunsPatience{10};
    /// <summary>What starts a tool's name: a test that does nothing without its option, and hours of work with it.</summary>
    constexpr std::string_view ToolPrefix = "tool: ";
    /// <summary>
    /// Port-only: the option naming the game's folder, kept as a full path: given relative (--game TestInstall), the
    /// game's own files went unread in a3-2's test (NEW CAMPAIGN refused, then "Error reading
    /// 'data\art\logart\lsrupm05.tga'"), and every process the run starts takes it as given.
    /// </summary>
    constexpr std::string_view GameOption = "game";

    /// <summary>
    /// The value an option <paramref name="name"/> keeps: the game's folder (GameOption) as a full path, the rest as
    /// given.
    /// </summary>
    std::string OptionValue(std::string_view name, std::string_view value)
    {
        if (name != GameOption)
        {
            return std::string(value);
        }

        std::error_code error;
        const std::filesystem::path full = std::filesystem::absolute(MCFileSystem::FromUtf8(value), error);

        if (error)
        {
            std::cerr << "--" << name << " " << value << " kept as given, not made a full path: " << error.message()
                      << "\n";
            return std::string(value);
        }

        return MCFileSystem::ToUtf8(full.lexically_normal());
    }

    /// <summary>What starts the line a test's start prints, before its name.</summary>
    constexpr std::string_view RunMark = "[ RUN  ] ";
    /// <summary>What starts the line a test's end prints, by whether it passed, failed or was skipped (for want of the
    /// game's files, or by the machine), and what ends it after its time.</summary>
    constexpr std::string_view PassedMark = "[   OK ] ";
    constexpr std::string_view FailedMark = "[ FAIL ] ";
    constexpr std::string_view SkippedMark = "[ SKIP ] ";
    constexpr std::string_view NoGameMark = "[ SKIP: no game ] ";
    constexpr std::string_view MsWords = " ms)";
    /// <summary>What starts each line the run's summary names a failure on.</summary>
    constexpr std::string_view FailedLine = "  FAILED: ";
    /// <summary>What starts each line the run's summary names a skipped test on.</summary>
    constexpr std::string_view SkippedLine = "  SKIPPED: ";
    /// <summary>What starts the line naming a process's tests, before its output.</summary>
    constexpr std::string_view ProcMark = "[ PROC ] ";

    /// <summary>The temporary folder of each worker running isolated tests at once, under the run's own: a worker's
    /// tests keep their user folder (mc_tests_user) and scratch files apart from the other workers'.</summary>
    constexpr std::string_view WorkerFolderPrefix = "mc_tests_worker_";

    /// <summary>A folder argument quoted: a trailing backslash would escape the closing quote, so it is doubled.</summary>
    std::string Quoted(std::string_view value)
    {
        const size_t trailing = value.size() - (value.find_last_not_of('\\') + 1);
        return std::format("\"{}{}\"", value, std::string(trailing, '\\'));
    }

    /// <summary>Options as the runner keeps them (<c>--name value</c>), by name without the dashes.</summary>
    using OptionList = std::vector<std::pair<std::string, std::string>>;

    /// <summary>
    /// The command (UTF-8) running this program again, its output and errors together: with
    /// <paramref name="selection"/> (the runner's arguments choosing its tests), the run's options and
    /// <paramref name="options"/> (in place of the run's of the same name), in <paramref name="tempFolder"/> when given,
    /// each test ended after <paramref name="life"/> when given, its last line started with <paramref name="mark"/> when
    /// given.
    /// </summary>
    std::string ChildCommand(std::string_view program, std::string_view selection, const OptionList& options,
                             const std::optional<std::filesystem::path>& tempFolder,
                             std::optional<std::chrono::seconds> life,
                             std::optional<std::string_view> mark = std::nullopt)
    {
        std::string command = std::format("\"{}\" {}", program, selection);

        for (const auto& [key, value] : Options())
        {
            if (!std::ranges::contains(options, key, &OptionList::value_type::first))
            {
                command += std::format(" --{} {}", key, Quoted(value));
            }
        }

        for (const auto& [key, value] : options)
        {
            command += std::format(" --{} {}", key, Quoted(value));
        }

        if (tempFolder.has_value())
        {
            command += std::format(" {} {}", TempFolderOption, Quoted(MCFileSystem::ToUtf8(*tempFolder)));
        }

        if (life.has_value())
        {
            command += std::format(" {} {}", EndAfterOption, life->count());
        }

        if (mark.has_value())
        {
            command += std::format(" {} {}", EndMarkOption, *mark);
        }

#ifdef _WIN32
        // cmd.exe drops the first and last quote of a command that starts with one.
        command = "\"" + command + "\"";
#endif
        return command + " 2>&1";
    }

    /// <summary>A mark (<see cref="EndMarkOption"/>) no other process running has: this one's id and a number.</summary>
    std::string NewEndMark()
    {
        static std::atomic<int32_t> given = 0;
        return std::format("run-{}.{}:", MCPort::ProcessId(), given++);
    }

    /// <summary>The runner's arguments choosing the one test named.</summary>
    std::string OnlyTest(std::string_view name)
    {
        return std::format("--only \"{}\"", name);
    }

    /// <summary>The time the test <paramref name="name"/> has where each has <paramref name="life"/>: a tool, all it
    /// needs.</summary>
    std::optional<std::chrono::seconds> LifeOf(std::string_view name, std::optional<std::chrono::seconds> life)
    {
        return name.starts_with(ToolPrefix) ? std::nullopt : life;
    }

    /// <summary>
    /// The command (UTF-8) running an isolated test in a process of its own, for <paramref name="life"/> at most:
    /// <see cref="ChildCommand"/> with <c>--only</c> and the test's name.
    /// </summary>
    std::string IsolatedCommand(std::string_view program, const MCTest::TestCase& test,
                                const std::optional<std::filesystem::path>& tempFolder,
                                std::optional<std::chrono::seconds> life, std::string_view mark)
    {
        return ChildCommand(program, OnlyTest(test.Name), {}, tempFolder, LifeOf(test.Name, life), mark);
    }

    /// <summary>
    /// The command (UTF-8) running the selected tests that share a process in a process of their own, in the run's
    /// temporary folder, each for <paramref name="life"/> at most: <see cref="ChildCommand"/> with <c>--in-process</c>
    /// and the run's name filters.
    /// </summary>
    std::string InProcessCommand(std::string_view program, std::span<const std::string> filters,
                                 std::optional<std::chrono::seconds> life, std::string_view mark)
    {
        std::string selection(InProcessOption);

        for (const std::string& filter : filters)
        {
            selection += " " + Quoted(filter);
        }

        return ChildCommand(program, selection, {}, std::nullopt, life, mark);
    }

    /// <summary>
    /// The names of the tests a run's output ends with <paramref name="mark"/> (<see cref="PassedMark"/>,
    /// <see cref="SkippedMark"/>, <see cref="NoGameMark"/>): its lines "[   OK ] name (n ms)".
    /// </summary>
    std::unordered_set<std::string> MarkedNames(std::string_view output, std::string_view mark)
    {
        std::unordered_set<std::string> names;

        for (size_t start = 0; start < output.size();)
        {
            const size_t end = std::min(output.find('\n', start), output.size());
            std::string_view line = output.substr(start, end - start);
            start = end + 1;

            if (line.ends_with('\r'))
            {
                line.remove_suffix(1);
            }

            const size_t time = line.rfind(" (");

            if (line.starts_with(mark) && line.ends_with(MsWords) && time != std::string_view::npos &&
                time >= mark.size())
            {
                names.emplace(line.substr(mark.size(), time - mark.size()));
            }
        }

        return names;
    }

    /// <summary>The tests a run's output says were skipped, by name, each with why.</summary>
    std::unordered_map<std::string, Skip> SkippedNames(std::string_view output)
    {
        std::unordered_map<std::string, Skip> skipped;

        for (const auto& [mark, why] : {std::pair{SkippedMark, Skip::Machine}, std::pair{NoGameMark, Skip::NoGame}})
        {
            for (const std::string& name : MarkedNames(output, mark))
            {
                skipped.emplace(name, why);
            }
        }

        return skipped;
    }

    /// <summary>Whether a command's output is printed as it comes, as well as kept.</summary>
    enum class Echo : uint8_t
    {
        No,
        Yes,
    };

    /// <summary>
    /// Runs <paramref name="command"/> (UTF-8), keeping what it prints, and printing it as it comes when
    /// <paramref name="echo"/> says; <paramref name="heard"/> is called with all of it so far as it starts, at the end of
    /// each of its lines and at its own.
    /// </summary>
    /// <returns>Whether it exited 0, and its output (or why it couldn't start).</returns>
    std::pair<bool, std::string> RunCaptured(const std::string& command, Echo echo,
                                             const std::function<void(std::string_view output)>& heard)
    {
        std::cout << std::flush;
        FILE* pipe = nullptr;

        {
            // One start at a time: a process started while another's pipe is being made takes that pipe's end too, and as
            // long as it ran the other's end wasn't heard: a test of 4 s waited for one of 17 (23 Dec), and one that
            // waits past its time ends the run.
            static std::mutex starting;
            const std::scoped_lock guard(starting);
#ifdef _WIN32
            // The wide call keeps every character of the UTF-8 command; popen would read it in the ANSI code page.
            pipe = _wpopen(MCFileSystem::FromUtf8(command).c_str(), L"r");
#else
            pipe = popen(command.c_str(), "r");
#endif
        }

        if (pipe == nullptr)
        {
            return {false, std::format("  can't start {}: {}\n", command,
                                       std::error_code(errno, std::generic_category()).message())};
        }

        std::string output;
        // How much of the output is heard, and printed.
        size_t passedOn = 0;
        const auto passOn = [&]
        {
            heard(output);

            if (echo == Echo::Yes)
            {
                std::cout << std::string_view(output).substr(passedOn) << std::flush;
            }

            passedOn = output.size();
        };

        passOn();

        // A letter at a time: a read of many waits until it has them all or the process ends, and a run's clock on the
        // process missed the tests it went on to meanwhile.
        for (int letter = 0; (letter = std::getc(pipe)) != EOF;)
        {
            output.push_back(static_cast<char>(letter));

            if (letter == '\n')
            {
                passOn();
            }
        }

        passOn();

#ifdef _WIN32
        const int status = _pclose(pipe);
#else
        const int ended = pclose(pipe);
        const int status = WIFEXITED(ended) ? WEXITSTATUS(ended) : ended;
#endif

        // It may not have got to say so itself (LastWordsTime).
        if (status == OutOfTimeStatus)
        {
            output += "  (its process was ended by its own clock)\n";
            passOn();
        }

        return {status == 0, std::move(output)};
    }

    /// <summary>The words between the numbers of the summary a run prints last (main's), read back from an isolated
    /// test's output.</summary>
    constexpr std::string_view TestsPassedWords = " tests passed, ";
    constexpr std::string_view ChecksPassedWords = " checks passed, ";
    constexpr std::string_view FailedWords = " failed (";

    /// <summary>An isolated test's run: whether it passed or was skipped, and its checks passed and failed.</summary>
    struct IsolatedRun
    {
        /// <summary>It failed nothing: passed, or skipped when <see cref="Skipped"/> says.</summary>
        bool Passed = false;
        Skip Skipped = Skip::No;
        size_t Passes = 0;
        size_t Failures = 0;
    };

    /// <summary>
    /// An isolated test's run, from whether its process exited 0 and its output: the checks its summary counts (the line
    /// <paramref name="mark"/> starts: a game's host prints its guest's too). One without a summary didn't get to its end,
    /// so failed, whatever its process exited with. One that failed counts a check failed at least.
    /// </summary>
    IsolatedRun RunOf(bool passed, std::string_view output, std::string_view mark)
    {
        IsolatedRun run;
        const size_t own = output.rfind(mark);
        std::string_view rest =
            own == std::string_view::npos ? std::string_view() : output.substr(own, output.find('\n', own) - own);
        rest.remove_prefix(std::min(rest.find(TestsPassedWords), rest.size()));
        // The number after `words` in what's left, if they come next, leaving what follows it.
        const auto numberAfter = [&](std::string_view words, size_t& number)
        {
            if (!rest.starts_with(words))
            {
                return false;
            }

            rest.remove_prefix(words.size());
            const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), number);
            rest.remove_prefix(static_cast<size_t>(end - rest.data()));
            return error == std::errc();
        };

        size_t passes = 0;
        size_t failures = 0;

        if (numberAfter(TestsPassedWords, passes) && numberAfter(ChecksPassedWords, failures) &&
            rest.starts_with(FailedWords))
        {
            run.Passed = passed;
            run.Passes = passes;
            run.Failures = failures;
        }

        run.Failures = run.Passed ? run.Failures : std::max<size_t>(run.Failures, 1);
        return run;
    }

    /// <summary>The isolated test <paramref name="test"/>'s run: <see cref="RunOf"/>, and whether it was skipped.</summary>
    IsolatedRun IsolatedRunOf(const MCTest::TestCase& test, bool passed, std::string_view output, std::string_view mark)
    {
        IsolatedRun run = RunOf(passed, output, mark);
        const std::unordered_map<std::string, Skip> skipped = SkippedNames(output);

        if (const auto found = skipped.find(std::string(test.Name)); run.Passed && found != skipped.end())
        {
            run.Skipped = found->second;
        }

        return run;
    }

    /// <summary>A test a run skipped, and for want of what.</summary>
    using SkippedTest = std::pair<std::reference_wrapper<const MCTest::TestCase>, Skip>;

    /// <summary>How many of <paramref name="skipped"/> were for want of the game's files, and how many by the machine.</summary>
    std::string SkipCounts(std::span<const SkippedTest> skipped)
    {
        const auto noGame = static_cast<size_t>(std::ranges::count(skipped, Skip::NoGame, &SkippedTest::second));
        return std::format("{} without the game's files, {} this machine can't run", noGame, skipped.size() - noGame);
    }

    /// <summary>
    /// Adds a run's skipped tests to <paramref name="file"/> as Markdown (<see cref="SkipsToOption"/>): how many of its
    /// <paramref name="selected"/> tests, by why, then each kind's names, folded away.
    /// </summary>
    /// <returns>Whether they were written.</returns>
    bool WriteSkips(const std::filesystem::path& file, std::span<const SkippedTest> skipped, size_t selected)
    {
        std::ofstream to(file, std::ios::app);
        to << std::format("### {} of {} tests skipped\n\n{}\n\n", skipped.size(), selected, SkipCounts(skipped));

        for (const auto& [why, title] :
             {std::pair{Skip::Machine, "This machine can't run"}, std::pair{Skip::NoGame, "Without the game's files"}})
        {
            if (!std::ranges::contains(skipped, why, &SkippedTest::second))
            {
                continue;
            }

            to << std::format("<details><summary>{}</summary>\n\n```\n", title);

            for (const auto& [test, kind] : skipped)
            {
                if (kind == why)
                {
                    to << test.get().Name << "\n";
                }
            }

            to << "```\n</details>\n\n";
        }

        to.close();
        return !to.fail();
    }

    /// <summary>
    /// The clock of what this process is at (a test, or what comes before the first and after the last): once that has
    /// had its time, the process ends as failed, naming it. Its thread keeps it, so it still runs while the program's
    /// statics go.
    /// </summary>
    class RunClock : public std::enable_shared_from_this<RunClock>
    {
    public:
        /// <summary>
        /// Starts the clock again, for <paramref name="what"/>, which has <paramref name="life"/> (none: as long as it
        /// takes).
        /// </summary>
        void Start(std::string_view what, std::optional<std::chrono::seconds> life)
        {
            {
                const std::scoped_lock guard(_Lock);

                // What came before had its time all the same, where the clock's thread is late to say so (a busy machine).
                if (Up())
                {
                    End();
                }

                _What = what;
                _Life = life;
                _Started = std::chrono::steady_clock::now();
            }

            _Changed.notify_one();

            if (life.has_value() && !std::exchange(_Watched, true))
            {
                std::thread([clock = shared_from_this()] { clock->Watch(); }).detach();
            }
        }

        /// <summary>The time what the process is at has left, a second at least; none when it has as long as it takes.</summary>
        std::optional<std::chrono::seconds> Left()
        {
            constexpr std::chrono::seconds Least{1};
            const std::scoped_lock guard(_Lock);

            if (!_Life.has_value())
            {
                return std::nullopt;
            }

            return std::max(
                std::chrono::duration_cast<std::chrono::seconds>(_Started + *_Life - std::chrono::steady_clock::now()),
                Least);
        }

    private:
        /// <summary>Whether what the process is at has had its time.</summary>
        bool Up() const { return _Life.has_value() && std::chrono::steady_clock::now() >= _Started + *_Life; }

        /// <summary>Waits until what the process is at has had its time, and ends the process.</summary>
        void Watch()
        {
            std::unique_lock guard(_Lock);

            while (!Up())
            {
                if (_Life.has_value())
                {
                    const auto end = _Started + *_Life;
                    _Changed.wait_until(guard, end);
                }
                else
                {
                    _Changed.wait(guard);
                }
            }

            End();
        }

        /// <summary>
        /// Ends the process as failed, naming what had its time as a run that ends by itself names what failed. Said by
        /// a thread of its own, and not waited for past <see cref="LastWordsTime"/>: what hangs may hold the output's lock,
        /// or nothing may read it.
        /// </summary>
        [[noreturn]] void End() const
        {
            std::promise<void> said;
            std::thread(
                [&]
                {
                    std::cout << std::format("  ended after its {0} seconds: {1}\n{2}{1}\n", _Life->count(), _What,
                                             FailedLine)
                              << std::flush;
                    said.set_value();
                })
                .detach();
            // (Said or not, the process ends.)
            static_cast<void>(said.get_future().wait_for(LastWordsTime));
            std::_Exit(OutOfTimeStatus);
        }

        std::mutex _Lock;
        std::condition_variable _Changed;
        std::string _What;
        std::optional<std::chrono::seconds> _Life;
        std::chrono::steady_clock::time_point _Started;
        /// <summary>Whether its thread runs; the thread's alone that starts it.</summary>
        bool _Watched = false;
    };

    /// <summary>
    /// A run's clock on a process it started: at each line of it (<see cref="RunCaptured"/>'s heard) the clock starts again
    /// for the test its lines say it's at, with <see cref="RunsPatience"/> past that test's time.
    /// </summary>
    class ProcessWatch
    {
    public:
        /// <param name="what">What the process is for, until it says a test.</param>
        /// <param name="life">The time each of its tests has.</param>
        ProcessWatch(RunClock& clock, std::string_view what, std::optional<std::chrono::seconds> life)
            : _Clock(clock), _At(what), _Life(life)
        {
        }

        /// <summary>The process's output so far, <paramref name="output"/>.</summary>
        void Heard(std::string_view output)
        {
            for (size_t end = 0; (end = output.find('\n', _Read)) != std::string_view::npos; _Read = end + 1)
            {
                if (const std::string_view line = output.substr(_Read, end - _Read); line.starts_with(RunMark))
                {
                    const std::string_view name = line.substr(RunMark.size());
                    _At = name.ends_with('\r') ? name.substr(0, name.size() - 1) : name;
                }
            }

            _Clock.Start(_At,
                         LifeOf(_At, _Life).transform([](std::chrono::seconds time) { return time + RunsPatience; }));
        }

    private:
        RunClock& _Clock;
        std::string _At;
        std::optional<std::chrono::seconds> _Life;
        /// <summary>How much of the output is read, to the last line's end.</summary>
        size_t _Read = 0;
    };

    /// <summary>A command run beside the isolated tests' workers: what it is, and the name its output is printed under.</summary>
    struct BesideCommand
    {
        std::string Command;
        std::string Name;
    };

    /// <summary>What the isolated tests' workers ran: each test's run, in their order, and whether the command run
    /// beside them exited 0, and its output.</summary>
    struct WorkersRun
    {
        std::vector<IsolatedRun> Runs;
        std::optional<std::pair<bool, std::string>> Beside;
    };

    /// <summary>
    /// Runs <paramref name="tests"/> (isolated ones), <paramref name="jobs"/> at a time, each worker's in a temporary
    /// folder of its own under this run's and for <paramref name="life"/> at most, and <paramref name="beside"/>, if
    /// given, from the start beside them, printing each one's output whole as it ends.
    /// </summary>
    /// <returns>What they ran, or why the workers' folders can't be made.</returns>
    std::expected<WorkersRun, std::string> RunIsolatedAtOnce(
        std::string_view program, std::span<const std::reference_wrapper<const MCTest::TestCase>> tests, int32_t jobs,
        std::optional<std::chrono::seconds> life, const std::optional<BesideCommand>& beside)
    {
        std::vector<std::filesystem::path> folders;

        for (int32_t worker = 0; worker < jobs; ++worker)
        {
            std::error_code error;
            const std::filesystem::path folder =
                std::filesystem::temp_directory_path(error) / std::format("{}{}", WorkerFolderPrefix, worker);

            if (!error)
            {
                std::filesystem::create_directories(folder, error);
            }

            if (error)
            {
                return std::unexpected(
                    std::format("can't make the folder {}: {}", MCFileSystem::ToUtf8(folder), error.message()));
            }

            folders.push_back(folder);
        }

        WorkersRun run{.Runs = std::vector<IsolatedRun>(tests.size())};
        std::atomic<size_t> next = 0;
        std::mutex lock;
        const auto print = [&](std::string_view name, std::string_view output)
        {
            const std::scoped_lock guard(lock);
            std::cout << ProcMark << name << "\n" << output << std::flush;
        };

        // Each worker's process under a clock of the worker's own, stopped once it has none.
        const auto runUnder = [life](RunClock& clock, const std::string& command, std::string_view name)
        {
            ProcessWatch watch(clock, name, life);
            auto result = RunCaptured(command, Echo::No, [&](std::string_view output) { watch.Heard(output); });
            clock.Start({}, std::nullopt);
            return result;
        };

        const auto work = [&](const std::filesystem::path& folder)
        {
            const auto clock = std::make_shared<RunClock>();

            for (size_t i = next++; i < tests.size(); i = next++)
            {
                const MCTest::TestCase& test = tests[i];
                const std::string mark = NewEndMark();
                const auto [passed, output] =
                    runUnder(*clock, IsolatedCommand(program, test, folder, life, mark), test.Name);
                run.Runs[i] = IsolatedRunOf(test, passed, output, mark);
                print(test.Name, output);
            }
        };

        std::vector<std::thread> workers;

        // First, as it is the longest run of all.
        if (beside.has_value())
        {
            workers.emplace_back(
                [&]
                {
                    const auto clock = std::make_shared<RunClock>();
                    auto result = runUnder(*clock, beside->Command, beside->Name);
                    print(beside->Name, result.second);
                    run.Beside = std::move(result);
                });
        }

        for (const std::filesystem::path& folder : folders)
        {
            workers.emplace_back(work, folder);
        }

        for (std::thread& worker : workers)
        {
            worker.join();
        }

        return run;
    }

    /// <summary>An option's whole number from one up; none when <paramref name="text"/> isn't one.</summary>
    std::optional<int32_t> CountOf(std::string_view text)
    {
        int32_t count = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), count);
        return error == std::errc() && end == text.data() + text.size() && count >= 1 ? std::optional(count)
                                                                                      : std::nullopt;
    }

    /// <summary>
    /// Makes <paramref name="folder"/> (UTF-8) this process's temporary folder (what temp_directory_path gives).
    /// </summary>
    /// <returns>Whether it was set.</returns>
    bool SetTempFolder(std::string_view folder)
    {
#ifdef _WIN32
        // Wide, so a folder outside the ANSI code page keeps every character.
        const std::filesystem::path path = MCFileSystem::FromUtf8(folder);
        return _wputenv_s(L"TMP", path.c_str()) == 0 && _wputenv_s(L"TEMP", path.c_str()) == 0;
#else
        return setenv("TMPDIR", std::string(folder).c_str(), 1) == 0;
#endif
    }
}

namespace
{
    /// <summary>This program, as it was started (its first argument): what peers and isolated tests run.</summary>
    std::string& ProgramPath()
    {
        static std::string path;
        return path;
    }

    /// <summary>This process's clock (main's), which its peers' time is taken from.</summary>
    const std::shared_ptr<RunClock>& ProcessClock()
    {
        static const std::shared_ptr<RunClock> clock = std::make_shared<RunClock>();
        return clock;
    }

    /// <summary>The peers started so far, which names each one's temporary folder.</summary>
    std::atomic<int32_t> PeersStarted = 0;

    /// <summary>
    /// What starts the name of the folder in this process's temporary folder that keeps its running test's settings,
    /// the process's id after it: two runs sharing a temporary folder (two runs of --only started by hand) each empty
    /// their own before each test, never the other's.
    /// </summary>
    constexpr std::string_view SettingsFolderPrefix = "mc_tests_settings_";

    /// <summary>MCTest::SettingsFolder: set once this process's temporary folder is (main's options read).</summary>
    std::filesystem::path& SettingsPath()
    {
        static std::filesystem::path path;
        return path;
    }

    /// <summary>
    /// Empties this process's settings folder and makes it the game's (MCFileSystem::SetSettingsRoot), as a test is
    /// about to start: what the last one saved, or one of another run, is gone, and a test that set another folder
    /// leaves the next one this.
    /// </summary>
    /// <returns>Why it couldn't be, or nothing.</returns>
    std::optional<std::string> FreshSettings()
    {
        // The test before's saves of the settings (written off the game's thread) land in its folder, not this one's.
        FinishPrefsWrites();
        MCCoopCampaign::FinishKeeping();
        const std::filesystem::path& folder = SettingsPath();
        std::error_code error;
        std::filesystem::remove_all(folder, error);

        if (error)
        {
            return std::format("can't empty the tests' settings folder {}: {}", MCFileSystem::ToUtf8(folder),
                               error.message());
        }

        if (!MCFileSystem::SetSettingsRoot(folder))
        {
            return std::format("can't make {} the game's settings folder", MCFileSystem::ToUtf8(folder));
        }

        return std::nullopt;
    }
}

std::filesystem::path MCTest::SettingsFolder()
{
    return SettingsPath();
}

namespace
{
    /// <summary>
    /// Starts this program again with <paramref name="selection"/> (the runner's arguments choosing its tests), as
    /// <see cref="ChildCommand"/> has it, in <paramref name="tempFolder"/> or a folder of its own, for
    /// <paramref name="life"/> or what the running test has left, if that's less: a test ended at its time ends its own
    /// process alone, and one it left behind would play on in its folder.
    /// </summary>
    std::future<MCTest::PeerResult> StartAgain(std::string_view selection, const OptionList& options,
                                               const std::optional<std::filesystem::path>& tempFolder,
                                               std::optional<std::chrono::seconds> life)
    {
        if (const std::optional<std::chrono::seconds> left = ProcessClock()->Left();
            life.has_value() && left.has_value())
        {
            life = std::min(*life, *left);
        }

        std::error_code error;
        const std::filesystem::path folder =
            tempFolder.has_value()
                ? *tempFolder
                : std::filesystem::temp_directory_path(error) / std::format("mc_tests_peer_{}", PeersStarted++);
        std::filesystem::create_directories(folder, error);
        // (The test that waits for it has a clock.)
        return std::async(std::launch::async, [command = ChildCommand(ProgramPath(), selection, options, folder, life)]
                          { return RunCaptured(command, Echo::No, [](std::string_view) {}); });
    }

#ifndef _WIN32
    /// <summary>
    /// Has curl reach the tests' own servers, all on this machine, directly, whatever proxy the environment names for
    /// the rest (MCHttpGetCurl.cpp, MCWebSocketCurl.cpp): this machine's names join those it's not used for.
    /// </summary>
    bool ReachOwnServersDirectly()
    {
        constexpr const char* Variable = "no_proxy";
        constexpr std::string_view Everything = "*";
        std::string direct = "localhost,127.0.0.1";

        for (const char* const name : {Variable, "NO_PROXY"})
        {
            if (const char* const named = std::getenv(name); named != nullptr)
            {
                direct = named == Everything ? named : std::format("{},{}", named, direct);
                break;
            }
        }

        return setenv(Variable, direct.c_str(), 1) == 0;
    }
#endif
}

std::string_view MCTest::Program()
{
    return ProgramPath();
}

std::future<MCTest::PeerResult> MCTest::StartPeer(std::string_view name,
                                                  std::vector<std::pair<std::string, std::string>> options,
                                                  std::optional<std::filesystem::path> tempFolder,
                                                  std::optional<std::chrono::seconds> life)
{
    return StartAgain(OnlyTest(name), options, tempFolder, life.value_or(PeerLife));
}

std::future<MCTest::PeerResult> MCTest::StartRun(std::string_view filter,
                                                 std::vector<std::pair<std::string, std::string>> options,
                                                 std::optional<std::chrono::seconds> life)
{
    constexpr int32_t AtOnce = 2;
    return StartAgain(std::format("{} {} {}", Quoted(filter), JobsOption, AtOnce), options, std::nullopt, life);
}

/// <summary>
/// Runs the registered tests. Arguments are name filters (a test runs when its name holds any of them, ignoring case);
/// <c>--list</c> prints the names instead, and <c>--only &lt;name&gt;</c> runs the one test of exactly that name in this
/// process (how isolated tests are run). <c>--jobs &lt;n&gt;</c> runs the isolated tests n at a time, each worker's in a
/// temporary folder of its own (its own user folder: a test that reads what earlier ones saved there may see less), and
/// the others beside them, in one process of their own (<c>--in-process</c>). Each test starts with a settings folder of
/// its own, empty (<see cref="MCTest::SettingsFolder"/>). Any other <c>--name value</c> is an option the tests read
/// (<see cref="MCTest::Option"/>). A test that can't run on this machine (no graphics chip, no game's files) is
/// skipped, counted and listed apart from the passed ones (and added to a file with <c>--skips-to &lt;file&gt;</c>);
/// <c>--missing-game fail</c> fails one without the game's files. A test that runs past its time (<see cref="TestLife"/>, or <c>--end-after &lt;seconds&gt;</c>) ends its
/// process as failed, named. Exits 0 when no selected test failed; a filter or <c>--only</c> that names no test fails
/// the run before any starts.
/// </summary>
#ifdef _WIN32
// Windows hands main the command line in the ANSI code page, which can't spell every folder; wmain gets it whole.
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    if (const auto allocator = MCInitializeAllocator(); !allocator)
    {
        std::cerr << allocator.error() << "\n";
        return 1;
    }

    // A fatal error fails the test process; a message box would wait for someone to click it. A crash (or a CRT
    // assertion) prints its stack and writes mc_tests.dmp instead of showing a dialog.
    MCNoMessageBoxes = true;
    // The tests start campaigns at the first mission, whose briefing plays the operation's video by itself (1998's
    // AutoPlay): off but where a test of it turns it on, so each briefing opens as it shows.
    MCCampaignMenu::AutoPlaysVideo = false;
    MCCrashTrace::Install();
    // A failed Assert fails the test it happens in (the game only logs it), unless the test expects it.
    MCAssertHook = [](std::string_view report, const std::source_location& where)
    { MCTest::ReportAssert(report, where.file_name(), static_cast<int>(where.line())); };
    // The CONTROLS screen names keys as a US keyboard does, whatever this machine's layout, so its pictures are the
    // same on every machine.
    MCKeyBindings::SetLayout(nullptr);
#ifndef _WIN32

    if (!ReachOwnServersDirectly())
    {
        std::cerr << "the environment's no_proxy can't be set\n";
        return 1;
    }
#endif

    std::vector<std::string> arguments;

    for (int i = 0; i < argc; i++)
    {
        // A path converts the wide argument to UTF-8; on other systems it is UTF-8 already.
        arguments.push_back(MCFileSystem::ToUtf8(std::filesystem::path(argv[i])));
    }

    ProgramPath() = arguments[0];

    // The map command's play starts this program as the game (MapCommandTests.cpp).
    if (arguments.size() > 1 && arguments[1] == MCTrialAsked::Option)
    {
        const std::vector<std::string_view> words(arguments.begin() + 2, arguments.end());
        MCAssertHook = nullptr;
        return MCMapTrial::Run(words);
    }

#ifndef _WIN32
    // The Campaign box starts it as the editor's map command (CampaignBoxTests.cpp).
    if (arguments.size() > 1 && arguments[1] == MAP_COMMAND_OPTION)
    {
        const std::vector<std::string_view> words(arguments.begin() + 1, arguments.end());
        const MapCommandLine line = mapCommandLineOf(words);
        MCAssertHook = nullptr;
        setMapCommandFolder(line.folder);
        return runMapCommand(line.arguments, std::cout);
    }
#endif

    std::vector<std::string> filters;
    bool list = false;
    bool inProcess = false;
    std::optional<std::string_view> only;
    int32_t jobs = 1;
    std::optional<std::chrono::seconds> life;
    std::optional<std::filesystem::path> skipsTo;
    std::string endMark;

    for (int i = 1; i < argc; ++i)
    {
        std::string_view arg = arguments[i];

        if (arg == "--list")
        {
            list = true;
        }
        else if (arg == InProcessOption)
        {
            inProcess = true;
        }
        else if (arg == "--only" && i + 1 < argc)
        {
            only = arguments[++i];
        }
        else if (arg == JobsOption && i + 1 < argc)
        {
            const std::optional<int32_t> given = CountOf(arguments[++i]);

            if (!given.has_value())
            {
                std::cerr << JobsOption << " takes a number of tests to run at once, not \"" << arguments[i] << "\"\n";
                return 1;
            }

            jobs = *given;
        }
        else if (arg == EndAfterOption && i + 1 < argc)
        {
            const std::optional<int32_t> given = CountOf(arguments[++i]);

            if (!given.has_value())
            {
                std::cerr << EndAfterOption << " takes a number of seconds, not \"" << arguments[i] << "\"\n";
                return 1;
            }

            life = std::chrono::seconds(*given);
        }
        else if (arg == EndMarkOption && i + 1 < argc)
        {
            endMark = arguments[++i] + " ";
        }
        else if (arg == SkipsToOption && i + 1 < argc)
        {
            skipsTo = MCFileSystem::FromUtf8(arguments[++i]);
        }
        else if (arg == TempFolderOption && i + 1 < argc)
        {
            const std::string_view folder = arguments[++i];

            if (!SetTempFolder(folder))
            {
                std::cerr << "can't make " << folder << " the temporary folder\n";
                return 1;
            }
        }
        else if (arg.starts_with("--") && arg.size() > 2 && i + 1 < argc)
        {
            const std::string_view name = arg.substr(2);
            Options().emplace_back(std::string(name), OptionValue(name, arguments[++i]));
        }
        else
        {
            filters.push_back(Lower(arg));
        }
    }

    if (!only.has_value())
    {
        life = life.value_or(TestLife);
    }

    const std::shared_ptr<RunClock>& clock = ProcessClock();
    clock->Start("the run's start", life);

    if (const std::optional<std::string_view> missing = MCTest::Option(MissingGameOption);
        missing.has_value() && *missing != MissingGameFails)
    {
        std::cerr << "--" << MissingGameOption << " takes " << MissingGameFails << ", not \"" << *missing << "\"\n";
        return 1;
    }

    // A name mistyped, or a test renamed, ran nothing and ended "0 of 0" as passed.
    const auto named = [](const auto& matches) { return std::ranges::any_of(MCTest::Registry(), matches); };

    if (only.has_value() && !named([&only](const MCTest::TestCase& test) { return test.Name == *only; }))
    {
        std::cerr << "no test is named \"" << *only << "\"\n";
        return 1;
    }

    for (const std::string& filter : only.has_value() ? std::vector<std::string>() : filters)
    {
        if (!named([&filter](const MCTest::TestCase& test) { return Selected(test, {filter}); }))
        {
            std::cerr << "no test's name holds \"" << filter << "\"\n";
            return 1;
        }
    }

    std::vector<std::reference_wrapper<const MCTest::TestCase>> selected;

    for (const MCTest::TestCase& test : MCTest::Registry())
    {
        if ((only ? test.Name == *only : Selected(test, filters)) && !(inProcess && test.Isolated))
        {
            selected.emplace_back(test);
        }
    }

    if (list)
    {
        for (const MCTest::TestCase& test : selected)
        {
            std::cout << test.Name << "\n";
        }

        return 0;
    }

    {
        std::error_code error;
        SettingsPath() = std::filesystem::temp_directory_path(error) /
                         std::format("{}{}", SettingsFolderPrefix, MCPort::ProcessId());

        if (error)
        {
            std::cerr << "no temporary folder for the tests' settings: " << error.message() << "\n";
            return 1;
        }
    }

    RunState& state = State();
    std::vector<std::reference_wrapper<const MCTest::TestCase>> failed;
    std::vector<SkippedTest> skipped;
    // The isolated tests run by the workers, and the tests run here.
    std::vector<std::reference_wrapper<const MCTest::TestCase>> atOnce;
    std::vector<std::reference_wrapper<const MCTest::TestCase>> here;

    for (const MCTest::TestCase& test : selected)
    {
        (test.Isolated && !only && jobs > 1 ? atOnce : here).emplace_back(test);
    }

    // Beside the workers, the tests that share a process run in one of their own: run here, the sockets they open would
    // pass to each isolated test's process started meanwhile (popen hands a child what this process holds open),
    // keeping a port bound after its test closed it, and a closed link's other end from seeing it end.
    std::vector<std::reference_wrapper<const MCTest::TestCase>> sharing;

    if (!atOnce.empty())
    {
        sharing = std::exchange(here, {});
    }

    const auto runStart = std::chrono::steady_clock::now();
    // An isolated test's checks and result, counted in this run's.
    const auto count = [&](const MCTest::TestCase& test, const IsolatedRun& run)
    {
        state.Passes += run.Passes;
        state.Failures += run.Failures;

        if (!run.Passed)
        {
            failed.emplace_back(test);
        }
        else if (run.Skipped != Skip::No)
        {
            skipped.emplace_back(test, run.Skipped);
        }
    };

    ShareDrawsAsAsked();

    // Every screen and world any test shows on the software renderer is the one drawn as it comes, whatever the test is
    // about.
    MCKeptDrawsCounts screens = MCKeptScreen::Counts();
    MCKeptDrawsCounts worlds = MCKeptWorld::Counts();

    const auto endKept =
        [](const MCTest::TestCase& test, std::string_view what, MCKeptDrawsCounts& before, const MCKeptDrawsCounts& now)
    {
        if (const int64_t different = now.Different - before.Different; different != 0)
        {
            MCTest::ReportFailure(test.File, test.Line,
                                  std::format("{} of {} kept {} aren't as drawn whole; the first ever: {}", different,
                                              now.Checked - before.Checked, what, now.First));
        }

        if (const int64_t settled = now.Settled - before.Settled; settled != 0)
        {
            std::cout << std::format("    {} of {} {} drawn as they came, the last for {}\n", settled,
                                     now.Checked - before.Checked, what, now.Why);
        }

        before = now;
    };

    for (const MCTest::TestCase& test : here)
    {
        if (test.Isolated && !only)
        {
            std::cout << ProcMark << test.Name << std::endl;
            ProcessWatch watch(*clock, test.Name, life);
            const std::string mark = NewEndMark();
            const auto [passed, output] = RunCaptured(IsolatedCommand(arguments[0], test, std::nullopt, life, mark),
                                                      Echo::Yes, [&](std::string_view said) { watch.Heard(said); });
            count(test, IsolatedRunOf(test, passed, output, mark));
            continue;
        }

        state.Life = only ? life : LifeOf(test.Name, life);
        clock->Start(test.Name, state.Life);
        std::cout << RunMark << test.Name << std::endl;
        const size_t failuresBefore = state.Failures;
        const auto start = std::chrono::steady_clock::now();
        state.Current = test.Name;
        state.CurrentFile = test.File;
        state.CurrentLine = test.Line;
        state.Skipped = Skip::No;

        try
        {
            if (const std::optional<std::string> problem = FreshSettings())
            {
                FAIL(*problem);
            }

            MCKeptScreen::CheckEveryFrame(true);
            MCKeptWorld::CheckEveryFrame(true);
            test.Body();
        }
        catch (const MCTest::RequireFailed&)
        {
        }
        catch (const std::exception& e)
        {
            MCTest::ReportFailure(test.File, test.Line, std::string("uncaught exception: ") + e.what());
        }
        catch (...)
        {
            MCTest::ReportFailure(test.File, test.Line, "uncaught exception");
        }

        state.Scopes.clear();
        endKept(test, "screens", screens, MCKeptScreen::Counts());
        endKept(test, "worlds", worlds, MCKeptWorld::Counts());
        state.Current = {};
        const auto ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        const bool passed = state.Failures == failuresBefore;

        if (!passed)
        {
            failed.emplace_back(test);
        }
        else if (state.Skipped != Skip::No)
        {
            skipped.emplace_back(test, state.Skipped);
        }

        std::cout << (!passed                          ? FailedMark
                      : state.Skipped == Skip::NoGame  ? NoGameMark
                      : state.Skipped == Skip::Machine ? SkippedMark
                                                       : PassedMark)
                  << test.Name << " (" << ms << MsWords << std::endl;
    }

    // What failed past what the tests' lines show, named so the run fails: the process the tests sharing one ran in
    // beside the workers (its exit after the last one's), and this one's own end.
    std::vector<std::string> failedPastTests;

    if (!atOnce.empty())
    {
        const std::string mark = NewEndMark();
        const std::optional<BesideCommand> besideCommand =
            sharing.empty()
                ? std::nullopt
                : std::optional<BesideCommand>({.Command = InProcessCommand(arguments[0], filters, life, mark),
                                                .Name = std::format("the other {} tests", sharing.size())});
        // Each of their processes keeps its own tests' time, and each worker its process's.
        clock->Start("the tests run at once", std::nullopt);
        const auto workers = RunIsolatedAtOnce(arguments[0], atOnce, jobs, life, besideCommand);

        if (!workers)
        {
            std::cerr << workers.error() << "\n";
            return 1;
        }

        for (size_t i = 0; i < atOnce.size(); ++i)
        {
            count(atOnce[i], workers->Runs[i]);
        }

        if (workers->Beside.has_value())
        {
            // Their checks by their process's summary; a test failed unless its line says it passed or was skipped (so
            // all those after a crash fail too).
            const auto& [passed, output] = *workers->Beside;
            const IsolatedRun run = RunOf(passed, output, mark);
            state.Passes += run.Passes;
            state.Failures += run.Failures;
            const std::unordered_set<std::string> passedNames = MarkedNames(output, PassedMark);
            const std::unordered_map<std::string, Skip> skippedNames = SkippedNames(output);
            const size_t failedBefore = failed.size();

            for (const MCTest::TestCase& test : sharing)
            {
                if (const auto found = skippedNames.find(std::string(test.Name)); found != skippedNames.end())
                {
                    skipped.emplace_back(test, found->second);
                }
                else if (!passedNames.contains(std::string(test.Name)))
                {
                    failed.emplace_back(test);
                }
            }

            if (!run.Passed && failed.size() == failedBefore)
            {
                failedPastTests.push_back(std::format("{}' process, which failed after them", besideCommand->Name));
            }
        }
    }

    // What the steps from here on report (an assert, by its hook) is no test's: it fails the run by itself.
    constexpr std::string_view RunsEnd = "the run's end";
    const size_t failuresBeforeEnd = state.Failures;
    clock->Start(RunsEnd, life);

    for (const std::function<void()>& run : MCTest::EndRuns())
    {
        run();
    }

    // The HD art's readers end before the statics they use go: one still reading as the process ended locked the held
    // streams' freed mutex and aborted (1 Dec, 3 of 20 runs of LOAD GAME's pick tests).
    MCHdArt::StopReaders();
    // The settings' last save written first (the WIP 16 review: the writer's thread was left running at exit).
    FinishPrefsWrites();
    MCCoopCampaign::FinishKeeping();

    // This process's settings folder, named by its id, goes with it, so the runs' folders don't pile up.
    {
        std::error_code error;
        std::filesystem::remove_all(SettingsPath(), error);

        if (error)
        {
            std::cerr << "can't remove the tests' settings folder " << MCFileSystem::ToUtf8(SettingsPath()) << ": "
                      << error.message() << "\n";
        }
    }

    if (state.Failures != failuresBeforeEnd)
    {
        failedPastTests.emplace_back(RunsEnd);
    }

    // A check failed between two tests (a thread one left running, say) is in neither's count.
    if (state.Failures != 0 && failed.empty() && failedPastTests.empty())
    {
        failedPastTests.emplace_back("between the tests");
    }

    const auto totalMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - runStart).count();
    std::cout << "\n"
              << endMark << selected.size() - failed.size() - skipped.size() << " of " << selected.size()
              << TestsPassedWords << state.Passes << ChecksPassedWords << state.Failures << FailedWords << totalMs
              << MsWords
              << (skipped.empty() ? std::string()
                                  : std::format(", {} skipped ({})", skipped.size(), SkipCounts(skipped)))
              << "\n";

    for (const auto& [test, why] : skipped)
    {
        std::cout << SkippedLine << test.get().Name << "\n";
    }

    if (skipsTo.has_value() && !WriteSkips(*skipsTo, skipped, selected.size()))
    {
        std::cerr << "can't write the skipped tests to " << MCFileSystem::ToUtf8(*skipsTo) << "\n";
    }

    for (const MCTest::TestCase& test : failed)
    {
        std::cout << FailedLine << test.Name << "\n";
    }

    for (const std::string& what : failedPastTests)
    {
        std::cout << FailedLine << what << "\n";
    }

    return failed.empty() && failedPastTests.empty() ? EXIT_SUCCESS : EXIT_FAILURE;
}
