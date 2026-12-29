#include "stdafx.h"
#include "platform/MCGpuLimits.h"
#include "platform/MCSdlHandle.h"

// Vulkan's types alone (SDL's copy of Khronos' headers), its functions looked up from the loader SDL's GPU uses.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <SDL3/SDL_vulkan.h>

namespace
{
    constexpr std::string_view MetalDriver = "metal";
    constexpr std::string_view Direct3D12Driver = "direct3d12";
    constexpr std::string_view VulkanDriver = "vulkan";
    constexpr std::string_view NotListed = "Vulkan's devices can't be listed";
    constexpr std::string_view NotAsked = "Vulkan wasn't asked before SDL's device";
    constexpr double MsPerSecond = 1000.0;

    /// <summary>SDL's Vulkan loader held (SDL_Vulkan_LoadLibrary, which SDL's GPU holds too) until this goes.</summary>
    struct MCHeldLoader
    {
        MCHeldLoader() = default;
        ~MCHeldLoader() { SDL_Vulkan_UnloadLibrary(); }
        MCHeldLoader(const MCHeldLoader&) = delete;
        MCHeldLoader& operator=(const MCHeldLoader&) = delete;
    };

    /// <summary>A Vulkan instance of the game's own, destroyed with this (nothing without its destroy function).</summary>
    struct MCHeldInstance
    {
        VkInstance Instance = VK_NULL_HANDLE;
        PFN_vkDestroyInstance Destroy = nullptr;

        ~MCHeldInstance()
        {
            if (Destroy != nullptr)
            {
                Destroy(Instance, nullptr);
            }
        }
    };

    template <typename Function>
    Function Lookup(PFN_vkGetInstanceProcAddr getProc, VkInstance instance, const char* name)
    {
        return reinterpret_cast<Function>(getProc(instance, name));
    }

    /// <summary>Whether Vulkan's loader offers the instance extension <paramref name="name"/>.</summary>
    bool HasInstanceExtension(PFN_vkGetInstanceProcAddr getProc, std::string_view name)
    {
        const auto enumerate = Lookup<PFN_vkEnumerateInstanceExtensionProperties>(
            getProc, VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
        uint32_t count = 0;

        if (enumerate == nullptr || enumerate(nullptr, &count, nullptr) != VK_SUCCESS)
        {
            return false;
        }

        std::vector<VkExtensionProperties> extensions(count);

        if (enumerate(nullptr, &count, extensions.data()) != VK_SUCCESS)
        {
            return false;
        }

        return std::ranges::any_of(extensions, [&](const VkExtensionProperties& extension)
                                   { return std::string_view(extension.extensionName) == name; });
    }

    /// <summary>
    /// SDL's rank of a Vulkan device's type, as it picks the device for high performance (SDL_gpu_vulkan.c's
    /// DEVICE_PRIORITY_HIGHPERFORMANCE, by VkPhysicalDeviceType).
    /// </summary>
    constexpr std::array<uint32_t, 5> VulkanTypeRanks{0, 3, 4, 2, 1};

    using MCVulkanDevices = std::expected<std::vector<MCGpuLimits::MCVulkanDevice>, std::string>;

    std::atomic<int32_t> InstancesMade = 0;
    std::atomic<int32_t> InstancesBeforeDevice = 0;

    /// <summary>
    /// The devices Vulkan lists, read through an instance of the game's own on SDL's loader, with portability drivers
    /// listed as SDL lists them. Why not when Vulkan can't say.
    /// </summary>
    MCVulkanDevices ListVulkanDevices()
    {
        if (!SDL_Vulkan_LoadLibrary(nullptr))
        {
            return std::unexpected(std::format("no Vulkan loader: {}", SDL_GetError()));
        }

        const MCHeldLoader held;
        const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        const auto createInstance =
            getProc != nullptr ? Lookup<PFN_vkCreateInstance>(getProc, VK_NULL_HANDLE, "vkCreateInstance") : nullptr;

        if (createInstance == nullptr)
        {
            return std::unexpected("the Vulkan loader has no vkCreateInstance");
        }

        // The LUIDs need Vulkan 1.1's properties: a loader from before it has no vkEnumerateInstanceVersion, and
        // refuses an instance of 1.1.
        const bool saysLuids =
            Lookup<PFN_vkEnumerateInstanceVersion>(getProc, VK_NULL_HANDLE, "vkEnumerateInstanceVersion") != nullptr;
        const bool portability = HasInstanceExtension(getProc, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        const char* const portabilityName = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
        VkApplicationInfo application{};
        application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        application.apiVersion = saysLuids ? VK_API_VERSION_1_1 : VK_API_VERSION_1_0;
        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &application;

        if (portability)
        {
            info.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
            info.enabledExtensionCount = 1;
            info.ppEnabledExtensionNames = &portabilityName;
        }

        VkInstance instance = VK_NULL_HANDLE;

        if (const VkResult made = createInstance(&info, nullptr, &instance); made != VK_SUCCESS)
        {
            return std::unexpected(std::format("no Vulkan instance ({})", static_cast<int>(made)));
        }

        ++InstancesMade;
        const MCHeldInstance owned{instance, Lookup<PFN_vkDestroyInstance>(getProc, instance, "vkDestroyInstance")};
        const auto enumerate = Lookup<PFN_vkEnumeratePhysicalDevices>(getProc, instance, "vkEnumeratePhysicalDevices");
        const auto properties =
            Lookup<PFN_vkGetPhysicalDeviceProperties>(getProc, instance, "vkGetPhysicalDeviceProperties");
        const auto properties2 =
            saysLuids ? Lookup<PFN_vkGetPhysicalDeviceProperties2>(getProc, instance, "vkGetPhysicalDeviceProperties2")
                      : nullptr;
        uint32_t count = 0;

        if (enumerate == nullptr || properties == nullptr || enumerate(instance, &count, nullptr) != VK_SUCCESS)
        {
            return std::unexpected(std::string(NotListed));
        }

        std::vector<MCGpuLimits::MCVulkanDevice> devices;

        // Asked again with no room, Vulkan would count them again.
        if (count == 0)
        {
            return devices;
        }

        std::vector<VkPhysicalDevice> listed(count);

        // A part of them (VK_INCOMPLETE: one more since the count) is no answer: the one left out may hold less.
        if (enumerate(instance, &count, listed.data()) != VK_SUCCESS)
        {
            return std::unexpected(std::string(NotListed));
        }

        listed.resize(count);

        for (VkPhysicalDevice device : listed)
        {
            VkPhysicalDeviceProperties described{};
            properties(device, &described);
            MCGpuLimits::MCVulkanDevice& kept =
                devices.emplace_back(MCGpuLimits::MCVulkanDevice{.Name = described.deviceName,
                                                                 .Type = static_cast<uint32_t>(described.deviceType),
                                                                 .LargestSide = described.limits.maxImageDimension2D});

            // The device has to be of Vulkan 1.1 too, not the loader alone.
            if (properties2 == nullptr || described.apiVersion < VK_API_VERSION_1_1)
            {
                continue;
            }

            VkPhysicalDeviceIDProperties id{};
            id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
            VkPhysicalDeviceProperties2 more{};
            more.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
            more.pNext = &id;
            properties2(device, &more);

            if (id.deviceLUIDValid != VK_FALSE)
            {
                static_assert(sizeof(MCGpuLimits::MCLuid) == VK_LUID_SIZE);
                kept.Luid = std::to_array(id.deviceLUID);
            }
        }

        return devices;
    }

    /// <summary>What Vulkan answered, kept for the game's life; before it's asked, that it wasn't.</summary>
    struct MCVulkanAnswer
    {
        std::mutex Lock;
        bool Asked = false;
        MCVulkanDevices Devices = std::unexpected(std::string(NotAsked));
    };

    MCVulkanAnswer Answer;

    /// <summary>
    /// Whether SDL will try Vulkan for a device of <paramref name="driver"/> that draws with shaders of
    /// <paramref name="format"/>: it refuses one without Vulkan's (SPIR-V) before it loads Vulkan, and the driver its
    /// hint names (the environment's SDL_GPU_DRIVER) comes before the one asked for, in any case of letters
    /// (SDL_gpu.c's SDL_GPUSelectBackend). A player who names another to get round a broken Vulkan driver isn't given
    /// Vulkan's all the same.
    /// </summary>
    bool SdlTriesVulkan(SDL_GPUShaderFormat format, const char* driver)
    {
        if ((format & SDL_GPU_SHADERFORMAT_SPIRV) == 0)
        {
            return false;
        }

        const char* const hint = SDL_GetHint(SDL_HINT_GPU_DRIVER);
        return SDL_strcasecmp(hint != nullptr ? hint : driver, VulkanDriver.data()) == 0;
    }

    /// <summary>
    /// Asks Vulkan for its devices, the first time SDL is about to try it: the only place the game makes a Vulkan
    /// instance (<see cref="MCGpuLimits::MakeDevice"/> says why it's before SDL's device). Never asked again, whatever
    /// it answered.
    /// </summary>
    void AskVulkanBeforeDevice(SDL_GPUShaderFormat format, const char* driver)
    {
        const std::scoped_lock lock(Answer.Lock);

        if (Answer.Asked || !SdlTriesVulkan(format, driver))
        {
            return;
        }

        const uint64_t start = SDL_GetPerformanceCounter();
        Answer.Asked = true;
        Answer.Devices = ListVulkanDevices();

        if (Answer.Devices)
        {
            const double ms = static_cast<double>(SDL_GetPerformanceCounter() - start) * MsPerSecond /
                              static_cast<double>(SDL_GetPerformanceFrequency());
            SDL_Log("GPU: Vulkan lists %zu devices (asked in %.1f ms)", Answer.Devices->size(), ms);
        }
    }

#if defined(__linux__)
    /// <summary>
    /// SDL's device of <paramref name="driver"/> on a graphics card, as SDL_CreateGPUDevice makes one on any; none, with
    /// those turned down in the log, where Vulkan lists no card.
    /// </summary>
    SDL_GPUDevice* MakeOnCard(SDL_GPUShaderFormat format, const char* driver)
    {
        const SDL_PropertiesID asked = SDL_CreateProperties();
        // Vulkan's shaders: the only ones a driver of SDL's on Linux draws with.
        SDL_SetBooleanProperty(asked, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN,
                               (format & SDL_GPU_SHADERFORMAT_SPIRV) != 0);
        SDL_SetBooleanProperty(asked, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);
        SDL_SetStringProperty(asked, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, driver);
        SDL_SetBooleanProperty(asked, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN, true);
        SDL_GPUDevice* const device = SDL_CreateGPUDeviceWithProperties(asked);
        SDL_DestroyProperties(asked);
        const std::scoped_lock lock(Answer.Lock);

        if (device == nullptr && Answer.Devices)
        {
            for (const MCGpuLimits::MCVulkanDevice& listed : *Answer.Devices)
            {
                if (const std::string_view why = MCGpuLimits::WhyNotCard(listed); !why.empty())
                {
                    SDL_Log("GPU: Vulkan's %s turned down: %s", listed.Name.c_str(), why.data());
                }
            }
        }

        return device;
    }
#endif
}

namespace MCGpuLimits
{
    std::string_view WhyNotCard(const MCVulkanDevice& device)
    {
        switch (device.Type)
        {
            case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
                return {};
            case VK_PHYSICAL_DEVICE_TYPE_CPU:
                return "it draws on the processor";
            default:
                return "it isn't said to be a graphics card";
        }
    }

    std::shared_ptr<SDL_GPUDevice> MakeDevice(SDL_GPUShaderFormat format, const char* driver,
                                              [[maybe_unused]] MCDevices devices)
    {
        AskVulkanBeforeDevice(format, driver);
        InstancesBeforeDevice = InstancesMade.load();
#if defined(__linux__)
        SDL_GPUDevice* const device =
            devices == MCDevices::Cards ? MakeOnCard(format, driver) : SDL_CreateGPUDevice(format, false, driver);
#else
        SDL_GPUDevice* const device = SDL_CreateGPUDevice(format, false, driver);
#endif

        // Truly empty when there's none: one holding a null would end it as it goes, over SDL's error saying why.
        return device != nullptr ? std::shared_ptr<SDL_GPUDevice>(device, MCSdlDeleter{}) : nullptr;
    }

    int32_t VulkanInstancesMade()
    {
        return InstancesMade;
    }

    int32_t VulkanInstancesBeforeDevice()
    {
        return InstancesBeforeDevice;
    }

    std::expected<int32_t, std::string> LargestSideAmong(std::span<const MCVulkanDevice> devices, std::string_view name)
    {
        std::optional<uint32_t> largest;

        for (const MCVulkanDevice& device : devices)
        {
            if (device.Name == name)
            {
                largest = std::min(largest.value_or(device.LargestSide), device.LargestSide);
            }
        }

        if (!largest.has_value())
        {
            return std::unexpected(std::format("Vulkan lists no device \"{}\" among its {}", name, devices.size()));
        }

        return static_cast<int32_t>(std::min<uint32_t>(*largest, std::numeric_limits<int32_t>::max()));
    }

    std::expected<MCLuid, std::string> LuidAmong(std::span<const MCVulkanDevice> devices, std::string_view name)
    {
        std::optional<MCLuid> found;
        uint32_t foundRank = 0;

        for (const MCVulkanDevice& device : devices)
        {
            if (device.Name != name || !device.Luid.has_value())
            {
                continue;
            }

            const uint32_t rank = device.Type < VulkanTypeRanks.size() ? VulkanTypeRanks[device.Type] : 0;

            if (!found.has_value() || rank > foundRank)
            {
                found = device.Luid;
                foundRank = rank;
            }
        }

        if (!found.has_value())
        {
            return std::unexpected(std::format("Vulkan names no device \"{}\" with a LUID", name));
        }

        return *found;
    }

    std::expected<int32_t, std::string> VulkanLargestSide(std::string_view name)
    {
        const std::scoped_lock lock(Answer.Lock);
        return Answer.Devices.and_then([&](const std::vector<MCVulkanDevice>& devices)
                                       { return LargestSideAmong(devices, name); });
    }

    std::expected<MCLuid, std::string> VulkanLuid(std::string_view name)
    {
        const std::scoped_lock lock(Answer.Lock);
        return Answer.Devices.and_then([&](const std::vector<MCVulkanDevice>& devices)
                                       { return LuidAmong(devices, name); });
    }

    int32_t LargestTextureSide(SDL_GPUDevice& device)
    {
        const char* const driverName = SDL_GetGPUDeviceDriver(&device);
        const std::string_view driver = driverName != nullptr ? driverName : "";

        if (driver == MetalDriver)
        {
            return MetalLeast;
        }

        if (driver == Direct3D12Driver)
        {
            return Direct3D12Least;
        }

        const char* const deviceName =
            SDL_GetStringProperty(SDL_GetGPUDeviceProperties(&device), SDL_PROP_GPU_DEVICE_NAME_STRING, "");

        if (driver != VulkanDriver)
        {
            SDL_Log("GPU: driver \"%.*s\" (%s) unknown: its textures taken as at most %d a side",
                    static_cast<int>(driver.size()), driver.data(), deviceName, VulkanLeast);
            return VulkanLeast;
        }

        const std::expected<int32_t, std::string> largest = VulkanLargestSide(deviceName);

        if (!largest)
        {
            SDL_Log("GPU: the largest texture of Vulkan's %s unknown (%s): taken as Vulkan's least, %d a side",
                    deviceName, largest.error().c_str(), VulkanLeast);
            return VulkanLeast;
        }

        SDL_Log("GPU: Vulkan's %s holds textures up to %d a side", deviceName, *largest);
        return *largest;
    }
}
