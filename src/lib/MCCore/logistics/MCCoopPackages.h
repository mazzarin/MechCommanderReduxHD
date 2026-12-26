#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the fan campaigns in co-op. A co-op room plays a fan
// campaign's package (main/MCFanCampaign.h) laid over the game's data on every game in it, the host's and each guest's,
// from the campaign hosted or its first word to a guest until the room is left or plays something else. Its games name
// the package to each other by its id and a key of its files that play (MCCoopPackage), so a game without it, or with
// other files, is told so by name rather than playing another mission: at the door, by a joining game's join card
// (network/MCMultiPlayer.h's MCOwnJoinCard), and in the room, by the file check every map gets.
// Which campaigns co-op plays is here too (Plays): those checked for it mission by mission.

#include "lib/MCOptionalRef.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>Port-only (Redux HD): a fan campaign's package as co-op's games name it to each other.</summary>
struct MCCoopPackage
{
    /// <summary>Its id ("dh42": MCFanCampaign::IsId).</summary>
    std::string Id;
    /// <summary>
    /// A hash of its id and its files that play, those of the packages it sits on with them
    /// (MCFanCampaign::MCPackage::PlayedFiles): the same in two games whose missions are.
    /// </summary>
    uint32_t Key = 0;

    bool operator==(const MCCoopPackage&) const = default;
};

namespace MCCoopPackages
{
    /// <summary>
    /// Whether co-op plays package <paramref name="id"/>'s campaign in slot <paramref name="expansion"/>: one of the
    /// release's fan campaigns whose every mission has been played in co-op beside single player. Never one the player or
    /// a map maker added, whatever its id (MCFanCampaign::SetAdded).
    /// </summary>
    bool Plays(std::string_view id, bool expansion);

    /// <summary>
    /// Package <paramref name="id"/> as this game has it; none when the game folder hasn't it, or its
    /// <c>campaign.json</c> doesn't list its files (a map maker's).
    /// </summary>
    std::optional<MCCoopPackage> Named(std::string_view id);

    /// <summary>The package whose data plays now, as this game has it (<see cref="Named"/>); none: the game's own data.</summary>
    std::optional<MCCoopPackage> InPlay();

    /// <summary>
    /// The keys of the packages this game can play in co-op (<see cref="Plays"/>, in the game folder), by their ids: what
    /// its join card says, at most <see cref="MostSaid"/>.
    /// </summary>
    std::vector<uint32_t> Keys();
    inline constexpr size_t MostSaid = 12;

    /// <summary>
    /// Package <paramref name="id"/>'s name as the menus give it, its version left off ("Darkest Hours"); its id for one
    /// this game has never heard of.
    /// </summary>
    std::string TitleOf(std::string_view id);

    /// <summary>
    /// The name of package <paramref name="id"/>'s campaign in slot <paramref name="expansion"/> ("Darkest Hours: Original
    /// Campaign"), got or not; <see cref="TitleOf"/>'s when the game doesn't know its campaigns.
    /// </summary>
    std::string CampaignNameOf(std::string_view id, bool expansion);

    /// <summary>
    /// The id of the package this game knows whose <see cref="ListedAs"/> is <paramref name="listed"/>; none when it knows
    /// none so.
    /// </summary>
    std::optional<std::string> ListedBy(uint8_t listed);
    /// <summary>The byte a LAN session lists package <paramref name="id"/> by (network/MCCoopListing.h): a hash, never 0.</summary>
    uint8_t ListedAs(std::string_view id);

    /// <summary>
    /// Why this game can't play <paramref name="package"/> as another game has it, a sentence for the player saying what to
    /// do; none when it can (the same files here).
    /// </summary>
    std::optional<std::string> Lacking(const MCCoopPackage& package);

    /// <summary>
    /// <see cref="Lacking"/>'s sentence for a game a room's host refused at the door for <paramref name="title"/>, the
    /// package's name as the host's refusal gives it, in capitals or not; none when it's no package's this game knows.
    /// </summary>
    std::optional<std::string> LackingNamed(std::string_view title);

    /// <summary>
    /// Whether the data in play stay as they are: a mission under way plays those it started on to its end, and a co-op
    /// planning with this game's seat in it (MCCoopSession::OwnSeatIn) saves its campaign in their folder.
    /// </summary>
    bool InUse();

    /// <summary>
    /// The room's data: package <paramref name="id"/>'s laid over the game's own (none: the game's own alone), in place
    /// (MCFanCampaign::Change). Nothing when it plays already. Whether it plays now; <paramref name="why"/>, given, says why
    /// not (Change's sentence).
    /// </summary>
    bool Lay(const std::optional<std::string>& id, MCOptionalRef<std::string> why = std::nullopt);

    /// <summary>A co-op room's package taken off again, the game's own data back; nothing when none is laid.</summary>
    void TakeOff();
}
