#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "The folder"): the Mods folder in the game's folder, each mod in it a
// folder or a zip, and what the player keeps of them: which are on, in what order, and the files the mods on make of the
// game's, laid over them from the disk. Only the standard library and other files as plain: the map editor builds it
// (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "logistics/MCModChanges.h"
#include "logistics/MCModPackage.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MCModsFolder
{
    /// <summary>The folder of the mods, in the game's.</summary>
    inline constexpr std::string_view Folder = "Mods";
    /// <summary>In the player's: the mods' order and which are on, and the folders of what they make.</summary>
    inline constexpr std::string_view ListName = "mods.json";
    inline constexpr std::string_view UnpackedFolder = "Unpacked mods";

    /// <summary>A mod in the player's list: its folder's or zip's name.</summary>
    struct MCListed
    {
        std::string Name;
        bool On = false;

        bool operator==(const MCListed&) const = default;
    };

    /// <summary>What the Mods folder holds, by name.</summary>
    struct MCHeld
    {
        std::vector<std::string> Mods;
        /// <summary>Files in no folder of their own: nobody can tell whose they are.</summary>
        std::vector<std::string> Loose;
    };

    /// <summary>
    /// Whether <paramref name="game"/>'s Mods folder is a link to files of the game's own, or to a folder they're in: what's
    /// taken out of it would be the game's.
    /// </summary>
    bool LeadsToGame(const std::filesystem::path& game);

    /// <summary>What's in <paramref name="game"/>'s Mods folder; nothing without one.</summary>
    MCHeld In(const std::filesystem::path& game);

    /// <summary>
    /// A mod's files put straight in the game's folder, as 1998's players did: the archives there that aren't the
    /// release's own.
    /// </summary>
    std::vector<std::string> LooseInGame(const std::filesystem::path& game);

    /// <summary>The player's list, the top first; empty without one, or with one that can't be read.</summary>
    std::vector<MCListed> Read(const std::filesystem::path& user);
    bool Write(const std::filesystem::path& user, std::span<const MCListed> list);

    /// <summary>
    /// <paramref name="list"/> with what's gone from <paramref name="mods"/> out of it, and what's new at its foot and off:
    /// a mod just added overrides none.
    /// </summary>
    std::vector<MCListed> Ordered(std::span<const MCListed> list, std::span<const std::string> mods);

    /// <summary>A mod of the Mods folder, read.</summary>
    struct MCThere
    {
        MCListed Listed;
        std::filesystem::path At;
        /// <summary>What it is, without its files' bytes: a folder may hold many mods.</summary>
        MCModPackage::MCMod Mod;
        /// <summary>Why it can't be read; empty for one that can.</summary>
        std::string Why;
    };

    /// <summary>
    /// The mods in <paramref name="game"/>'s Mods folder, in the order of the list in <paramref name="user"/>, the player's
    /// folder; empty when it isn't known, and then none is on.
    /// </summary>
    std::vector<MCThere> Look(const std::filesystem::path& game, const std::filesystem::path& user,
                              const MCModBase& base);

    struct MCAdded
    {
        MCModPackage::MCMod Mod;
        std::filesystem::path At;
        /// <summary>Whether it was there already, the same: nothing is changed then.</summary>
        bool WasThere = false;
        /// <summary>The version it took the place of, which is in the Trash (platform/MCTrash.h).</summary>
        std::optional<std::string> Replaced;
    };

    /// <summary>
    /// Puts a copy of the mod at <paramref name="from"/>, a folder or a zip, in <paramref name="game"/>'s Mods folder, off
    /// and at the foot of <paramref name="user"/>'s list. It takes the place of the same or an earlier version of that mod,
    /// by its id, and of nothing else; or why it isn't added, in sentences.
    /// </summary>
    std::expected<MCAdded, std::string> Add(const std::filesystem::path& game, const std::filesystem::path& user,
                                            const std::filesystem::path& from, const MCModBase& base);

    /// <summary>
    /// Puts the mod called <paramref name="named"/>, by its folder or zip or by what it calls itself, in the Trash and takes
    /// it out of the list: the mod; or why it's still there, in sentences.
    /// </summary>
    std::expected<MCThere, std::string> Remove(const std::filesystem::path& game, const std::filesystem::path& user,
                                               std::string_view named, const MCModBase& base);

    /// <summary>
    /// What tells a mod's folder or zip from what it was: its files' sizes and times. Empty when it can't be looked through.
    /// </summary>
    std::string StampOf(const std::filesystem::path& mod);

    /// <summary>
    /// Writes <paramref name="files"/>, the game's as the mods make them, to a folder of the player's, unless it's there
    /// from before: each file by its path in the game as MCFileSystem::SetAddedFiles takes them, or why it can't be. Those
    /// not used for some weeks are cleared away.
    /// </summary>
    std::expected<std::map<std::string, std::filesystem::path, std::less<>>, std::string> Unpack(
        const std::filesystem::path& user, const std::map<std::string, std::vector<uint8_t>, std::less<>>& files);
}
