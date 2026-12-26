#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a co-op room as LAN and INTERNET list it: its campaign
// and the mission it stands before. Its host says it to the service with its room (MCServiceRoom::Coop), and on LAN in
// its session's description, in the two spare words a listed session keeps (DPSESSIONDESC2's dwUser1 and dwUser2, the
// two MCFidpSession copies, as the 1998 game did): a mark, then the campaign (1998's, by its number: LAN carries
// numbers; a fan campaign's by its slot, past 1998's numbers, and last a byte for its package), its operation and its
// mission, a byte each. A match's words are 0, as every build before co-op left them; a build before co-op's fan campaigns
// lists one of theirs as a match, and is turned away at its door.

#include "platform/MCServiceSignaling.h"

#include <cstdint>
#include <optional>

namespace MCCoopListings
{
    /// <summary>The co-op room this game hosts, as LAN and INTERNET list it.</summary>
    struct MCHosted
    {
        /// <summary>The campaign it plays, by its slot: its planet (MCCoopCampaign::Planet: 0 the original's, 1 the expansion's).</summary>
        int32_t Planet = 0;
        MCCoopListing Listing;
        /// <summary>The fan campaign's package; none: 1998's.</summary>
        std::optional<std::string> Package;

        bool operator==(const MCHosted&) const = default;
    };

    /// <summary>A LAN session's two words that list it: its description's dwUser1 and dwUser2.</summary>
    struct MCLanWords
    {
        uint32_t Mark = 0;
        uint32_t Facts = 0;

        bool operator==(const MCLanWords&) const = default;
    };

    /// <summary>
    /// The co-op room this game hosts now: the room's packet a co-op room's (MCCoopRoom) and this game hosting the
    /// session's co-op campaign (MCCoopSession), at the campaign's mission; none otherwise (a match's room, a guest's).
    /// </summary>
    std::optional<MCHosted> Hosted();

    /// <summary>
    /// Planet <paramref name="planet"/>'s campaign's mission <paramref name="mission"/> (its index in the campaign's
    /// master mission file), 1998's or package <paramref name="package"/>'s, as the lists show it; none (said in the log)
    /// when the planet isn't one of a campaign's two, its data names no such mission, or its numbers are past the lists'.
    /// </summary>
    std::optional<MCHosted> Of(int32_t planet, int32_t mission,
                               const std::optional<std::string>& package = std::nullopt);

    /// <summary>The words a LAN session lists <paramref name="hosted"/> by: both 0 for none (a match's, as before co-op).</summary>
    MCLanWords LanWords(const std::optional<MCHosted>& hosted);

    /// <summary>
    /// The co-op room a listed LAN session's words say; none for a match's (unmarked). Marked words that aren't a co-op
    /// room's are said in the log, once, and listed as a match's.
    /// </summary>
    std::optional<MCCoopListing> FromLan(const MCLanWords& words);
}
