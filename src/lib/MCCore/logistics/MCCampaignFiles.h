#pragma once

// Port-only (Redux HD): the game's own files of a campaign a player added (logistics/MCAddedMaps.h), which its package
// doesn't have: the game makes them of what the package says, by the names 1998's campaigns go by. They're there while
// the campaign plays, over the game's own (main/MCFanCampaign.h). Only the standard library and other files as plain,
// as MCAddedMaps, which puts them beside the unpacked missions.

#include "logistics/MCMapPackage.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MCCampaignFiles
{
    /// <summary>A file by its path in the campaign's folder, and its text.</summary>
    struct MCTextFile
    {
        std::string_view Path;
        std::string Text;
    };

    /// <summary>
    /// The files made of campaign <paramref name="list"/>: its description (MCFanCampaign::Manifest), and for each of the
    /// two campaigns' names its missions in order and its shop, which no mission after the first adds to.
    /// </summary>
    std::vector<MCTextFile> MadeOf(const MCMapPackage::MCList& list);

    /// <summary>
    /// <paramref name="start"/>, the first mission's, on the planet of the campaign's slot, MechCommander's or Desperate
    /// Measures' (<paramref name="expansion"/>): its saves, its music and its roads go by the start's, and a new version may
    /// begin on the other planet's ground. None when it says so already, or can't be read.
    /// </summary>
    std::optional<std::vector<uint8_t>> StartFor(std::span<const uint8_t> start, bool expansion);

    /// <summary>
    /// Where the campaign's start goes, the same file for either campaign's name: its first mission's (MCMapPackage::
    /// StartOf), which isn't a single-player mission of its own there.
    /// </summary>
    std::span<const std::string_view> StartPaths();
}
