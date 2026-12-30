#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a FIT file's text, to read entries of and write again with
// a few changed, its other lines as they are: how the map editor makes a mission's own profiles, shop and starting force
// of the game's (mission/MCUnitEquipment.h, mission/MCMissionForce.h). The game reads its files with MCFitIniFile. Only
// the standard library: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>An entry of a FIT file.</summary>
struct MCFitEntry
{
    std::string Block;
    /// <summary>Its type as written: "uc", "f[3]".</summary>
    std::string Type;
    std::string Name;
    /// <summary>
    /// Its value with its quotes, without the comment after it; a list's further lines follow the first, each after a line
    /// feed.
    /// </summary>
    std::string Value;

    bool operator==(const MCFitEntry&) const = default;
};

/// <summary>
/// A FIT file's lines by its blocks. As the game reads them, a block's name is the first's of that name, an entry's the
/// first's in it, whatever its capitals.
/// </summary>
class MCFitText
{
public:
    explicit MCFitText(std::string_view text);

    [[nodiscard]] bool HasBlock(std::string_view block) const;
    /// <summary>Its blocks' names in its order, each once.</summary>
    [[nodiscard]] std::vector<std::string> Blocks() const;
    /// <summary>The entries the game finds in it, in its order: of two alike, the first.</summary>
    [[nodiscard]] std::vector<MCFitEntry> Entries() const;
    /// <summary>
    /// The value of <paramref name="block"/>'s entry <paramref name="name"/>, without its quotes and the comment after it;
    /// none without the entry.
    /// </summary>
    [[nodiscard]] std::optional<std::string> Value(std::string_view block, std::string_view name) const;
    /// <summary>The number that value starts with; none for another or without the entry.</summary>
    [[nodiscard]] std::optional<double> Number(std::string_view block, std::string_view name) const;

    /// <summary>
    /// Writes <paramref name="value"/>, a text's with its quotes, as the entry <paramref name="name"/>, which is added,
    /// with the type <paramref name="type"/> ("l", a whole number), to a file without it. A list's value may have further
    /// lines (<see cref="MCFitEntry::Value"/>).
    /// </summary>
    void Set(std::string_view block, std::string_view type, std::string_view name, std::string_view value);
    /// <summary>Takes out the entry <paramref name="name"/>, which needn't be there.</summary>
    void Remove(std::string_view block, std::string_view name);
    /// <summary>Takes out the blocks whose names <paramref name="goes"/> says, with their lines.</summary>
    void RemoveBlocks(const std::function<bool(std::string_view)>& goes);
    /// <summary>Adds the lines of <paramref name="lines"/>, blocks each ending in a blank line, as its last.</summary>
    void Add(std::string_view lines);

    [[nodiscard]] std::string Text() const;

private:
    /// <summary>The line of an entry; none without it.</summary>
    [[nodiscard]] std::optional<size_t> Find(std::string_view block, std::string_view name) const;
    /// <summary>The line after the last of the entry at <paramref name="line"/>, a list's having more than one.</summary>
    [[nodiscard]] size_t EndOf(size_t line) const;

    /// <summary>The lines without their ends.</summary>
    std::vector<std::string> _Lines;
    /// <summary>What ends a line: the first line's.</summary>
    std::string _LineEnd;
};
