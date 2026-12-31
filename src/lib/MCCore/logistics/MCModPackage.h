#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md): a mod as its author made it, a folder or a zip of the game's files
// changed, read and checked in memory: each file by its path in the game's folder, those the same as the game's own left
// out. What it changes is logistics/MCModChanges.h's. A mod comes from a stranger. Only the standard library and other
// files as plain: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "logistics/MCPackedFiles.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// The game's own files: 1998's and what the release adds, whatever a player put over them. All paths are in the game's
/// folder, in small letters with / between folders (<c>data/objects/compbas.csv</c>).
/// </summary>
class MCModBase
{
public:
    /// <summary>The game's in <paramref name="game"/>, its folder; or why they can't be read, a sentence.</summary>
    static std::expected<MCModBase, std::string> Open(const std::filesystem::path& game);
    /// <summary>This game with <paramref name="files"/> in place of its own.</summary>
    [[nodiscard]] MCModBase With(std::map<std::string, std::vector<uint8_t>, std::less<>> files) const;

    [[nodiscard]] bool Has(std::string_view path) const { return _Paths.contains(path); }
    [[nodiscard]] std::optional<std::vector<uint8_t>> Read(std::string_view path) const;
    /// <summary>The paths of its files called <paramref name="name"/>, in whichever folders.</summary>
    [[nodiscard]] std::vector<std::string> Called(std::string_view name) const;
    /// <summary>Whether it has files right in <paramref name="folder"/>, which ends in its slash.</summary>
    [[nodiscard]] bool HasFolder(std::string_view folder) const { return _Folders.contains(folder); }

private:
    void Index();

    std::vector<MCPackedFiles::MCArchive> _Archives;
    std::map<std::string, std::filesystem::path, std::less<>> _Loose;
    std::map<std::string, std::vector<uint8_t>, std::less<>> _Held;
    std::set<std::string, std::less<>> _Paths;
    std::set<std::string, std::less<>> _Folders;
    std::multimap<std::string, std::string, std::less<>> _ByName;
};

namespace MCModPackage
{
    /// <summary>What an author may say of a mod, in its folder.</summary>
    inline constexpr std::string_view FactsName = "mod.json";
    /// <summary>The release's own copy of the game's files, in the game's folder.</summary>
    inline constexpr std::string_view ReleaseFolder = "Redux/Release";

    /// <summary>The most files a mod has, those in its archives with them, and bytes unpacked.</summary>
    inline constexpr size_t MostFiles = 5000;
    inline constexpr uint64_t MostBytes = 512ull << 20;
    inline constexpr size_t MostAuthors = 8;

    struct MCFacts
    {
        /// <summary>The mod's own for good, another version's too; empty when its author gave none.</summary>
        std::string Id;
        /// <summary>What it's called: its folder's or zip's name when its author gave none.</summary>
        std::string Name;
        std::string Version;
        std::vector<std::string> Authors;
        std::string Summary;

        bool operator==(const MCFacts&) const = default;
    };

    /// <summary>A file of a mod's the game leaves out, and why, a sentence.</summary>
    struct MCLeftOut
    {
        std::string File;
        std::string Why;

        bool operator==(const MCLeftOut&) const = default;
    };

    struct MCMod
    {
        MCFacts Facts;
        /// <summary>Its files that aren't the same as the game's own, by their game paths.</summary>
        std::map<std::string, std::vector<uint8_t>, std::less<>> Files;
        /// <summary>How many it brings that are the same.</summary>
        size_t Same = 0;
        std::vector<MCLeftOut> LeftOut;
    };

    /// <summary>A mod's folder as the one file its author sends.</summary>
    struct MCPacked
    {
        std::vector<uint8_t> Zip;
        size_t Files = 0;
        /// <summary>The mod as the game reads it back from the zip.</summary>
        MCMod Mod;
        /// <summary>The text of the <see cref="FactsName"/> it was given; empty for one that had its own.</summary>
        std::string Facts;
    };

    /// <summary>What a mod's <see cref="FactsName"/> says, as its text.</summary>
    std::string FactsText(const MCFacts& facts);

    /// <summary>
    /// The mod's folder <paramref name="folder"/> as a zip of its files, read back to check it: all but programs and what a
    /// computer leaves in folders by itself. One without a <see cref="FactsName"/> gets one, which says its folder's name,
    /// <paramref name="version"/> and <paramref name="authors"/>, and an id of its own.
    /// </summary>
    std::expected<MCPacked, std::string> Pack(const std::filesystem::path& folder, const std::string& version,
                                              const std::vector<std::string>& authors, const MCModBase& base);

    /// <summary>The mod at <paramref name="path"/>, a folder or a zip; or why it can't be read, in sentences.</summary>
    std::expected<MCMod, std::string> Read(const std::filesystem::path& path, const MCModBase& base);
    /// <summary>The mod in a zip's <paramref name="bytes"/>, called <paramref name="name"/> when it doesn't say.</summary>
    std::expected<MCMod, std::string> FromZip(std::span<const uint8_t> bytes, std::string_view name,
                                              const MCModBase& base);
}
