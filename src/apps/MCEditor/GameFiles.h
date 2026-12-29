#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "logistics/MCMapPackage.h"

/// <summary>Port-only (Redux HD): a map in the game's Maps folder.</summary>
struct AddedMap
{
    MCMapPackage::MCFacts facts;
    /// <summary>
    /// What its ground's files are called: as its others are, but for those of 1998's .dpk, which have a name of their own
    /// ("3f2504e0_4f89_11d3_9a0c_0305e82c3301").
    /// </summary>
    std::string ground;
};

/// <summary>
/// Port-only (Redux HD): what the archive at <paramref name="archive"/> (*.FST) has at <paramref name="gamePath"/>, in any
/// case, unpacked; none when it isn't there or is damaged.
/// </summary>
std::optional<std::vector<uint8_t>> archivedFile(const std::filesystem::path& archive, std::string_view gamePath);

/// <summary>
/// Port-only (Redux HD): the game's files as the game finds them: loose in its folder, or else in an archive beside
/// SYSTEM.CFG (*.FST), where the game's own maps and missions are, or in a package of its Maps folder
/// (logistics/MCAddedMaps.h), where the maps are that the player added. A file is named by its path in the game folder,
/// such as <c>data\terrain\starbase.elv</c>, in any case.
/// </summary>
/// <remarks>
/// 1998's editor opened loose files alone, so a player's install had none of the game's maps to open. The archives'
/// directories and the packages' lists are read once, when this is made: for one thread, as the last package read is
/// kept.
/// </remarks>
class GameFiles
{
public:
    /// <summary>Reads the directories of <paramref name="folder"/>'s archives; one that can't be read is left out.</summary>
    explicit GameFiles(const CString& folder);

    /// <summary>The game's folder, ending in a backslash.</summary>
    const CString& folder() const { return _folder; }
    /// <summary>What <paramref name="gamePath"/> holds, unpacked; none when it isn't there or is damaged.</summary>
    std::optional<std::vector<uint8_t>> read(std::string_view gamePath) const;
    bool isLoose(std::string_view gamePath) const;
    bool isArchived(std::string_view gamePath) const;
    /// <summary>Whether a map in the Maps folder has it: one the game plays, and no campaign, whose missions aren't listed.</summary>
    bool isAdded(std::string_view gamePath) const;
    /// <summary>How many bytes <see cref="read"/> gives of <paramref name="gamePath"/>; none when it isn't there.</summary>
    std::optional<size_t> sizeOf(std::string_view gamePath) const;

    /// <summary>
    /// The names, in lower case and in order, of what <paramref name="folder"/> (<c>data\terrain</c>) has with
    /// <paramref name="extension"/>, without it: loose files, archived ones, or the added maps'.
    /// </summary>
    std::vector<std::string> looseNames(std::string_view folder, std::string_view extension) const;
    std::vector<std::string> archivedNames(std::string_view folder, std::string_view extension) const;
    std::vector<std::string> addedNames(std::string_view folder, std::string_view extension) const;
    /// <summary>The maps in the game's Maps folder.</summary>
    const std::vector<AddedMap>& addedMaps() const { return _addedMaps; }

private:
    /// <summary>Where an archived file is.</summary>
    struct Entry
    {
        size_t archive = 0;
        size_t offset = 0;
        /// <summary>The bytes stored, and those they unpack to: the same when it isn't packed.</summary>
        size_t stored = 0;
        size_t unpacked = 0;
    };

    /// <summary>Where an added map's file is.</summary>
    struct AddedEntry
    {
        size_t package = 0;
        size_t size = 0;
    };

    void readDirectory(const std::filesystem::path& archive);
    void readAddedMaps();
    std::optional<std::vector<uint8_t>> readAdded(const std::string& path) const;
    CString loosePath(std::string_view gamePath) const;

    CString _folder;
    std::vector<std::filesystem::path> _archives;
    /// <summary>The archives' files by their paths in lower case; the first archive's, of two with one path.</summary>
    std::map<std::string, Entry, std::less<>> _entries;
    std::vector<std::filesystem::path> _packages;
    std::vector<AddedMap> _addedMaps;
    /// <summary>The added maps' files by their paths in lower case.</summary>
    std::map<std::string, AddedEntry, std::less<>> _added;
    /// <summary>The package last read, and which it is: a map's files are read one after another.</summary>
    mutable std::optional<std::pair<size_t, MCMapPackage::MCPackage>> _lastPackage;
};
