// From Lukas-tek-no-logic's Linux build, pull request 7. Built without the precompiled header, as the other platforms'
// backends.
#include "MCMemorySystem.h"
#include "MCMemoryWalk.h"
#include "platform/MCAllocator.h"
#include "platform/MCNeverDestroyed.h"

#include <SDL3/SDL_log.h>

// The loader's functions are asked of it, never linked.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    constexpr uint64_t BytesPerKb = 1024;
    /// <summary>
    /// How often the memory available is read: well within the art's step while it's low (MCMemoryRoom::LowStepInterval),
    /// so a step never goes by a figure from before the last one's memory was let go of.
    /// </summary>
    constexpr std::chrono::milliseconds MemoryReadInterval{50};
    /// <summary>The name mimalloc gives the heap's regions (its unix_mmap_prim), where the kernel keeps names.</summary>
    constexpr std::string_view HeapRegion = "[anon:mimalloc]";

    /// <summary>The kB of <paramref name="line"/>, in bytes, when it's <paramref name="field"/>'s ("MemTotal:").</summary>
    std::optional<uint64_t> FieldBytes(std::string_view line, std::string_view field)
    {
        if (!line.starts_with(field))
        {
            return std::nullopt;
        }

        line.remove_prefix(field.size());
        line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
        uint64_t kilobytes = 0;
        return std::from_chars(line.data(), line.data() + line.size(), kilobytes).ec == std::errc()
                   ? std::optional(kilobytes * BytesPerKb)
                   : std::nullopt;
    }

    /// <summary>The bytes of the game's own memory, in RAM and swapped out (0 when the system can't say).</summary>
    uint64_t OwnBytes()
    {
        std::ifstream status("/proc/self/status");
        uint64_t bytes = 0;

        for (std::string line; std::getline(status, line);)
        {
            bytes += FieldBytes(line, "RssAnon:").value_or(0) + FieldBytes(line, "VmSwap:").value_or(0);
        }

        return bytes;
    }

    /// <summary>
    /// The heap's pages, in RAM and swapped out: its regions, by their name. A kernel that keeps no names says
    /// nothing of them: then what mimalloc counts as committed, as far as the game holds it.
    /// </summary>
    uint64_t HeapBytes()
    {
        std::ifstream regions("/proc/self/smaps");
        uint64_t bytes = 0;
        bool named = false;
        bool heap = false;

        for (std::string line; std::getline(regions, line);)
        {
            // A region's first line starts with its addresses, in lower-case hexadecimal; its fields with a capital.
            if (!line.empty() && (line.front() < 'A' || line.front() > 'Z'))
            {
                heap = line.ends_with(HeapRegion);
                named = named || heap;
            }
            else if (heap)
            {
                bytes += FieldBytes(line, "Anonymous:").value_or(0) + FieldBytes(line, "Swap:").value_or(0);
            }
        }

        return named ? bytes : std::min(MCHeapCommittedBytes(), OwnBytes());
    }

    /// <summary>SDL's rank of a Vulkan device's type, as it picks the device for high performance (MCMemorySystemWin.cpp).</summary>
    constexpr std::array<uint32_t, 5> VulkanTypeRanks{0, 3, 4, 2, 1};

    /// <summary>
    /// The computer's graphics cards, through a Vulkan instance of the game's own: SDL doesn't hand out its device, so
    /// it's found again by its name. Made once and never destroyed (<see cref="Cards"/>): where an overlay's layer keeps
    /// vkDestroyInstance from Vulkan's loader, one destroyed after SDL's device is made crashes the game as it closes
    /// (platform/MCGpuLimits.h).
    /// </summary>
    class MCCards
    {
    public:
        MCCards()
        {
            // Vulkan's loader held by a handle of its own, not SDL's: SDL lets go of its own as its video ends, which
            // these cards outlive.
            void* const loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);

            if (loader == nullptr)
            {
                SDL_Log("HD caches: no Vulkan loader (%s): nothing says what the card gives", dlerror());
                return;
            }

            const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(loader, "vkGetInstanceProcAddr"));

            if (getProc == nullptr)
            {
                SDL_Log("HD caches: Vulkan's loader has no vkGetInstanceProcAddr: nothing says what the card gives");
                return;
            }

            const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(getProc(nullptr, "vkCreateInstance"));
            VkApplicationInfo application{};
            application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
            application.apiVersion = VK_API_VERSION_1_1;
            VkInstanceCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
            info.pApplicationInfo = &application;

            if (createInstance == nullptr || createInstance(&info, nullptr, &_Instance) != VK_SUCCESS)
            {
                _Instance = VK_NULL_HANDLE;
                SDL_Log("HD caches: no Vulkan instance: nothing says what the card gives");
                return;
            }

            _Memory = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(
                getProc(_Instance, "vkGetPhysicalDeviceMemoryProperties2"));
            const auto enumerate =
                reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(getProc(_Instance, "vkEnumeratePhysicalDevices"));
            const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
                getProc(_Instance, "vkGetPhysicalDeviceProperties"));
            const auto extensions = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
                getProc(_Instance, "vkEnumerateDeviceExtensionProperties"));
            uint32_t count = 0;

            if (enumerate == nullptr || properties == nullptr || extensions == nullptr || _Memory == nullptr ||
                enumerate(_Instance, &count, nullptr) != VK_SUCCESS)
            {
                SDL_Log("HD caches: Vulkan can't list its devices: nothing says what the card gives");
                return;
            }

            std::vector<VkPhysicalDevice> devices(count);

            if (enumerate(_Instance, &count, devices.data()) < VK_SUCCESS)
            {
                SDL_Log("HD caches: Vulkan didn't list its devices: nothing says what the card gives");
                return;
            }

            devices.resize(count);

            for (VkPhysicalDevice device : devices)
            {
                VkPhysicalDeviceProperties described{};
                properties(device, &described);
                // One that can't list its extensions has none, and so says no budget.
                uint32_t extensionCount = 0;
                std::vector<VkExtensionProperties> listed;

                if (extensions(device, nullptr, &extensionCount, nullptr) == VK_SUCCESS)
                {
                    listed.resize(extensionCount);
                    extensions(device, nullptr, &extensionCount, listed.data());
                }

                _Devices.push_back({.Device = device,
                                    .Name = described.deviceName,
                                    .Type = described.deviceType,
                                    .SaysBudget = std::ranges::any_of(listed,
                                                                      [](const VkExtensionProperties& extension)
                                                                      {
                                                                          return std::string_view(
                                                                                     extension.extensionName) ==
                                                                                 VK_EXT_MEMORY_BUDGET_EXTENSION_NAME;
                                                                      })});
            }
        }

        MCCards(const MCCards&) = delete;
        MCCards& operator=(const MCCards&) = delete;

        /// <summary>
        /// The card named so, as its driver says it now: its own memory's budget for the game and the game's use there
        /// (VK_EXT_memory_budget), or none when it says neither. Of several of one name, the first of the best type, as
        /// SDL picks. None for the processor drawing in a card's place (Mesa's llvmpipe), as Windows says none of one: its
        /// use is the whole computer's, not the game's.
        /// </summary>
        std::optional<MCMemoryRoom::MCCard> Card(std::string_view name) const
        {
            const MCDevice* found = nullptr;

            for (const MCDevice& device : _Devices)
            {
                if (device.Name == name && (found == nullptr || Rank(device) > Rank(*found)))
                {
                    found = &device;
                }
            }

            if (found == nullptr || !found->SaysBudget || found->Type == VK_PHYSICAL_DEVICE_TYPE_CPU)
            {
                return std::nullopt;
            }

            VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
            budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
            const VkPhysicalDeviceMemoryProperties memory = Memory(*found, &budget);
            MCMemoryRoom::MCCard card{.SharesMemory = found->Type != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU};
            uint64_t own = 0;

            for (uint32_t heap = 0; heap < memory.memoryHeapCount; heap++)
            {
                if ((memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0)
                {
                    card.Budget += budget.heapBudget[heap];
                    card.Used += budget.heapUsage[heap];
                    own += memory.memoryHeaps[heap].size;
                }
            }

            // An integrated chip's heaps are the machine's memory under another name: none of it its own.
            if (!card.SharesMemory)
            {
                card.OwnBytes = own;
            }

            return card;
        }

        /// <summary>The largest memory of a card of its own (0: none).</summary>
        uint64_t LargestOwn() const
        {
            uint64_t largest = 0;

            for (const MCDevice& device : _Devices)
            {
                if (device.Type != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
                {
                    continue;
                }

                const VkPhysicalDeviceMemoryProperties memory = Memory(device, nullptr);
                uint64_t own = 0;

                for (uint32_t heap = 0; heap < memory.memoryHeapCount; heap++)
                {
                    own += (memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0
                               ? memory.memoryHeaps[heap].size
                               : 0;
                }

                largest = std::max(largest, own);
            }

            return largest;
        }

    private:
        struct MCDevice
        {
            VkPhysicalDevice Device = VK_NULL_HANDLE;
            std::string Name;
            VkPhysicalDeviceType Type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
            bool SaysBudget = false;
        };

        static uint32_t Rank(const MCDevice& device)
        {
            const auto type = static_cast<size_t>(device.Type);
            return type < VulkanTypeRanks.size() ? VulkanTypeRanks[type] : 0;
        }

        VkPhysicalDeviceMemoryProperties Memory(const MCDevice& device, void* next) const
        {
            VkPhysicalDeviceMemoryProperties2 memory{};
            memory.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
            memory.pNext = next;
            _Memory(device.Device, &memory);
            return memory.memoryProperties;
        }

        VkInstance _Instance = VK_NULL_HANDLE;
        PFN_vkGetPhysicalDeviceMemoryProperties2 _Memory = nullptr;
        std::vector<MCDevice> _Devices;
    };

    /// <summary>The cards, made as they're first asked of: at the start, or by a renderer that draws on one.</summary>
    const MCCards& Cards()
    {
        static MCNeverDestroyed<MCCards> cards;
        return *cards;
    }

    /// <summary>
    /// Linux's answers: how memory stands and what there is to spare by the memory available (/proc/meminfo's
    /// MemAvailable, the kernel's own estimate of what programs can take without swapping) against Windows' marks, and on
    /// the card its Vulkan driver's budget for the game and the game's use there.
    /// </summary>
    class MCLinuxMemory final : public MCMemoryRoom::MCSystem
    {
    public:
        // A system that can't say has plenty.
        MCMemoryRoom::MCStanding Standing() override
        {
            const std::optional<MCMemory> memory = Memory();
            return memory.has_value() ? MCMemoryMarks::Of(memory->Total).Standing(memory->Available)
                                      : MCMemoryRoom::MCStanding::Plenty;
        }

        std::optional<int64_t> SpareBytes() override
        {
            return Memory().transform([](const MCMemory& memory)
                                      { return MCMemoryMarks::Of(memory.Total).Spare(memory.Available); });
        }

        std::optional<uint64_t> AvailableBytes() override
        {
            return Memory().transform([](const MCMemory& memory) { return memory.Available; });
        }

        std::optional<MCMemoryRoom::MCCard> Card(std::string_view deviceName) override
        {
            return Cards().Card(deviceName);
        }

        /// <summary>
        /// The game's own memory (its anonymous pages, in RAM or swapped out), and the heap's share of it, its regions
        /// walked on a thread of their own. The card's memory is in neither.
        /// </summary>
        std::optional<MCMemoryLedger::MCProcessFigures> Process() override
        {
            const uint64_t bytes = OwnBytes();
            return bytes != 0
                       ? std::optional(MCMemoryLedger::MCProcessFigures{.Footprint = bytes, .Heap = _HeapPages.Last()})
                       : std::nullopt;
        }

    private:
        /// <summary>The machine's memory, in all and available.</summary>
        struct MCMemory
        {
            uint64_t Total = 0;
            uint64_t Available = 0;
        };

        /// <summary>The machine's memory as last read (MemoryReadInterval); none when the system can't say.</summary>
        std::optional<MCMemory> Memory()
        {
            std::scoped_lock lock(_MemoryLock);
            const auto now = std::chrono::steady_clock::now();

            if (_NextRead.has_value() && now < *_NextRead)
            {
                return _Memory;
            }

            _NextRead = now + MemoryReadInterval;
            std::ifstream meminfo("/proc/meminfo");
            std::optional<uint64_t> total;
            std::optional<uint64_t> available;

            for (std::string line; (!total.has_value() || !available.has_value()) && std::getline(meminfo, line);)
            {
                total = total.has_value() ? total : FieldBytes(line, "MemTotal:");
                available = available.has_value() ? available : FieldBytes(line, "MemAvailable:");
            }

            _Memory = total.has_value() && available.has_value()
                          ? std::optional(MCMemory{.Total = *total, .Available = *available})
                          : std::nullopt;
            return _Memory;
        }

        /// <summary>Keeps the reading: the renderer's reader asks each frame, the reports' on a thread that needn't be its.</summary>
        std::mutex _MemoryLock;
        std::optional<std::chrono::steady_clock::time_point> _NextRead;
        std::optional<MCMemory> _Memory;
        /// <summary>The heap's pages (HeapBytes), walked on a thread of their own.</summary>
        MCMemoryWalk _HeapPages{HeapBytes};
    };
}

std::shared_ptr<MCMemoryRoom::MCSystem> MCMakeMemorySystem()
{
    return std::make_shared<MCLinuxMemory>();
}

std::optional<uint64_t> MCOwnCardBytes()
{
    const uint64_t bytes = Cards().LargestOwn();
    return bytes >= OwnCardLeast ? std::optional(bytes) : std::nullopt;
}
