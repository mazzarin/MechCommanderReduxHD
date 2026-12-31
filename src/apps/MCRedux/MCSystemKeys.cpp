// Built without the precompiled header: Windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCSystemKeys.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#pragma comment(lib, "user32.lib")

bool MCSystemHoldsCtrl()
{
    /// <summary>GetAsyncKeyState's bit for a key down now.</summary>
    constexpr SHORT DownBit = static_cast<SHORT>(0x8000);
    return (GetAsyncKeyState(VK_CONTROL) & DownBit) != 0;
}

#elif defined(__APPLE__)

#include <CoreGraphics/CoreGraphics.h>

bool MCSystemHoldsCtrl()
{
    constexpr CGEventFlags CtrlKeys = kCGEventFlagMaskControl | kCGEventFlagMaskCommand;
    return (CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) & CtrlKeys) != 0;
}

#else

bool MCSystemHoldsCtrl()
{
    return false;
}

#endif
