#pragma once

// Port-only (Redux HD): the maps a player added to the game: the packages (logistics/MCMapPackage.h) in the Maps folder of
// the game's folder. The folder is the list: what's in it is added, and what's taken out of it is gone. The game unpacks
// each to the player's own folder as it starts and finds its files there by their game paths (MCFileSystem's
// SetAddedFiles), so nothing of a map goes into the game's own folders; one whose files would stand in for others is left
// out. A campaign's files are there while it's played alone: it's unpacked as the game's fan campaigns are
// (main/MCFanCampaign.h), and stands in for nothing else. Only the standard library and other files as plain: the map editor's command adds and removes them too
// (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "logistics/MCMapPackage.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace MCAddedMaps
{
    /// <summary>The folder of the packages, in the game's.</summary>
    inline constexpr std::string_view Folder = "Maps";
    /// <summary>The folder they're unpacked to, in the player's: only copies, made again when they're gone.</summary>
    inline constexpr std::string_view UnpackedFolder = "Unpacked maps";
    /// <summary>In it, the lock (update/MCUpdateLock.h) each copy of the game holds shared while it runs.</summary>
    inline constexpr std::string_view LockName = "maps.lock";

    /// <summary>The folders the game's files come from.</summary>
    struct MCPlaces
    {
        std::filesystem::path Game;
        /// <summary>A launcher's, whose maps play too (MCFileSystem::SetLauncherRoot); empty without one.</summary>
        std::filesystem::path Launcher;
        /// <summary>The player's own; empty when it isn't known, and which maps were in the game with it.</summary>
        std::filesystem::path User;
    };

    /// <summary>A package in the Maps folder.</summary>
    struct MCMap
    {
        std::filesystem::path From;
        /// <summary>What it lists; nothing when it can't be read.</summary>
        MCMapPackage::MCList List;
        /// <summary>Why the game leaves it out, in sentences; empty when it doesn't.</summary>
        std::string Why;

        /// <summary>What it's called in a sentence: its file's name.</summary>
        std::string FileName() const;
    };

    /// <summary>The maps' files the game has besides the packages': loose ones and the archives'.</summary>
    class MCMapsThere
    {
    public:
        explicit MCMapsThere(const MCPlaces& places);

        /// <summary>
        /// Why a map can't be added beside them, a sentence: one of its files, or a name its files go by, is the game's
        /// own, or there's another file in one's place. A file there with the same bytes is no matter.
        /// </summary>
        std::optional<std::string> WhyNot(const MCMapPackage::MCList& list) const;

        /// <summary>
        /// The loose files of map <paramref name="file"/> to pack: its own, what its mission names of units, pilots,
        /// values and scripts that isn't the game's, and what its scripts include; or why it can't be packed: a script
        /// of its units' that is nowhere, or only in an archive that came with somebody's map, stops the game for whoever
        /// lacks it. A solo mission's save game names units too, which <paramref name="named"/> gives: their files' names
        /// without extensions, in small letters.
        /// </summary>
        MCMapPackage::MCResult<std::vector<MCMapPackage::MCMapFile>> FilesOf(
            std::string_view file, MCMapPackage::MCKind kind, std::set<std::string, std::less<>> named) const;

        /// <summary>
        /// The loose scripts among <paramref name="units"/>, units' by their names, and the one at the path
        /// <paramref name="missions"/>, with what they include that isn't the game's own; or why one can't go along. For a
        /// .dpk, which has them by their own names and the map's files by a made-up one: a script can't include one of
        /// those.
        /// </summary>
        MCMapPackage::MCResult<std::vector<MCMapPackage::MCMapFile>> ScriptsOf(const std::set<std::string>& units,
                                                                               const std::string& missions) const;

    private:
        /// <summary>Loose files, by their paths as a list has them.</summary>
        using MCLooseFiles = std::map<std::string, std::filesystem::path, std::less<>>;
        using MCPaths = std::set<std::string, std::less<>>;

        static MCLooseFiles LooseIn(const std::filesystem::path& folder);
        void AddArchives(const std::filesystem::path& folder);
        /// <summary>
        /// The files in the archives every player has: 1998's and the release's. Any other archive in the game's folder
        /// came with somebody's map.
        /// </summary>
        MCPaths GamesOwn() const;
        /// <summary>
        /// Adds to <paramref name="files"/> what the scripts at <paramref name="roots"/> include that isn't among
        /// <paramref name="games"/>, the game's own, by their paths; or why that can't go along.
        /// </summary>
        std::optional<std::string> AddIncluded(std::vector<MCMapPackage::MCMapFile>& files,
                                               const std::vector<std::string>& roots, const MCPaths& games) const;

        std::filesystem::path _Game;
        /// <summary>The game folder's, and those of the player's own folder, which play in place of any other.</summary>
        MCLooseFiles _Loose;
        MCLooseFiles _Players;
        /// <summary>The archives' files, and the names they go by in each folder: "data/terrain/swamp".</summary>
        MCPaths _Archived;
        MCPaths _Names;
        /// <summary>The ids of the game's own fan campaigns.</summary>
        MCPaths _Campaigns;
    };

    /// <summary>The packages in the Maps folder, each checked, and judged as the game does.</summary>
    std::vector<MCMap> In(const MCPlaces& places);

    /// <summary>A map put in the Maps folder.</summary>
    struct MCAdded
    {
        std::filesystem::path At;
        MCMapPackage::MCList List;
        /// <summary>The version it took the place of; none for a new map.</summary>
        std::optional<std::string> Replaced;
        /// <summary>The packages it took the place of that couldn't be removed: the game leaves them out.</summary>
        std::vector<std::filesystem::path> Stayed;
        /// <summary>Whether that very package was there already.</summary>
        bool WasThere = false;
    };

    /// <summary>
    /// Puts the package at <paramref name="from"/> in the Maps folder, in place of another version of its map: a file's
    /// bytes as they are, a folder's packed. Nothing is changed when it can't be.
    /// </summary>
    MCMapPackage::MCResult<MCAdded> Add(const MCPlaces& places, const std::filesystem::path& from);

    /// <summary>
    /// Takes the package of the map called <paramref name="name"/> (its files' name, or its package's) out of the Maps
    /// folder: all of what it put there, and nothing else.
    /// </summary>
    /// <returns>The package that was there.</returns>
    MCMapPackage::MCResult<MCMap> Remove(const MCPlaces& places, std::string_view name);

    /// <summary>A campaign of the player's, unpacked.</summary>
    struct MCCampaign
    {
        std::string Id;
        std::filesystem::path Folder;
    };

    /// <summary>The added maps as the game starts with them.</summary>
    struct MCStarted
    {
        std::vector<MCMap> Maps;
        /// <summary>The campaigns among them that are in the game.</summary>
        std::vector<MCCampaign> Campaigns;
        /// <summary>Their files on the disk, by their game paths (<c>data\terrain\starfall.elv</c>), in small letters.</summary>
        std::map<std::string, std::filesystem::path, std::less<>> Files;
        /// <summary>What to log, a sentence each.</summary>
        std::vector<std::string> Notes;
    };

    /// <summary>Which of the packages a start is for: a campaign's files are many, and no other map needs them.</summary>
    enum class MCWhich : uint8_t
    {
        All,
        NoCampaigns
    };

    /// <summary>
    /// Checks the Maps folder's packages, unpacks those that are new and clears away what was unpacked of those that are
    /// gone, but while another copy of the game with the same player runs (<paramref name="isAlone"/>), which may be
    /// playing them. In a copy of the game its updates manage, the Maps folder is made for the player to find.
    /// </summary>
    MCStarted Start(const MCPlaces& places, bool isAlone = true, MCWhich which = MCWhich::All);

    /// <summary>Whether there is any package to add, or any unpacked before.</summary>
    bool HasAny(const MCPlaces& places);

    /// <summary>The maps the game started with, for its lists.</summary>
    void SetPlayed(std::vector<MCMap> maps);
    /// <summary>The authors of the added map whose files are called <paramref name="file"/>; empty for another map.</summary>
    std::string AuthorsOf(std::string_view file);
}
