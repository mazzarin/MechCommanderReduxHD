#pragma once

#include <filesystem>
#include <functional>

/// <summary>
/// A development aid: on an unhandled crash, prints the exception and a symbolized call stack to stderr, runs the
/// reporter (game state worth knowing), and writes a minidump next to the executable (MCRedux.dmp or mc_tests.dmp, open
/// it in Visual Studio with the PDB beside it) before the process dies. The CRT's own failures (a Debug assertion such
/// as a checked iterator's, abort(), an invalid parameter, a pure virtual call) are reported the same way, with no
/// dialog. Without a terminal, the report goes to MCRedux.crash.txt
/// beside the executable instead, and a message box says where (unless <see cref="SetBoxAsk"/> says not). That's Windows'
/// (DbgHelp and the build's PDB). Port-only: on Linux (MCCrashTraceLinux.cpp) it prints the signal and the calls to stderr
/// as modules' names and offsets, runs the reporter and leaves the rest to the system: no file beside the executable and
/// no box. On the Mac <see cref="Install"/> does nothing: the system keeps its own reports.
/// </summary>
namespace MCCrashTrace
{
    /// <summary>Installs the handler. Call once, early in <c>main</c>.</summary>
    void Install();

    /// <summary>
    /// Port-only (Redux HD): Windows records the ends the handler never sees (a fast fail, a heap broken under another
    /// handler) in its event log, for the next start's report (MCTelemetryWin.cpp), and shows nothing of them. For the
    /// game a player runs, after <see cref="Install"/>, which has Windows record none (the tests, the editor). Nothing on
    /// the Mac and Linux.
    /// </summary>
    void LetSystemRecord();

    /// <summary>Sets a function the handler calls after the stack, to print game state to stderr.</summary>
    void SetReporter(std::function<void()> reporter);

    /// <summary>
    /// Port-only (Redux HD): sets what the handler asks at the fault: its message box shows when
    /// <paramref name="showsBox"/> says so, and a crash without one waits 15 seconds at most for its report. Called on the
    /// crashed thread, maybe at the end of its stack, so it may only read. The game gives it MCShowsStopBox
    /// (lib/MCFatal.h); the editor, which has no sessions, none.
    /// </summary>
    void SetBoxAsk(bool (*showsBox)());

    /// <summary>
    /// Port-only (Redux HD): sets what the handler calls at the fault to keep the crashed thread's last error for the
    /// reports (none: nothing). Called on the crashed thread, as SDL keeps each thread's error apart, before the report
    /// is written, so it may touch no heap and take no lock; a fault in it costs only that error. Not called when the
    /// stack overflowed, which leaves it no room. (On Linux it follows the record, and an overflow leaves it the handler's
    /// own stack.)
    /// </summary>
    void SetErrorKeeper(void (*keepError)());

    /// <summary>
    /// Port-only (Redux HD): a crash writes no file beside the executable, only its stack to stderr: for a map's trial
    /// (main/MCMapTrial.h), whose crash is no player's, and whose stderr is a file of the trial's own.
    /// </summary>
    void KeepNoFiles();

    /// <summary>
    /// Port (personal): a crash's stack also goes to <paramref name="path"/> (none when empty) as the reports' record
    /// (MCCrashRecord.h): the exception's line, then a frame a line as its module's name and offset, with no paths.
    /// </summary>
    void SetRecordPath(const std::filesystem::path& path);
}
