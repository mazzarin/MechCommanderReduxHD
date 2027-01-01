#pragma once

#include "../MCScratchFolder.h"
#include "../MCTest.h"
#include "../TestGame.h"
#include "gui/MCGuiSystem.h"
#include "lib/MCFastFileSet.h"
#include "main/MCGameContext.h"
#include "main/MCTelemetry.h"
#include "platform/MCFileSystem.h"

#include <stop_token>

// A stand-in for the app's backend to the reports (main/MCTelemetry.h): what they would send is kept for a test to read.

namespace MCReportsTest
{
    /// <summary>What the stand-in backend was asked, and what it answers.</summary>
    struct MCBackendLog
    {
        /// <summary>Each request's path and body, and how to answer it.</summary>
        std::vector<std::pair<std::string, std::string>> Requests;
        std::vector<std::function<void(int32_t, std::string)>> Replies;
        /// <summary>What says each request is withdrawn (the player turned REPORTS off).</summary>
        std::vector<std::stop_token> Withdrawn;
        /// <summary>Whether the game's display, and its archives, were open at each request.</summary>
        std::vector<bool> DisplayOpen;
        std::vector<bool> ArchivesOpen;
        /// <summary>The status each request is answered with as it's made; none leaves it to the test (Replies).</summary>
        std::optional<int32_t> AnswerAtOnce;
        /// <summary>Now (seconds since 1970): 15 January 2027.</summary>
        int64_t Now = 1'800'000'000;
        std::vector<std::string> Countries = {"US"};
        /// <summary>The game's version: a later one after a restart is the game updated.</summary>
        std::string AppVersion = "0.2.1 (468)";
        std::optional<MCTelemetry::MCCrash> Crash;
        /// <summary>What the system says of a run no crash was recorded for, each such run asked about, and its process.</summary>
        MCTelemetry::MCEnding Ending;
        std::vector<MCTelemetry::MCRunEnd> EndingsAsked;
        uint32_t Process = 4321;
        /// <summary>Whether the system ends the game with the program that started it.</summary>
        bool EndsWithStarter = false;
        /// <summary>The calls an error box finds (none: a system that says none).</summary>
        std::vector<std::string> Stack;
        /// <summary>The calls a frozen game is in, and how many times they were looked at.</summary>
        std::vector<std::string> GameStack;
        int GameStackLooks = 0;
        bool EndsInLook = false;
        std::vector<std::byte> BlackBoxInLook;
        /// <summary>The computer as this platform's backend reads it (none: the stand-in MacBook Air below).</summary>
        std::optional<MCTelemetry::MCMachine> Machine;
        /// <summary>The black box's file: it outlives a backend, as a file does a run.</summary>
        std::shared_ptr<std::vector<std::byte>> BlackBox = std::make_shared<std::vector<std::byte>>();
        int32_t PowerReads = 0;
        /// <summary>The time the computer has been awake: it moves only as a test moves it.</summary>
        std::chrono::nanoseconds Awake{};
        /// <summary>How often a frame's clocks were read: the time awake, and the processor time.</summary>
        int32_t ClockReads = 0;
        /// <summary>The processor time used so far: none said, but as a test says it.</summary>
        MCTelemetry::MCProcessorTimes Used;
        /// <summary>The primary display's graphics adapter (empty: the system isn't asked).</summary>
        std::string Adapter;
    };

    class MCFakeBackend final : public MCTelemetry::MCBackend
    {
    public:
        explicit MCFakeBackend(std::shared_ptr<MCBackendLog> log) : _Log(std::move(log)) {}

        MCTelemetry::MCMachine Machine() override
        {
            if (_Log->Machine.has_value())
            {
                return *_Log->Machine;
            }

            return {.Platform = "mac",
                    .AppVersion = _Log->AppVersion,
                    .Model = "MacBookAir10,1",
                    .Cpu = "Apple M1",
                    .PerformanceCores = 4,
                    .EfficiencyCores = 4,
                    .GpuCores = 7,
                    .MemoryGb = 8,
                    .System = "26.5"};
        }

        MCTelemetry::MCPower Power() override
        {
            _Log->PowerReads++;
            return {.Thermal = 2, .Battery = true, .LowPower = false};
        }

        std::vector<std::string> LocalCountries() override { return _Log->Countries; }

        int64_t Now() override { return _Log->Now; }

        std::chrono::nanoseconds Awake() override
        {
            _Log->ClockReads++;
            return _Log->Awake;
        }

        MCTelemetry::MCProcessorTimes ProcessorTimes() override
        {
            _Log->ClockReads++;
            return _Log->Used;
        }

        std::string Adapter() override { return _Log->Adapter; }

        void Request(std::string path, std::string body, std::stop_token withdrawn,
                     std::function<void(int32_t, std::string)> done) override
        {
            _Log->Withdrawn.push_back(std::move(withdrawn));
            _Log->Requests.emplace_back(std::move(path), std::move(body));
            _Log->DisplayOpen.push_back(HasGuiSystem() && GuiSystem().Display() != nullptr);
            _Log->ArchivesOpen.push_back(!MCGameContext::Current().FastFiles().Files().empty());

            if (_Log->AnswerAtOnce.has_value())
            {
                done(*_Log->AnswerAtOnce, {});
            }

            _Log->Replies.push_back(std::move(done));
        }

        std::span<std::byte> MapBlackBox(size_t size) override
        {
            _Log->BlackBox->resize(size);
            return *_Log->BlackBox;
        }

        std::optional<MCTelemetry::MCCrash> Crash(int64_t) override { return _Log->Crash; }

        uint32_t Process() override { return _Log->Process; }

        bool EndsWithStarter() override { return _Log->EndsWithStarter; }

        void LastEnding(const MCTelemetry::MCRunEnd& run, std::function<void(MCTelemetry::MCEnding)> done) override
        {
            _Log->EndingsAsked.push_back(run);
            done(_Log->Ending);
        }

        std::vector<std::string> Stack() override { return _Log->Stack; }

        std::vector<std::string> GameStack() override
        {
            _Log->GameStackLooks++;

            // As the system's file has it then, the game ended in the middle of a look.
            if (_Log->EndsInLook)
            {
                _Log->BlackBoxInLook = *_Log->BlackBox;
            }

            return _Log->GameStack;
        }

    private:
        std::shared_ptr<MCBackendLog> _Log;
    };

    inline constexpr std::string_view StateFile = "reports.cfg";
    inline constexpr int32_t HttpOk = 200;
    inline constexpr int32_t ServerError = 500;
    inline constexpr int64_t SecondsPerDay = 86400;

    /// <summary>
    /// A stand-in backend for the test's length, REPORTS off and no reports.cfg at its start and end (the test's
    /// settings folder's); <see cref="Restart"/> is the game started again, with the same black box and reports.cfg.
    /// </summary>
    class MCFakeReports
    {
    public:
        MCFakeReports()
        {
            RemoveState();
            GReports = 0;
            MCTelemetry::SetBackend(std::make_unique<MCFakeBackend>(Log));
        }

        ~MCFakeReports()
        {
            MCTelemetry::SetBackend(nullptr);
            GReports = 0;
            RemoveState();
        }

        MCFakeReports(const MCFakeReports&) = delete;
        MCFakeReports& operator=(const MCFakeReports&) = delete;

        /// <summary>The game started again: a new backend over the same black box, REPORTS as PREFS kept it.</summary>
        void Restart()
        {
            auto log = std::make_shared<MCBackendLog>(*Log);
            log->Requests.clear();
            log->Replies.clear();
            log->Withdrawn.clear();
            log->DisplayOpen.clear();
            log->ArchivesOpen.clear();
            Log = log;
            MCTelemetry::SetBackend(std::make_unique<MCFakeBackend>(Log));
        }

        /// <summary>Answers request <paramref name="index"/>, and lets a frame take the reply in.</summary>
        void Reply(size_t index, int32_t status, std::string body = {})
        {
            REQUIRE(index < Log->Replies.size());
            Log->Replies[index](status, std::move(body));
            MCTelemetry::Frame(0.0);
        }

        std::shared_ptr<MCBackendLog> Log = std::make_shared<MCBackendLog>();

    private:
        static void RemoveState()
        {
            const std::filesystem::path state = MCTest::SettingsFolder() / StateFile;

            if (std::error_code error; !std::filesystem::remove(state, error) && error)
            {
                std::cout << "  can't remove the reports' state " << MCFileSystem::ToUtf8(state) << ": "
                          << error.message() << "\n";
            }
        }
    };

    /// <summary>Starts the reports, and has the player see the notice: REPORTS on.</summary>
    inline void StartReporting(MCFakeReports& reports)
    {
        MCTelemetry::Start();
        REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
        reports.Reply(0, HttpOk, R"({"country":"US","ask":false})");
        REQUIRE(MCTelemetry::Prompt() == MCTelemetry::MCPrompt::Notice);
        MCTelemetry::Answered(true);
        REQUIRE(MCTelemetry::Reporting());
        reports.Log->Requests.clear();
        reports.Log->Replies.clear();
        reports.Log->Withdrawn.clear();
    }
}
