#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a JSON text people write by hand, with // and /* */
// comments and commas after a last value allowed: where each of its values stands, for a mistake's line, and the text
// with some of its values changed, everything else (comments, layout, order) as it was. The values are JSON for Modern
// C++'s, whose own writer drops comments and layout. Only the standard library and that: the map editor builds it
// (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "lib/MCOptionalRef.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A JSON value that keeps its members' order.</summary>
using MCOrderedJson = nlohmann::ordered_json;

/// <summary>A place in a text, both from 1.</summary>
struct MCTextPlace
{
    int32_t Line = 1;
    int32_t Column = 1;

    bool operator==(const MCTextPlace&) const = default;
};

/// <summary>
/// The places of a text's bytes, for a reader that asks for many: the text is gone through once, whether it has lines or
/// is all on one.
/// </summary>
class MCTextPlaces
{
public:
    explicit MCTextPlaces(std::string_view text);

    /// <summary>The place of byte <paramref name="offset"/>.</summary>
    MCTextPlace Of(size_t offset) const;

private:
    size_t _size = 0;
    /// <summary>The first byte of each line but the first.</summary>
    std::vector<size_t> _lineStarts;
    /// <summary>The bytes that go on with a letter begun before them, which a column doesn't count.</summary>
    std::vector<size_t> _restsOfLetters;
};

/// <summary>What is wrong with a text, and where.</summary>
struct MCTextMistake
{
    MCTextPlace At;
    std::string What;

    bool operator==(const MCTextMistake&) const = default;
};

/// <summary>A value of a JSON text and where it stands.</summary>
struct MCJsonNode
{
    /// <summary>The value's bytes in the text: the first, and the one after its last.</summary>
    size_t Start = 0;
    size_t End = 0;
    /// <summary>Its name's first byte, and its name, as a member of an object.</summary>
    size_t KeyStart = 0;
    std::string Key;
    /// <summary>The whole value.</summary>
    MCOrderedJson Value;
    /// <summary>An object's members or an array's values, in the text's order.</summary>
    std::vector<MCJsonNode> Items;

    /// <summary>The member <paramref name="key"/>, or null.</summary>
    MCOptionalRef<const MCJsonNode> Find(std::string_view key) const;
};

namespace MCJsonText
{
    /// <summary>The deepest a text's values go.</summary>
    inline constexpr int32_t DepthMost = 32;

    /// <summary>
    /// Reads <paramref name="text"/>, or its first mistake. A name given twice in one object is a mistake: which of the
    /// two counts would be a guess.
    /// </summary>
    std::expected<MCJsonNode, MCTextMistake> Read(std::string_view text);

    /// <summary>The place of byte <paramref name="offset"/> of <paramref name="text"/>.</summary>
    MCTextPlace PlaceOf(std::string_view text, size_t offset);

    /// <summary><paramref name="value"/> on one line, spaced as a text written by hand.</summary>
    std::string OnOneLine(const MCOrderedJson& value);

    /// <summary>
    /// <paramref name="value"/> as a new text: the outermost object's members a line each, a list of things a line a
    /// thing, and what is inside one on its line as long as it fits.
    /// </summary>
    std::string Written(const MCOrderedJson& value);

    /// <summary>Whether two values say the same, an object's members in any order.</summary>
    bool Same(const MCOrderedJson& a, const MCOrderedJson& b);

    /// <summary>Whether an object of a text is another kind of thing after a change than before it.</summary>
    using MCIsAnother = std::function<bool(const MCOrderedJson& before, const MCOrderedJson& after)>;

    /// <summary>How <see cref="Changed"/> treats a text whose members mean more than their values.</summary>
    struct MCChange
    {
        /// <summary>
        /// The member of the outermost object whose own members' order says something: they're put in the new order, each
        /// with its comments. None: empty.
        /// </summary>
        std::string_view Ordered = {};
        /// <summary>
        /// Which objects lose the members only the text has, as their new kind mayn't have them. None: empty.
        /// </summary>
        MCIsAnother IsAnother = {};
    };

    /// <summary>
    /// <paramref name="text"/> changed to say <paramref name="after"/> where it said <paramref name="before"/>: a value
    /// that is the same in both keeps its bytes, and so does a member that is in neither (one the text spells out though
    /// it needn't). A member taken away goes with the comments above it and on its line; a new one follows the member
    /// it follows in <paramref name="after"/>, laid out as its neighbours are. Members stay in the text's order, and a value
    /// that moved in its list takes its comments along. Without a text that reads, or one of another kind of value,
    /// <see cref="Written"/>.
    /// </summary>
    std::string Changed(std::string_view text, const MCOrderedJson& before, const MCOrderedJson& after,
                        const MCChange& how = {});

    /// <summary>The comments of <paramref name="text"/> in their order, none in one that doesn't read.</summary>
    std::vector<std::string> Comments(std::string_view text);

    /// <summary>The comments of <paramref name="before"/> that <paramref name="after"/> hasn't.</summary>
    std::vector<std::string> LostComments(std::string_view before, std::string_view after);
}
