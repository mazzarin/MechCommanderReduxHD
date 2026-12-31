#pragma once

// Port-only (Redux HD): a map in one file to send to other players, .mcgmap: an ordinary zip of the map's files with
// their list, map.json, whose words are a fan campaign's campaign.json's (main/MCFanCampaign.h) where they mean the same.
// A campaign of single-player missions is one too: its missions' files, and their order in its list. The game adds one
// from its Maps folder (logistics/MCAddedMaps.h); the map editor writes one. 1998's .dpk, which its editor wrote for the
// same, is read too. A package comes from a stranger: all of it is checked in memory before any of
// it is used. Only the standard library and other files as plain: the map editor builds it (MCEditor.vcxproj), and
// mc_tests tests it on every platform.

#include "lib/MCSha256.h"
#include "logistics/MCPackedFiles.h"
#include "mission/MCCampaignSource.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MCMapPackage
{
    inline constexpr std::string_view Extension = ".mcgmap";
    /// <summary>1998's distribution file's.</summary>
    inline constexpr std::string_view OldExtension = ".dpk";
    /// <summary>The list's name in a package, and in an unpacked one's folder.</summary>
    inline constexpr std::string_view ListName = "map.json";

    /// <summary>The most files a package has, and bytes unpacked: the largest map made so far has 3 million.</summary>
    inline constexpr size_t MostFiles = 1000;
    inline constexpr uint64_t MostBytes = 64ull << 20;
    /// <summary>A campaign's: MCCampaignLimit::Missions maps of about 30 files and 3 million bytes each.</summary>
    inline constexpr size_t MostCampaignFiles = 4000;
    inline constexpr uint64_t MostCampaignBytes = 384ull << 20;
    /// <summary>The longest name of a map or of an author, in bytes of UTF-8.</summary>
    inline constexpr size_t LongestName = 96;

    /// <summary>What was made, or why it couldn't be: sentences for a player, which name the thing.</summary>
    template <typename T> using MCResult = std::expected<T, std::string>;

    /// <summary>What a package holds: a map, by MCMissionWords::Kinds, or a campaign.</summary>
    enum class MCKind : uint8_t
    {
        Match,
        Solo,
        Campaign
    };

    /// <summary>What a campaign's package says besides.</summary>
    struct MCCampaignFacts
    {
        /// <summary>What it's about, in a sentence or two; or nothing.</summary>
        std::string Summary;
        /// <summary>
        /// Whether it starts on Desperate Measures' ground (Cermak), whose music and roads all of it then has; else
        /// MechCommander's.
        /// </summary>
        bool Expansion = false;
        std::vector<MCCampaignOperation> Operations;

        bool operator==(const MCCampaignFacts&) const = default;
    };

    /// <summary>What a package says of its map.</summary>
    struct MCFacts
    {
        /// <summary>The map's own for good: another version of it has the same (<see cref="NewId"/>).</summary>
        std::string Id;
        /// <summary>Whole numbers with dots between them: "2", "1.3".</summary>
        std::string Version;
        /// <summary>What the game's lists call it, in UTF-8.</summary>
        std::string Name;
        /// <summary>The day it was packed, as 2026-12-25.</summary>
        std::string Made;
        MCKind Kind = MCKind::Match;
        /// <summary>What its files are called, in small letters.</summary>
        std::string File;
        std::vector<std::string> Authors;
        /// <summary>What it needs of a game that plays it, by a room packet's words (MCMatchNeedsOf).</summary>
        std::vector<std::string> Needs;
        /// <summary>A campaign's; empty for a map.</summary>
        MCCampaignFacts Campaign;

        bool operator==(const MCFacts&) const = default;
    };

    /// <summary>A file as a package lists it.</summary>
    struct MCListedFile
    {
        /// <summary>Its path in the game's folder, in small letters: <c>data/terrain/starfall.elv</c>.</summary>
        std::string Path;
        uint64_t Bytes = 0;
        MCSha256::MCDigest Sha256{};

        bool operator==(const MCListedFile&) const = default;
    };

    /// <summary>A package's list: map.json, or what a .dpk holds.</summary>
    struct MCList
    {
        MCFacts Facts;
        std::vector<MCListedFile> Files;
        /// <summary>
        /// Whether it's a .dpk's: it has no facts but its files' name and kind, and its files may be called something
        /// else than its map.
        /// </summary>
        bool Old = false;

        bool operator==(const MCList&) const = default;
    };

    using MCMapFile = MCPackedFiles::MCPackedFile;

    /// <summary>A package, whole and checked: every file is as its list says.</summary>
    struct MCPackage
    {
        MCList List;
        /// <summary>In the list's order.</summary>
        std::vector<MCMapFile> Files;
        /// <summary>The package's own file, as it was read; empty for a folder's.</summary>
        std::vector<uint8_t> Whole;
    };

    /// <summary>Whether <paramref name="path"/> is something <see cref="Read"/> takes, by its name or its list.</summary>
    bool IsPackage(const std::filesystem::path& path);

    /// <summary>The package at <paramref name="path"/>: a .mcgmap, an unpacked one's folder or a .dpk, whatever a file is
    /// called.</summary>
    MCResult<MCPackage> Read(const std::filesystem::path& path);
    /// <summary>The package a .mcgmap's or a .dpk's bytes are.</summary>
    MCResult<MCPackage> FromBytes(std::vector<uint8_t> bytes);

    /// <summary>
    /// The .mcgmap of a map: <paramref name="facts"/> and <paramref name="files"/>, which are checked as a stranger's are,
    /// so none is written that <see cref="Read"/> wouldn't take.
    /// </summary>
    MCResult<std::vector<uint8_t>> Zip(const MCFacts& facts, std::vector<MCMapFile> files);

    /// <summary>A list as map.json's text.</summary>
    std::string TextOf(const MCList& list);
    /// <summary>The list in <paramref name="text"/>, checked; with <paramref name="old"/>, a .dpk's as a copy keeps it.</summary>
    MCResult<MCList> ListOf(std::string_view text, bool old = false);

    /// <summary>
    /// The paths of the files in one of 1998's archives (.fst), as a map's list has them; none when it can't be read.
    /// </summary>
    std::vector<std::string> ArchivedIn(const std::filesystem::path& archive);

    /// <summary>The path of campaign <paramref name="facts"/>' start: its first mission's, with the company it gives.</summary>
    std::string StartOf(const MCFacts& facts);

    /// <summary>
    /// The paths map <paramref name="file"/> may have files of its own at, in small letters: its start's first. Those of
    /// the units and pilots its mission names aren't called after it.
    /// </summary>
    std::vector<std::string> OwnPathsOf(std::string_view file, MCKind kind);
    /// <summary>The folders of the game a map has files in, each with its last slash: <c>data/terrain/</c>.</summary>
    std::span<const std::string_view> Folders();
    /// <summary>
    /// The name a file in <c>data/terrain/</c>, <c>data/missions/</c> or <c>data/savegame/</c> goes by there: what comes
    /// before its first dot. Empty in the folders of units and pilots, whose files aren't called after a map.
    /// </summary>
    std::string_view NameIn(std::string_view path);

    /// <summary>Whether <paramref name="text"/> can be a map's files' name in a package: a to z, 0 to 9, _ and -.</summary>
    bool IsFileName(std::string_view text);
    /// <summary>Whether <paramref name="text"/> can be the id of a map's or a campaign's package.</summary>
    bool IsIdOf(std::string_view text, MCKind kind);
    /// <summary>A new map's or campaign's id: its files' name and digits drawn at random.</summary>
    std::string NewId(std::string_view file, MCKind kind = MCKind::Match);
    bool IsVersion(std::string_view text);
    /// <summary>Whether version <paramref name="a"/> comes before <paramref name="b"/>: "1.9" before "1.10".</summary>
    bool IsEarlier(std::string_view a, std::string_view b);
    /// <summary>The version after <paramref name="version"/>, its last number up by one; "1" after none.</summary>
    std::string NextVersion(std::string_view version);
    /// <summary>Whether <paramref name="text"/> can be a map's or an author's name: on one line, not blank or too long.</summary>
    bool IsName(std::string_view text);
    /// <summary>"Wren", "Wren and Alder"; empty without any.</summary>
    std::string AuthorsOf(const MCFacts& facts);
    /// <summary>Names in a sentence: "Wren, Alder and Briar".</summary>
    std::string NamesOf(std::span<const std::string> names);

    /// <summary><paramref name="text"/> in small letters, a to z.</summary>
    std::string Lowered(std::string_view text);
    /// <summary>All of the file at <paramref name="path"/>; none when it can't be read or is over <paramref name="most"/>.</summary>
    std::optional<std::vector<uint8_t>> BytesOf(const std::filesystem::path& path, uint64_t most = MostBytes);
    /// <summary>Writes <paramref name="bytes"/> to <paramref name="path"/>, over what's there.</summary>
    /// <returns>Whether they were all written.</returns>
    bool WriteBytes(const std::filesystem::path& path, std::span<const uint8_t> bytes);
    /// <summary>The same, written beside it first: what was there stays until it's whole.</summary>
    bool ReplaceBytes(const std::filesystem::path& path, std::span<const uint8_t> bytes);
}
