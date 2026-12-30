#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "Single player"): the mods a campaign's save was played with, kept in
// it as their changes, value by value, so that it plays the same with a mod changed or gone since; and a save made ready
// for other mods than its own. Only the standard library and other files as plain: mc_tests tests it on every platform.

#include "logistics/MCModChanges.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace MCModsSave
{
    /// <summary>The block of a save's campaign file that says its mods, and its entry for the packet with their set.</summary>
    inline constexpr std::string_view RecordBlock = "Mods";
    inline constexpr std::string_view RecordPacket = "Packet";

    /// <summary>The folder of the files a new campaign starts from, whose shop its save goes on with.</summary>
    inline constexpr std::string_view StartFolder = "data/savegame/";

    /// <summary>The most bytes of files a save carries: past them (a total overhaul's) it needs its mod.</summary>
    inline constexpr size_t MostCarried = 2 << 20;

    /// <summary>
    /// The mods' names and changes, in their order, for a save, and the files they use whole that play (scripts, crews).
    /// Those that only show or sound are named, by their hashes; so are the rest past <see cref="MostCarried"/>.
    /// </summary>
    std::vector<uint8_t> Packed(std::span<const MCModRead> mods);

    /// <summary>
    /// The mods <see cref="Packed"/> wrote; or why they can't be read. A path that isn't one of the game's data refuses
    /// them all, as the game writes files by these paths.
    /// </summary>
    std::expected<std::vector<MCModRead>, std::string> Unpacked(std::span<const uint8_t> bytes);

    /// <summary>
    /// Gives <paramref name="mods"/>, a save's, the files it doesn't carry from those of <paramref name="there"/> that
    /// still hold them. A picture or a sound nobody has any more is let go: the game's own shows.
    /// </summary>
    /// <returns>The mods, by their names, that a file that plays is missing of.</returns>
    std::vector<std::string> Complete(std::span<MCModRead> mods, std::span<const MCModRead> there);

    /// <summary>What tells one set of mods from another: two of one print play the same. Empty for none.</summary>
    std::string PrintOf(std::span<const MCModRead> mods);

    /// <summary>A save made ready for other data.</summary>
    struct MCFitted
    {
        /// <summary>Its packets, in their order: the campaign's file, the pilots and units, and the shop last.</summary>
        std::vector<std::vector<uint8_t>> Packets;
        /// <summary>The names of the parts taken out, which the new data doesn't have, each once.</summary>
        std::vector<std::string> TakenOut;
        /// <summary>The resource points given for them.</summary>
        int64_t PaidBack = 0;
    };

    /// <summary>
    /// The save of <paramref name="packets"/>, played by the game's data <paramref name="from"/>, for the data
    /// <paramref name="to"/>. Its units take what their profiles now say, where they had what those said before; the shop
    /// gets what a new campaign's now sells and loses what only the old one's sold; a part the new data leaves unused is
    /// taken out and paid for.
    /// </summary>
    /// <param name="changed">The paths of the files that differ between the two.</param>
    MCFitted FitTo(std::vector<std::vector<uint8_t>> packets, const MCModBase& from, const MCModBase& to,
                   std::span<const std::string> changed);
}
