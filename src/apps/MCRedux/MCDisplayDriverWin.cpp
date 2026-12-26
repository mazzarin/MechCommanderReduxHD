// Built without the precompiled header: windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCDisplayDriver.h"

#ifdef _WIN32

#include <SDL3/SDL_log.h>
#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

#include <cstdint>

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

#endif
