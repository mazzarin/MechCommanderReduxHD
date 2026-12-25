#include "stdafx.h"
#include "lib/MCFatal.h"
#include "main/MCMissionGlobals.h"
#include "main/MCTelemetry.h"

bool MCNoMessageBoxes = false;
std::atomic<bool> MCInSession = false;
std::function<void(std::string_view report)> MCFatalHook;

namespace
{
    /// <summary>"code : message" as the crash reporter showed it.</summary>
    std::string ErrorText(uint32_t errCode, std::string_view message, std::string_view message2)
    {
        return std::format("{:08X} : {}{}", errCode, message, message2);
    }

    /// <summary>What the original's error reports were titled.</summary>

    /// <summary>
    /// Logs <paramref name="report"/>, keeps its <paramref name="code"/> and call site for the next start's report
    /// (MCTelemetry), tells the tests' hook (MCFatalHook), and shows it titled <paramref name="title"/> (if
    /// <see cref="MCShowsStopBox"/>).
    /// </summary>
    void SayFatal(uint32_t code, const std::string& report, std::string_view title, const std::source_location& where)
    {
        SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "%s", report.c_str());
        MCTelemetry::GameStopped(code, where, report);

        if (MCFatalHook)
        {
            MCFatalHook(report);
        }

        if (MCShowsStopBox())
        {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, std::string(title).c_str(), report.c_str(), nullptr);
        }
    }

    /// <summary>Says <paramref name="report"/> (SayFatal), and ends the process.</summary>
    [[noreturn]] void ShowFatal(uint32_t code, const std::string& report, std::string_view title,
                                const std::source_location& where)
    {
        SayFatal(code, report, title, where);
        std::exit(1);
    }

    /// <summary>The code of an error that has none.</summary>
    constexpr uint32_t NoCode = 0;
}

void MCSayFatal(const std::string& report, std::string_view title, const std::source_location& where)
{
    SayFatal(NoCode, report, title, where);
}

void Fatal(int32_t errCode, std::string_view message, std::string_view message2, const std::source_location& where)
{
    const uint32_t code = static_cast<uint32_t>(errCode);
    ShowFatal(code, message.empty() ? std::format("Fatal Error : {:08X} ", code) : ErrorText(code, message, message2),
              MCFatalTitle, where);
}

void FatalMsg(std::string_view message, const std::source_location& where)
{
    // The original's report had the mission's application name between the two lines; the port has none.
    ShowFatal(
        NoCode,
        std::format("Fatal Error (ID: {})\n\nScenarioTime: {:06.2f}   ScenarioTurn: {}", message, ScenarioTime, Turn),
        MCFatalTitle, where);
}

void GeneralMsg(std::string_view message, const std::source_location& where)
{
    FatalMsg(message, where);
}

std::string MCWithRepair(std::string_view text)
{
    return std::format("{}\n\n{}", text, MCRepairText);
}

void MCFatalRepair(std::string_view text, const std::source_location& where)
{
    ShowFatal(NoCode, MCWithRepair(text), MCReportTitle, where);
}

std::function<void(std::string_view report, const std::source_location& where)> MCAssertHook;

void Assert(bool expression, uint32_t errCode, std::string_view message, std::string_view message2,
            const std::source_location& where)
{
    if (expression)
    {
        return;
    }

    // The original asked the crash reporter (AssertTest) whether to break into the debugger; the port logs and
    // carries on.
    const std::string report = ErrorText(errCode, message, message2);
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Assert failed: %s", report.c_str());

    if (MCAssertHook)
    {
        MCAssertHook(report, where);
    }
}
