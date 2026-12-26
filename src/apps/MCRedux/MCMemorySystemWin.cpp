// Built without the precompiled header: windows.h and MCCore's Win32 stand-ins can't meet.
#include "MCMemorySystem.h"

#ifdef _WIN32

#include "MCMemoryWalk.h"
#include "MCWinHttp.h"
#include "platform/MCAllocator.h"
#include "platform/MCGpuLimits.h"

#include <SDL3/SDL_log.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

#include <algorithm>
#include <bit>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace
{
    using Microsoft::WRL::ComPtr;

    struct MCKernelCloser
    {
        void operator()(HANDLE handle) const { CloseHandle(handle); }
    };

    /// <summary>A kernel object's handle, closed with it (none: null).</summary>
    using MCKernelHandle = std::unique_ptr<void, MCKernelCloser>;

    /// <summary>
    /// The game's committed private pages that are write-combined: the GPU driver's memory mapped for the CPU, which
    /// private bytes count and DXGI's figures count again (on the A10, 17 Nov: the card's local and non-local use less
    /// 88 MB, all through a run). A walk of the game's own address space, a VirtualQuery a region.
    /// </summary>
    uint64_t MappedGpuBytes()
    {
        uint64_t bytes = 0;
        uintptr_t address = 0;
        MEMORY_BASIC_INFORMATION region{};

        while (VirtualQuery(reinterpret_cast<LPCVOID>(address), &region, sizeof(region)) == sizeof(region))
        {
            if (region.State == MEM_COMMIT && region.Type == MEM_PRIVATE && (region.Protect & PAGE_WRITECOMBINE) != 0)
            {
                bytes += region.RegionSize;
            }

            const uintptr_t next = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;

            if (next <= address)
            {
                break;
            }

            address = next;
        }

        return bytes;
    }

    /// <summary>
    /// What Windows wants available before it says there's plenty: an eighth of the machine's memory, 2.5 GB at most, and
    /// half of that before it says it's low (measured on 26 Dec, as its documents say less: on 8 GB, Windows 10, plenty
    /// from 946 MB and low under 471; on 55 GB, Windows Server 2022, plenty from 2,528 MB and low by 1,212).
    /// </summary>
    constexpr uint64_t PlentyShare = 8;
    constexpr uint64_t MostPlentyMark = uint64_t{2560} << 20;

    /// <summary>
    /// What the art leaves available, of the mark for plenty: a quarter of the way up to it from the mark for low, so what
    /// other programs take from one moment to the next doesn't make memory low. Measured on 26 Dec: halfway up, a PC short
    /// of memory all battle froze one or two times in each of three plays, and never at a quarter.
    /// </summary>
    constexpr uint64_t LeftOfPlentyNumerator = 5;
    constexpr uint64_t LeftOfPlentyDenominator = 8;

    /// <summary>
    /// Windows' answers: its low-memory notification, its high-memory one and neither, as they stand (either missing: the
    /// other alone); and to spare, the memory available (its file cache's among it, given to whoever asks) past a quarter
    /// of the way from its mark for low to its mark for plenty. On the card, DXGI's video memory budget for this
    /// process on the adapter SDL's Vulkan device runs on, against what the process uses there (Vulkan's allocations among
    /// it).
    /// </summary>
    class MCWinMemory final : public MCMemoryRoom::MCSystem
    {
    public:
        MCWinMemory()
            : _Low(CreateMemoryResourceNotification(LowMemoryResourceNotification))
            , _High(CreateMemoryResourceNotification(HighMemoryResourceNotification))
        {
            if (_Low == nullptr || _High == nullptr)
            {
                SDL_Log("HD caches: no memory resource notification (error %lu): the low one alone, or none, is heeded",
                        GetLastError());
            }
        }

        MCMemoryRoom::MCStanding Standing() override
        {
            if (Signalled(_Low.get(), "low").value_or(false))
            {
                return MCMemoryRoom::MCStanding::Low;
            }

            return Signalled(_High.get(), "high").value_or(true) ? MCMemoryRoom::MCStanding::Plenty
                                                                 : MCMemoryRoom::MCStanding::Between;
        }

        std::optional<int64_t> SpareBytes() override
        {
            const std::optional<MEMORYSTATUSEX> memory = Status();

            if (!memory.has_value())
            {
                return std::nullopt;
            }

            const uint64_t plenty = std::min<uint64_t>(memory->ullTotalPhys / PlentyShare, MostPlentyMark);
            const uint64_t left = plenty / LeftOfPlentyDenominator * LeftOfPlentyNumerator;
            return static_cast<int64_t>(memory->ullAvailPhys) - static_cast<int64_t>(left);
        }

        std::optional<uint64_t> AvailableBytes() override
        {
            return Status().transform([](const MEMORYSTATUSEX& memory) -> uint64_t { return memory.ullAvailPhys; });
        }

        std::optional<MCMemoryRoom::MCCard> Card(std::string_view deviceName) override
        {
            if (!_Looked || deviceName != _DeviceName)
            {
                _Looked = true;
                _DeviceName = std::string(deviceName);
                ComPtr<IDXGIAdapter3> found = AdapterNamed(deviceName);
                _OwnBytes = OwnBytesOf(found.Get());
                std::scoped_lock lock(_AdapterLock);
                _Adapter = std::move(found);
            }

            const ComPtr<IDXGIAdapter3> adapter = Adapter();

            if (adapter.Get() == nullptr)
            {
                return std::nullopt;
            }

            // A card that shares the machine's memory has it all in its local segment, and nothing non-local.
            DXGI_QUERY_VIDEO_MEMORY_INFO local{};
            DXGI_QUERY_VIDEO_MEMORY_INFO borrowed{};
            HRESULT result = adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local);

            if (SUCCEEDED(result))
            {
                result = adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &borrowed);
            }

            if (FAILED(result))
            {
                // Asked again at the next reading.
                LogOnce(_QueryLogged, std::format("HD caches: DXGI can't say the video memory of \"{}\" (0x{:08x})",
                                                  _DeviceName, static_cast<uint32_t>(result)));
                return std::nullopt;
            }

            return MCMemoryRoom::MCCard{.Budget = local.Budget,
                                        .Used = local.CurrentUsage,
                                        .SharesMemory = borrowed.Budget == 0,
                                        .OwnBytes = _OwnBytes};
        }

        std::optional<MCMemoryLedger::MCProcessFigures> Process() override
        {
            PROCESS_MEMORY_COUNTERS_EX counters{};
            counters.cb = sizeof(counters);
            MCMemoryLedger::MCProcessFigures figures;

            if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                     sizeof(counters)))
            {
                figures.Footprint = counters.PrivateUsage;
                figures.GpuMapped = _MappedPages.Last();
                figures.Heap = MCHeapCommittedBytes();
            }
            else
            {
                LogOnce(_ProcessLogged,
                        std::format("HD caches: the game's private bytes can't be read (error {})", GetLastError()));
            }

            DXGI_QUERY_VIDEO_MEMORY_INFO local{};
            DXGI_QUERY_VIDEO_MEMORY_INFO borrowed{};

            // The adapter Card found (the renderer's first frame asks for it): until then, none.
            if (const ComPtr<IDXGIAdapter3> adapter = Adapter();
                adapter.Get() != nullptr &&
                SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) &&
                SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &borrowed)))
            {
                figures.GpuLocal = local.CurrentUsage;
                figures.GpuNonLocal = borrowed.CurrentUsage;
            }

            return figures;
        }

    private:
        /// <summary>The machine's memory as it stands, in all and available; none when Windows can't say.</summary>
        std::optional<MEMORYSTATUSEX> Status()
        {
            MEMORYSTATUSEX memory{};
            memory.dwLength = sizeof(memory);

            if (!GlobalMemoryStatusEx(&memory))
            {
                LogOnce(_StatusLogged,
                        std::format("HD caches: the memory available can't be read (error {})", GetLastError()));
                return std::nullopt;
            }

            return memory;
        }

        /// <summary>The adapter found (null: none yet, or none), held while it's asked.</summary>
        ComPtr<IDXGIAdapter3> Adapter()
        {
            std::scoped_lock lock(_AdapterLock);
            return _Adapter;
        }

        /// <summary>
        /// The memory of <paramref name="adapter"/>'s own, as DXGI describes it (its dedicated video memory); none for no
        /// adapter, one that can't be described, or none of its own.
        /// </summary>
        std::optional<uint64_t> OwnBytesOf(IDXGIAdapter1* adapter)
        {
            DXGI_ADAPTER_DESC1 description{};

            if (adapter == nullptr)
            {
                return std::nullopt;
            }

            if (const HRESULT described = adapter->GetDesc1(&description); FAILED(described))
            {
                LogOnce(_DescriptionLogged, std::format("HD caches: DXGI can't describe \"{}\"'s adapter (0x{:08x})",
                                                        _DeviceName, static_cast<uint32_t>(described)));
                return std::nullopt;
            }

            return description.DedicatedVideoMemory > 0 ? std::optional<uint64_t>(description.DedicatedVideoMemory)
                                                        : std::nullopt;
        }

        /// <summary>Logs <paramref name="text"/> unless <paramref name="logged"/> says it was, which it then does.</summary>
        static void LogOnce(bool& logged, const std::string& text)
        {
            if (!logged)
            {
                logged = true;
                SDL_Log("%s", text.c_str());
            }
        }

        /// <summary>Whether the notification <paramref name="handle"/> is set; none when there's none or it can't say.</summary>
        std::optional<bool> Signalled(HANDLE handle, std::string_view which)
        {
            BOOL set = FALSE;

            if (handle == nullptr)
            {
                return std::nullopt;
            }

            if (!QueryMemoryResourceNotification(handle, &set))
            {
                LogOnce(_NotificationLogged,
                        std::format("HD caches: the {} memory notification can't be read (error {})", which,
                                    GetLastError()));
                return std::nullopt;
            }

            return set != FALSE;
        }

        /// <summary>
        /// The adapter SDL's Vulkan device named <paramref name="name"/> runs on: the one of its LUID
        /// (MCGpuLimits::VulkanLuid: Vulkan was asked before SDL's device, never here); else the hardware adapter
        /// DXGI names so (Vulkan's device name and DXGI's description are usually the driver's one name; of two the
        /// same, the one with more memory of its own), else the one SDL's driver picks first, a card with memory of its
        /// own before one sharing the machine's, the one with the most; none without DXGI 1.4 (Windows 10's).
        /// </summary>
        ComPtr<IDXGIAdapter3> AdapterNamed(std::string_view name)
        {
            ComPtr<IDXGIFactory1> factory;

            if (const HRESULT made = CreateDXGIFactory1(IID_PPV_ARGS(&factory)); FAILED(made))
            {
                SDL_Log("HD caches: no DXGI factory (0x%08x): the GPU's frames follow the memory's notifications alone",
                        static_cast<uint32_t>(made));
                return {};
            }

            // The adapter of the Vulkan device's LUID: Vulkan's name and DXGI's description needn't be the same.
            ComPtr<IDXGIFactory4> byLuid;

            if (const auto luid = MCGpuLimits::VulkanLuid(name); !luid)
            {
                SDL_Log("HD caches: %s: the adapter is found by its name", luid.error().c_str());
            }
            else if (SUCCEEDED(factory.As(&byLuid)))
            {
                ComPtr<IDXGIAdapter3> adapter;
                const HRESULT found = byLuid->EnumAdapterByLuid(std::bit_cast<LUID>(*luid), IID_PPV_ARGS(&adapter));

                if (SUCCEEDED(found))
                {
                    return adapter;
                }

                SDL_Log("HD caches: DXGI has no adapter of \"%.*s\"'s LUID (0x%08x): it is found by its name",
                        static_cast<int>(name.size()), name.data(), static_cast<uint32_t>(found));
            }

            ComPtr<IDXGIAdapter1> named;
            ComPtr<IDXGIAdapter1> largest;
            SIZE_T namedMemory = 0;
            SIZE_T largestMemory = 0;
            std::string largestName;

            for (UINT index = 0;; ++index)
            {
                ComPtr<IDXGIAdapter1> adapter;
                const HRESULT found = factory->EnumAdapters1(index, &adapter);

                // Past the last adapter, or DXGI failing: either way no later index answers.
                if (FAILED(found))
                {
                    if (found != DXGI_ERROR_NOT_FOUND)
                    {
                        SDL_Log("HD caches: DXGI's adapter %u can't be listed (0x%08x)", index,
                                static_cast<uint32_t>(found));
                    }

                    break;
                }

                DXGI_ADAPTER_DESC1 description{};

                if (const HRESULT described = adapter->GetDesc1(&description); FAILED(described))
                {
                    SDL_Log("HD caches: DXGI's adapter %u can't be described (0x%08x)", index,
                            static_cast<uint32_t>(described));
                    continue;
                }

                if ((description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
                {
                    continue;
                }

                const SIZE_T memory = description.DedicatedVideoMemory;

                if (MCWinHttp::Narrow(description.Description) == name &&
                    (named.Get() == nullptr || memory > namedMemory))
                {
                    named = adapter;
                    namedMemory = memory;
                }

                if (largest.Get() == nullptr || memory > largestMemory)
                {
                    largest = adapter;
                    largestMemory = memory;
                    largestName = MCWinHttp::Narrow(description.Description);
                }
            }

            if (named.Get() == nullptr && largest.Get() == nullptr)
            {
                SDL_Log("HD caches: DXGI lists no adapter: the GPU's frames follow the memory's notifications alone");
                return {};
            }

            if (named.Get() == nullptr)
            {
                SDL_Log("HD caches: DXGI names no adapter \"%.*s\": reading \"%s\", the one with the most memory",
                        static_cast<int>(name.size()), name.data(), largestName.c_str());
            }

            ComPtr<IDXGIAdapter3> adapter;

            if (const HRESULT cast = (named.Get() != nullptr ? named : largest).As(&adapter); FAILED(cast))
            {
                SDL_Log("HD caches: DXGI can't say an adapter's video memory before Windows 10 (0x%08x)",
                        static_cast<uint32_t>(cast));
                return {};
            }

            return adapter;
        }

        MCKernelHandle _Low;
        MCKernelHandle _High;
        /// <summary>The device looked for (once a name), its adapter's own memory, and its adapter (null: none).</summary>
        bool _Looked = false;
        std::string _DeviceName;
        std::optional<uint64_t> _OwnBytes;
        /// <summary>
        /// The adapter found, under its lock: Card (the renderer's reader) sets it, Process (the frame log's line) reads
        /// it, on threads that needn't be one.
        /// </summary>
        std::mutex _AdapterLock;
        ComPtr<IDXGIAdapter3> _Adapter;
        bool _QueryLogged = false;
        bool _DescriptionLogged = false;
        bool _NotificationLogged = false;
        bool _StatusLogged = false;
        bool _ProcessLogged = false;
        /// <summary>
        /// The GPU's mapped pages (MappedGpuBytes), walked on a thread of their own. Last: its walks stopped before the
        /// rest goes.
        /// </summary>
        MCMemoryWalk _MappedPages{MappedGpuBytes};
    };
}

std::shared_ptr<MCMemoryRoom::MCSystem> MCMakeMemorySystem()
{
    return std::make_shared<MCWinMemory>();
}

std::optional<uint64_t> MCOwnCardBytes()
{
    ComPtr<IDXGIFactory1> factory;

    if (const HRESULT made = CreateDXGIFactory1(IID_PPV_ARGS(&factory)); FAILED(made))
    {
        SDL_Log("Updates: no DXGI factory (0x%08x): the machine's card isn't known", static_cast<uint32_t>(made));
        return std::nullopt;
    }

    uint64_t largest = 0;

    for (UINT index = 0;; ++index)
    {
        ComPtr<IDXGIAdapter1> adapter;

        if (FAILED(factory->EnumAdapters1(index, &adapter)))
        {
            break;
        }

        DXGI_ADAPTER_DESC1 description{};

        if (FAILED(adapter->GetDesc1(&description)) || (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
        {
            continue;
        }

        largest = std::max<uint64_t>(largest, description.DedicatedVideoMemory);
    }

    return largest >= OwnCardLeast ? std::optional(largest) : std::nullopt;
}

#endif
