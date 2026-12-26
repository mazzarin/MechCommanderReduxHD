#pragma once

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only (SPEC-menus.md, "How it's built"): what SDL's GPU device can hold that SDL's GPU API doesn't say, for the
/// pictures the game makes at sizes of its own (the remade menus' art, ui/MCRmlArt), and which of the machine's cards
/// it is (MCRedux's MCMemorySystemWin). SDL doesn't hand out its Vulkan device, so it's found again by its name among
/// those Vulkan lists, asked for as the device is made (<see cref="MakeDevice"/>).
/// </summary>
namespace MCGpuLimits
{
    /// <summary>
    /// The longest side of a 2D texture every device of a GPU driver holds: Metal's (SDL's GPU needs an Apple silicon or
    /// Mac2-family GPU, or an A9 or newer: 16384 on each), Direct3D 12's (feature level 11_0), and Vulkan's (its
    /// specification's least <c>maxImageDimension2D</c>, which SDL doesn't check).
    /// </summary>
    inline constexpr int32_t MetalLeast = 16384;
    inline constexpr int32_t Direct3D12Least = 16384;
    inline constexpr int32_t VulkanLeast = 4096;

    /// <summary>A Windows adapter's LUID, as Vulkan and DXGI both name it.</summary>
    using MCLuid = std::array<uint8_t, 8>;

    /// <summary>A device Vulkan lists.</summary>
    struct MCVulkanDevice
    {
        std::string Name;
        /// <summary>Its VkPhysicalDeviceType.</summary>
        uint32_t Type = 0;
        /// <summary>The longest side of a 2D texture it holds (<c>maxImageDimension2D</c>).</summary>
        uint32_t LargestSide = 0;
        /// <summary>None where Vulkan doesn't say (not Windows, or a loader from before Vulkan 1.1).</summary>
        std::optional<MCLuid> Luid;
    };

    /// <summary>Which of Vulkan's devices the game may draw on.</summary>
    enum class MCDevices : uint8_t
    {
        /// <summary>
        /// Port-only (Redux HD): on Linux, graphics cards alone, a virtual machine's with them. Most of its systems install
        /// a Vulkan that draws on the processor (Mesa's llvmpipe), which SDL takes where there's no card: the game would
        /// draw HD art on it, far slower than its own renderer draws the original's, which a PC without Vulkan gets. On
        /// Windows and the Mac, SDL's choice, as Any.
        /// </summary>
        Cards,
        /// <summary>SDL's choice, the processor too: for the tests, on a machine without a card.</summary>
        Any,
    };

    /// <summary>
    /// Why <paramref name="device"/> is no graphics card (<see cref="MCDevices::Cards"/>), as SDL counts them; empty for
    /// one: discrete, integrated or a virtual machine's.
    /// </summary>
    std::string_view WhyNotCard(const MCVulkanDevice& device);

    /// <summary>
    /// SDL's GPU device of <paramref name="driver"/>, drawing with shaders of <paramref name="format"/>, among
    /// <paramref name="devices"/>; none when it can't be made (SDL_GetError says why, and the log which was turned down).
    /// The game makes its device here alone.
    ///
    /// Port fix (crashes as the game closed, reported from 0.9.2 on): Vulkan is asked for its devices first, once for
    /// the game's life, when it's the driver SDL will try. The answer needs a Vulkan instance of the game's own, and
    /// one made after SDL's can crash the game. Where an overlay's Vulkan layer keeps vkDestroyInstance from Vulkan's
    /// loader, the loader frees the instance but leaves it first in its list, and reads it at the next
    /// vkDestroySurfaceKHR (the game closing) or vkCreateSwapchainKHR (a new window size). One made before SDL's is
    /// behind SDL's in that list, where the loader's search doesn't get to, as is the instance SDL itself makes and
    /// drops first.
    /// </summary>
    std::shared_ptr<SDL_GPUDevice> MakeDevice(SDL_GPUShaderFormat format, const char* driver, MCDevices devices);

    /// <summary>
    /// The longest side of a 2D texture <paramref name="device"/> holds: its driver's least for Metal and Direct3D 12;
    /// on Vulkan the device's own (<see cref="VulkanLargestSide"/>), or Vulkan's least when Vulkan can't say; logged.
    /// </summary>
    int32_t LargestTextureSide(SDL_GPUDevice& device);

    /// <summary>
    /// The longest side of a 2D texture of the Vulkan device <paramref name="name"/> (as SDL's GPU names its device),
    /// the least when several have the name. Why not when Vulkan couldn't say as the device was made, or wasn't asked:
    /// it's never asked here (<see cref="MakeDevice"/>).
    /// </summary>
    std::expected<int32_t, std::string> VulkanLargestSide(std::string_view name);

    /// <summary>
    /// The LUID of the Vulkan device SDL's GPU device named <paramref name="name"/> runs on: of the devices of that
    /// name with one, the first of the best type, as SDL picks among devices it can use (VULKAN_INTERNAL_GetDeviceRank:
    /// a later device of a type ranks below the first's type and memory). Two devices of one name SDL can't both use
    /// would be told apart wrongly. Why not as <see cref="VulkanLargestSide"/>.
    /// </summary>
    std::expected<MCLuid, std::string> VulkanLuid(std::string_view name);

    /// <summary>
    /// <see cref="VulkanLargestSide"/> and <see cref="VulkanLuid"/> among <paramref name="devices"/>.
    /// </summary>
    std::expected<int32_t, std::string> LargestSideAmong(std::span<const MCVulkanDevice> devices,
                                                         std::string_view name);
    std::expected<MCLuid, std::string> LuidAmong(std::span<const MCVulkanDevice> devices, std::string_view name);

    /// <summary>
    /// How many Vulkan instances the game has made itself, for the tests: in all, and by the moment SDL was last asked
    /// for a device (<see cref="MakeDevice"/>). One made after that moment is the crash's.
    /// </summary>
    int32_t VulkanInstancesMade();
    int32_t VulkanInstancesBeforeDevice();
}
