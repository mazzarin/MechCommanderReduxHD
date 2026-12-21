// Built without the precompiled header on Windows (MCCore.vcxproj): windows.h must not meet the game's Win32
// stand-ins.

#include "platform/MCThreadPriority.h"

#include <algorithm>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <cstdio>
#elifdef __APPLE__
#include <pthread/qos.h>
#endif

MCThreadPriority MCCurrentThreadPriority()
{
#ifdef _WIN32
    return {GetThreadPriority(GetCurrentThread())};
#elifdef __APPLE__
    return {static_cast<int32_t>(qos_class_self())};
#else
    return {};
#endif
}

bool MCSetCurrentThreadPriority(MCThreadPriority like, bool below)
{
#ifdef _WIN32
    // The game's thread's priority couldn't be read: this one's is left as it is.
    if (like.Value == THREAD_PRIORITY_ERROR_RETURN)
    {
        return false;
    }

    // One down, never past the lowest (idle is a class of its own); time-critical's one down is the highest.
    const int priority = !below ? like.Value
                         : like.Value >= THREAD_PRIORITY_TIME_CRITICAL
                             ? THREAD_PRIORITY_HIGHEST
                             : std::max(like.Value - 1, THREAD_PRIORITY_LOWEST);
    return SetThreadPriority(GetCurrentThread(), priority) != 0;
#elifdef __APPLE__
    const auto likeClass = static_cast<qos_class_t>(like.Value);

    // The classes' numbers rise with their priority (user-interactive's above default's, utility's below).
    if (likeClass == QOS_CLASS_UNSPECIFIED || (below && likeClass <= QOS_CLASS_DEFAULT))
    {
        return true;
    }

    return pthread_set_qos_class_self_np(below ? QOS_CLASS_DEFAULT : likeClass, 0) == 0;
#else
    (void)like;
    (void)below;
    return true;
#endif
}

#ifdef _WIN32
// perf-soft probe (scratch, never to merge): lets DXGI queue <latency> frames on SDL's Direct3D 11 device (SDL sets 1).
// Here, not in the presenter: this file is built without the precompiled header, so windows.h can be included.
unsigned MCPerfSoftFrameLatency(void* d3d11Device, unsigned latency)
{
    auto* device = static_cast<ID3D11Device*>(d3d11Device);
    IDXGIDevice1* dxgi = nullptr;

    if (device == nullptr ||
        FAILED(device->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(&dxgi))))
    {
        std::fprintf(stderr, "perfsoft: no DXGI device for the frame latency\n");
        return 0;
    }

    const HRESULT set = dxgi->SetMaximumFrameLatency(latency);
    UINT now = 0;
    dxgi->GetMaximumFrameLatency(&now);
    dxgi->Release();
    std::fprintf(stderr, "perfsoft: frame latency asked %u, has %u (%08lx)\n", latency, now,
                 static_cast<unsigned long>(set));
    return SUCCEEDED(set) ? now : 0;
}
#endif
