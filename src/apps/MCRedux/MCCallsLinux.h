#pragma once

#include <cstdint>
#include <string_view>
#include <type_traits>
#include <unwind.h>

/// <summary>
/// Port-only (Linux): the calls that led somewhere, as the reports name them: a crash's (MCCrashTraceLinux.cpp) and an
/// error box's (MCTelemetryLinux.cpp). Both parts may be used in a signal's handler: they take no heap and no lock.
/// </summary>
namespace MCCallsLinux
{
    /// <summary>Where a call is: its module's file name, no folder ("?": in none), and its offset there, as the file's
    /// symbols count it.</summary>
    struct MCPlace
    {
        std::string_view Module = "?";
        uintptr_t Offset = 0;
        bool Known = false;
    };

    /// <summary>
    /// Where <paramref name="address"/> is. Asked once before a crash can be (MCCrashTrace::Install does): the first call
    /// reads the program's own name.
    /// </summary>
    MCPlace PlaceOf(uintptr_t address);

    /// <summary>
    /// Passes <paramref name="take"/> the calls that led here, the innermost first, from its own caller on, until it says
    /// false: each the address of the call itself (one that never returns can be the last of its function), and whether a
    /// signal interrupted it there. By the unwinder linked into the program: glibc's backtrace loads a library first.
    /// </summary>
    template <typename Take> void Walk(Take&& take)
    {
        _Unwind_Backtrace(
            [](_Unwind_Context* frame, void* user) -> _Unwind_Reason_Code
            {
                int interrupted = 0;
                const uintptr_t next = _Unwind_GetIPInfo(frame, &interrupted);
                const bool goesOn = next != 0 && (*static_cast<std::remove_reference_t<Take>*>(user))(
                                                     interrupted != 0 ? next : next - 1, interrupted != 0);
                return goesOn ? _URC_NO_REASON : _URC_END_OF_STACK;
            },
            &take);
    }
}
