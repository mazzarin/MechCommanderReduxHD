#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op campaign's seat states as last told, on
// the host and on each guest alike, so the next is sent as what changed since. A state is laid out for that with its
// save's parts unpacked: a purchase or a repair changes tens of bytes of it, and a save's LZ hides that.

#include "logistics/MCCoopCampaign.h"
#include "network/MCCoopSeatMessages.h"

/// <summary>
/// Port-only (Redux HD): a seat's state, its save's <paramref name="parts"/> (MCCoopCompany::Parts) and what that leaves
/// out, laid out to find what changed in it: <paramref name="unsaved"/>, then the parts, each with its length.
/// </summary>
std::vector<uint8_t> MCCoopLaidOut(const MCCoopUnsaved& unsaved, const MCCoopParts& parts);
/// <summary>The same of its save's <paramref name="image"/> (MCCoopCompany::Image); or why that doesn't read.</summary>
std::expected<std::vector<uint8_t>, std::string> MCCoopLaidOut(const MCCoopUnsaved& unsaved,
                                                               std::span<const uint8_t> image);

/// <summary>
/// Port-only (Redux HD): the state (MCCoopStateImage) <paramref name="laid"/> (<see cref="MCCoopLaidOut"/>) is of, the same
/// bytes as before it was laid out; or why it isn't one.
/// </summary>
std::expected<std::vector<uint8_t>, std::string> MCCoopStateOf(std::span<const uint8_t> laid);

/// <summary>
/// Port-only (Redux HD): the seats' states as last told in a room: the host's side makes each next one's change
/// (<see cref="Tell"/>), a guest's makes the state of it (<see cref="Take"/>). Both begin from the campaign's save, which
/// every guest took whole (<see cref="Begin"/>). A guest whose state isn't the host's says so (the change's digests), and
/// is sent that seat whole (<see cref="Hold"/>).
/// </summary>
class MCCoopStates
{
public:
    /// <summary>Every seat as the campaign's save holds it: <paramref name="images"/>, in seat order, nothing left out.</summary>
    void Begin(std::span<const std::vector<uint8_t>> images);

    /// <summary>
    /// The host's: seat <paramref name="seat"/>'s state now, <paramref name="unsaved"/> and its save's
    /// <paramref name="parts"/>, as what changed in it since the last, which it then is. None (logged) when it can't be
    /// made: that state goes whole.
    /// </summary>
    std::optional<MCCoopSeatChange> Tell(size_t seat, const MCCoopUnsaved& unsaved, const MCCoopParts& parts);

    /// <summary>
    /// A guest's: seat <paramref name="seat"/>'s state (MCCoopStateImage) as <paramref name="change"/> makes it of the last,
    /// which it then is. Or why not: the last isn't the one changed, or what it makes isn't the host's.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> Take(size_t seat, const MCCoopSeatChange& change);

    /// <summary>A guest's: seat <paramref name="seat"/>'s state came whole, <paramref name="state"/> (MCCoopStateImage).</summary>
    void Hold(size_t seat, std::span<const uint8_t> state);

private:
    /// <summary>A seat's state as last told: laid out, or the campaign's save's image of it, laid out once it's needed.</summary>
    struct MCTold
    {
        std::vector<uint8_t> Image;
        std::vector<uint8_t> Laid;
    };

    /// <summary>Seat <paramref name="seat"/>'s last state, laid out; or why there's none.</summary>
    std::expected<std::span<const uint8_t>, std::string> Last(size_t seat);

    std::vector<MCTold> _Told;
};
