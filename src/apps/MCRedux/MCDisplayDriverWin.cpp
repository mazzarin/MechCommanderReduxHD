// Built without the precompiled header: windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCDisplayDriver.h"

#ifdef _WIN32

#include <SDL3/SDL_log.h>
#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

#include <cstdint>
#include <cstdio>

namespace
{
    using Microsoft::WRL::ComPtr;

    /// <summary>
    /// Microsoft's Basic Render Driver (DXGI's overview, "Enumerating adapters"). Every computer lists it as a software
    /// adapter with no screen; the one with a screen, not marked as software, stands in for a missing driver.
    /// </summary>
    constexpr UINT MicrosoftVendor = 0x1414;
    constexpr UINT BasicRenderDevice = 0x8c;
    /// <summary>The adapter of the main screen: DXGI lists it first.</summary>
    constexpr UINT MainAdapter = 0;

    bool Failed(const char* what, HRESULT result)
    {
        if (SUCCEEDED(result))
        {
            return false;
        }

        SDL_Log("Graphics driver: %s failed (0x%08x): taken as there", what, static_cast<uint32_t>(result));
        return true;
    }
}

bool MCDisplayDriverMissing()
{
    if (GetSystemMetrics(SM_REMOTESESSION) != 0)
    {
        return false;
    }

    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 description{};

    if (Failed("CreateDXGIFactory1", CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        Failed("EnumAdapters1", factory->EnumAdapters1(MainAdapter, &adapter)) ||
        Failed("GetDesc1", adapter->GetDesc1(&description)))
    {
        return false;
    }

    return description.VendorId == MicrosoftVendor && description.DeviceId == BasicRenderDevice &&
           (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0;
}

void MCDisplayDriverProbe()
{
    ComPtr<IDXGIFactory1> factory;
    std::printf("PROBE remote %d missing %d\n", GetSystemMetrics(SM_REMOTESESSION), MCDisplayDriverMissing() ? 1 : 0);

    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        return;
    }

    for (UINT index = 0;; ++index)
    {
        ComPtr<IDXGIAdapter1> adapter;

        if (FAILED(factory->EnumAdapters1(index, &adapter)))
        {
            break;
        }

        DXGI_ADAPTER_DESC1 d{};
        adapter->GetDesc1(&d);
        ComPtr<IDXGIOutput> output;
        const bool screen = SUCCEEDED(adapter->EnumOutputs(0, &output));
        std::printf("PROBE adapter %u \"%ls\" vendor %04x device %04x flags %x screen %d\n", index, d.Description,
                    d.VendorId, d.DeviceId, d.Flags, screen ? 1 : 0);
    }

    DISPLAY_DEVICEW device{};
    device.cb = sizeof(device);

    for (DWORD index = 0; EnumDisplayDevicesW(nullptr, index, &device, 0); index++)
    {
        std::printf("PROBE display %lu \"%ls\" state %lx\n", index, device.DeviceString, device.StateFlags);
    }

    std::fflush(stdout);
}

#endif
