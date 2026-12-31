#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "How changes are read and joined"): what a mod changes of the game,
// value by value, and several mods' changes made to the game's files together. A mod's author changes a few lines and
// sends whole files, so each file is compared with the game's own; a value goes by what names it (a part's number, a
// block's name, the thing sold), never by its place in its file. Only the standard library and other files as plain: the
// map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "logistics/MCModPackage.h"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>What a change of a mod's is to.</summary>
enum class MCModKind : uint8_t
{
    /// <summary>A value of a part the game uses: Item is its number, Name its column (<see cref="MCModParts"/>).</summary>
    PartValue,
    /// <summary>A part the game leaves unused, or one made another form of part: Item is its number, Now its whole row.</summary>
    Part,
    /// <summary>A value of a block file: Item is the block, Name the value's.</summary>
    Entry,
    /// <summary>All a unit carries (its [InventoryInfo] and [Item:n]), which only makes sense together.</summary>
    Equipment,
    /// <summary>A thing in a shop's list: Item is its kind and what names it, Now its lines; without Now it's not sold.</summary>
    Sold,
    /// <summary>The same in the list of parts a company or a new campaign has.</summary>
    Stock,
    /// <summary>A part's place in the order shops show: Item is its number.</summary>
    Order,
    /// <summary>The part a picture's number is of: Item is that number.</summary>
    Picture,
    /// <summary>The points a new campaign starts with.</summary>
    Points,
    /// <summary>The 'Mechs, vehicles and pilots a new campaign starts with, all together.</summary>
    Company,
    /// <summary>A file used whole: Now is its SHA-256.</summary>
    File
};

struct MCModChange
{
    MCModKind Kind = MCModKind::File;
    std::string Path;
    std::string Item;
    std::string Name;
    /// <summary>An entry's type in its file.</summary>
    std::string Type;
    /// <summary>The game's own; none for something the game hasn't.</summary>
    std::optional<std::string> Was;
    /// <summary>The mod's; none for something it takes away.</summary>
    std::optional<std::string> Now;

    bool operator==(const MCModChange&) const = default;
};

/// <summary>A mod read against the game.</summary>
struct MCModRead
{
    MCModPackage::MCFacts Facts;
    std::vector<MCModChange> Changes;
    /// <summary>What isn't used of it: files, and values that would stop a mission.</summary>
    std::vector<MCModPackage::MCLeftOut> LeftOut;
    /// <summary>Its files without some of the game's values, which stay the game's: an author is told, nothing is lost.</summary>
    std::vector<MCModPackage::MCLeftOut> Lacking;
    /// <summary>Its files that changes of the kinds File and Company are of, by their paths.</summary>
    std::map<std::string, std::vector<uint8_t>, std::less<>> Files;
};

/// <summary>A thing two mods change differently.</summary>
struct MCModClash
{
    MCModKind Kind = MCModKind::File;
    std::string Path;
    std::string Item;
    /// <summary>The values' names; none when it's all of it.</summary>
    std::vector<std::string> Names;
    /// <summary>The mod whose change is used, and the one whose isn't, by their places in the list.</summary>
    size_t Used = 0;
    size_t Unused = 0;

    bool operator==(const MCModClash&) const = default;
};

/// <summary>The game's files with mods' changes.</summary>
struct MCModJoined
{
    /// <summary>Each file that differs from the game's own, whole, by its path.</summary>
    std::map<std::string, std::vector<uint8_t>, std::less<>> Files;
    std::vector<MCModClash> Clashes;
    /// <summary>
    /// With mods from outside: the files a campaign starts from as their changes alone make them, with sales whose files
    /// are gone, to know by name what their shop sold. Never to play.
    /// </summary>
    std::map<std::string, std::vector<uint8_t>, std::less<>> Starts;
    /// <summary>What wasn't taken of mods from outside (<see cref="MCModChanges::JoinChecked"/>).</summary>
    std::vector<MCModPackage::MCLeftOut> LeftOut;
};

namespace MCModChanges
{
    /// <summary>What <paramref name="mod"/> changes of <paramref name="base"/>.</summary>
    MCModRead Read(MCModPackage::MCMod mod, const MCModBase& base);

    /// <summary>The changes of <paramref name="mods"/> made together, where two differ the one's higher in the list.</summary>
    MCModJoined Join(std::span<const MCModRead> mods, const MCModBase& base);

    /// <summary>
    /// The same for mods from outside, as in a save someone sent: what they make is read again as a mod's own files are, and
    /// what the game can't take of it is left out.
    /// </summary>
    MCModJoined JoinChecked(std::span<const MCModRead> mods, const MCModBase& base);

    /// <summary>
    /// Whether <paramref name="change"/> is one <see cref="Read"/> could have made: of its file's form, its thing's number
    /// and its lines as that form has them. What its values may be is <see cref="JoinChecked"/>'s to look at.
    /// </summary>
    bool IsWhole(const MCModChange& change);

    /// <summary>The hex digits of a <see cref="Fingerprint"/>.</summary>
    inline constexpr size_t FingerprintDigits = 16;

    /// <summary>
    /// What tells one mod from another by what it changes alone, never its name, its authors or its folder: a report says it
    /// (MCTelemetry). A folder, its zip and a save's record of it have one.
    /// </summary>
    std::string Fingerprint(const MCModRead& mod);

    /// <summary>
    /// Whether two values say the same: "15" and "15.0", "T" and "true", whatever blanks they're written with.
    /// </summary>
    bool SaysSame(std::string_view a, std::string_view b);
}

/// <summary>The rows of the parts list (data/objects/compbas.csv).</summary>
class MCModParts
{
public:
    static constexpr std::string_view Path = "data/objects/compbas.csv";

    explicit MCModParts(std::string_view table);

    /// <summary>A line's fields as the game splits it (MCMasterComponent::InitExcel): it skips an empty one.</summary>
    static std::vector<std::string> FieldsOf(std::string_view row);
    /// <summary>A row's fields; none for one past the last.</summary>
    [[nodiscard]] std::vector<std::string> Fields(size_t part) const;
    [[nodiscard]] size_t Count() const { return _Rows.size(); }
    /// <summary>Whether the game uses the part: its row isn't "undefined".</summary>
    [[nodiscard]] bool IsUsed(size_t part) const;
    /// <summary>The part's name; empty for one it doesn't use.</summary>
    [[nodiscard]] std::string NameOf(size_t part) const;
    [[nodiscard]] std::string Row(size_t part) const;
    void SetRow(size_t part, std::string_view row);
    void SetField(size_t part, size_t field, std::string_view value);
    /// <summary>The numbers of the actuators and anti-missile systems, which the lines above the rows give.</summary>
    [[nodiscard]] std::vector<int32_t> SpecialParts() const;
    [[nodiscard]] std::string Text() const;

    /// <summary>What a column holds, and between which numbers.</summary>
    struct MCColumn
    {
        std::string_view Name;
        /// <summary>Its values are words or a name.</summary>
        bool IsText = false;
        double Least = 0;
        double Most = 0;
    };

    /// <summary>The columns the game reads of a part of <paramref name="form"/>, by their places.</summary>
    static std::vector<MCColumn> ColumnsOf(std::string_view form);

private:
    std::vector<std::string> _Header;
    std::vector<std::string> _Rows;
    std::vector<std::string> _Rest;
};
