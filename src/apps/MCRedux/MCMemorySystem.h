#pragma once

#include "platform/MCMemoryRoom.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>

// Port-only (the personal build): what this platform says the HD art frames may take (platform/MCMemoryRoom.h): the
// Mac's (MCMemorySystemMac.mm: the system's memory pressure, Metal's working set on the device SDL draws with),
// Windows' (MCMemorySystemWin.cpp: the system's memory notifications, DXGI's video memory budget on the adapter SDL's
// Vulkan device runs on) or Linux's (MCMemorySystemLinux.cpp: the kernel's figure of the memory available, that Vulkan
// device's own budget).

/// <summary>This platform's system, for MCMemoryRoom::SetSystem.</summary>
std::shared_ptr<MCMemoryRoom::MCSystem> MCMakeMemorySystem();

/// <summary>
/// The memory available at which Windows says there's plenty, and under which it says it's low: an eighth of the machine's
/// memory, 2.5 GB at most, and half of that (measured on 26 Dec, as its documents say less: on 8 GB, Windows 10, plenty
/// from 946 MB and low under 471; on 55 GB, Windows Server 2022, plenty from 2,528 MB and low by 1,212). Linux, which has
/// no marks of its own, is held to the same.
/// </summary>
struct MCMemoryMarks
{
    static constexpr uint64_t PlentyShare = 8;
    static constexpr uint64_t MostPlenty = uint64_t{2560} << 20;

    uint64_t Plenty = 0;
    uint64_t Low = 0;

    static constexpr MCMemoryMarks Of(uint64_t machineBytes)
    {
        const uint64_t plenty = std::min(machineBytes / PlentyShare, MostPlenty);
        return {.Plenty = plenty, .Low = plenty / 2};
    }

    /// <summary>How memory stands by the marks, <paramref name="available"/> bytes of it available.</summary>
    constexpr MCMemoryRoom::MCStanding Standing(uint64_t available) const
    {
        return available < Low       ? MCMemoryRoom::MCStanding::Low
               : available >= Plenty ? MCMemoryRoom::MCStanding::Plenty
                                     : MCMemoryRoom::MCStanding::Between;
    }

    /// <summary>
    /// What the art may take more (under 0: should give back), so as to leave a quarter of the way up from the mark for
    /// low to the one for plenty: what other programs take from one moment to the next then doesn't make memory low.
    /// Measured on 26 Dec: halfway up, a PC short of memory all battle froze one or two times in each of three plays, and
    /// never at a quarter.
    /// </summary>
    constexpr int64_t Spare(uint64_t available) const
    {
        constexpr uint64_t Quarter = 4;
        return static_cast<int64_t>(available) - static_cast<int64_t>(Low + (Plenty - Low) / Quarter);
    }
};

/// <summary>The least a GPU's own memory is to count as a card of its own (integrated graphics report less).</summary>
inline constexpr uint64_t OwnCardLeast = uint64_t{1} << 30;

/// <summary>
/// The memory of the machine's graphics card, one of its own, for the HD art it takes by default
/// (MCContentUpdater::MCMachine): Windows' largest hardware adapter's own memory by DXGI, Linux's largest card's by
/// Vulkan, the Mac's GPU's working set when it doesn't share the machine's memory; none when the GPU shares the machine's (Apple silicon, integrated
/// graphics: under OwnCardLeast of its own), or nothing says.
/// </summary>
std::optional<uint64_t> MCOwnCardBytes();
