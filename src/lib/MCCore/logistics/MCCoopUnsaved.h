#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): what a co-op seat's company holds that its image
// (single player's save of it: logistics/MCCoopCampaign) leaves out. The host keeps each seat as its orders leave it and
// never reads it back from its save, so a seat's state carries these beside the image, and a guest that reads both holds
// what the host does.

#include "main/MCLogMech.h"

#include <cstdint>
#include <vector>

struct MCCoopCompany;
class MCLogVehicle;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a company's unsaved parts, by its things' numbers
/// (MCLogistics::GiveSeatNumbers), its force's first. None: as a save reads (a price and a rating a save doesn't say, the
/// damage now the damage arrived with, the sliders where it puts them).
/// </summary>
struct MCCoopUnsaved
{
    /// <summary>A 'Mech's.</summary>
    struct MCMech
    {
        uint32_t Number = 0;
        /// <summary>Its chassis's price (MCLogPart::BaseResourcePoints) and battle rating (MCLogMech::ChassisBR).</summary>
        int32_t Price = 0;
        int32_t Rating = 0;
        /// <summary>The damage it arrived with, where its repairs are taken back to.</summary>
        MCLogMech::ArrivalState Arrived;
        /// <summary>Where its repair sliders are.</summary>
        MCLogMech::RepairSliderKnobs Sliders;

        bool operator==(const MCMech&) const = default;
    };

    /// <summary>A vehicle's: its price with no components (MCLogVehicle::BaseVehicleResourcePoints).</summary>
    struct MCVehicle
    {
        uint32_t Number = 0;
        int32_t Price = 0;

        bool operator==(const MCVehicle&) const = default;
    };

    /// <summary><paramref name="company"/>'s, out of GlobalLog() (MCCoopSeatInUse).</summary>
    static MCCoopUnsaved Of(const MCCoopCompany& company);

    /// <summary>
    /// Given to <paramref name="company"/>, just read from its image: what a price and a rating make worked out again. One
    /// whose thing isn't there, or that says a 'Mech arrived with more than it has now, is left out (logged).
    /// </summary>
    void GiveTo(const MCCoopCompany& company) const;
    /// <summary>A 'Mech's given to <paramref name="mech"/>, read from the image on its own.</summary>
    void GiveTo(MCLogMech& mech) const;
    /// <summary>A vehicle's, as a 'Mech's.</summary>
    void GiveTo(MCLogVehicle& vehicle) const;

    std::vector<MCMech> Mechs;
    std::vector<MCVehicle> Vehicles;
};
