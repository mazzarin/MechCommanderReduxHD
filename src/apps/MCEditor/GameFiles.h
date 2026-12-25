#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only (Redux HD): the game's files as the game finds them: loose in its folder, or else in an archive beside
/// SYSTEM.CFG (*.FST), where the game's own maps and missions are. A file is named by its path in the game folder, such
/// as <c>data\terrain\starbase.elv</c>, in any case.
/// </summary>
/// <remarks>
/// 1998's editor opened loose files alone, so a player's install had none of the game's maps to open. The archives'
/// directories are read once, when this is made.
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
    /// <summary>How many bytes <see cref="read"/> gives of <paramref name="gamePath"/>; none when it isn't there.</summary>
    std::optional<size_t> sizeOf(std::string_view gamePath) const;

    /// <summary>
    /// The names, in lower case and in order, of what <paramref name="folder"/> (<c>data\terrain</c>) has with
    /// <paramref name="extension"/>, without it: loose files, or archived ones.
    /// </summary>
    std::vector<std::string> looseNames(std::string_view folder, std::string_view extension) const;
    std::vector<std::string> archivedNames(std::string_view folder, std::string_view extension) const;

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

    void readDirectory(const std::filesystem::path& archive);
    CString loosePath(std::string_view gamePath) const;

    CString _folder;
    std::vector<std::filesystem::path> _archives;
    /// <summary>The archives' files by their paths in lower case; the first archive's, of two with one path.</summary>
    std::map<std::string, Entry, std::less<>> _entries;
};
