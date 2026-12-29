#pragma once

#if !defined(_WIN32)
#include "MCProcessLimit.h"
#include <csignal>

/// <summary>
/// While it lives, no file this process writes grows past <paramref name="most"/> bytes: a write past it comes up short
/// (EFBIG, its signal ignored), as on a full disk. For an isolated test only (the limit is the whole process's); the Mac
/// and Linux only (Windows has no such limit).
/// </summary>
class MCFileSizeLimit
{
public:
    explicit MCFileSizeLimit(rlim_t most) : _Limit(RLIMIT_FSIZE, most) {}

    /// <summary>Whether the limit is in force (the test checks it, so it never passes without one).</summary>
    bool Set() const { return _Limit.Set(); }

private:
    /// <summary>SIGXFSZ ignored while it lives, its handler before put back after.</summary>
    class MCIgnoredSignal
    {
    public:
        MCIgnoredSignal() : _Was(std::signal(SIGXFSZ, SIG_IGN)) {}
        MCIgnoredSignal(const MCIgnoredSignal&) = delete;
        MCIgnoredSignal& operator=(const MCIgnoredSignal&) = delete;
        ~MCIgnoredSignal() { std::signal(SIGXFSZ, _Was); }

    private:
        void (*_Was)(int) = SIG_DFL;
    };

    /// <summary>Made first and gone last, so the limit is never in force with the signal unignored.</summary>
    MCIgnoredSignal _Ignored;
    MCProcessLimit _Limit;
};
#endif
