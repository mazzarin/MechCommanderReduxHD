#pragma once

#include "lib/MCZstd.h"

/// <summary>
/// Port-only (Redux HD): the table of a version 2 archive of the HD art pack (SPEC-pack-v2.md): its entries, found by
/// their paths' keys, and the streams they are packed in. <see cref="MCFastFile"/> reads the game's archives by it, and
/// the map editor the pictures of its lists.
/// </summary>
namespace MCPackArchive
{
    /// <summary>A version 2 archive's magic, its first 4 bytes, and its header's bytes.</summary>
    inline constexpr std::array<uint8_t, 4> Magic = {'M', 'C', 'H', '2'};
    inline constexpr size_t HeaderBytes = 64;

    /// <summary>What a stream holds (SPEC-pack-v2.md's streams).</summary>
    enum class StreamKind : uint8_t
    {
        /// <summary>A packet's frames with their in-betweens and turn middles.</summary>
        Packet = 0,
        /// <summary>Every packet's first frames, together.</summary>
        Heads = 1,
        Tiles = 2,
        Pictures = 3,
    };

    /// <summary>
    /// A stream's place, sizes, codec and kind, and the dictionary it was packed against (its number in the pack's
    /// <c>dicts.hdd</c>; 0: none).
    /// </summary>
    struct Stream
    {
        uint64_t At = 0;
        uint32_t Stored = 0;
        uint32_t Unpacked = 0;
        uint8_t Codec = 0;
        StreamKind Kind = StreamKind::Packet;
        uint16_t Dictionary = 0;
    };

    /// <summary>An entry's stream, and where it lies in the stream unpacked.</summary>
    struct Placed
    {
        uint32_t Stream = 0;
        uint32_t At = 0;
        uint32_t Bytes = 0;
    };

    /// <summary>An archive's table, as read.</summary>
    struct Table
    {
        std::vector<Stream> Streams;
        /// <summary>The entries' keys, sorted, and each one's place (by the same index).</summary>
        std::vector<uint64_t> EntryKeys;
        std::vector<Placed> Entries;
        /// <summary>The folders' keys, sorted, each one's facts (start and bytes), and the facts.</summary>
        std::vector<uint64_t> FolderKeys;
        std::vector<std::pair<uint32_t, uint32_t>> FolderFacts;
        std::vector<uint8_t> Facts;
        /// <summary>Where the archive's names start in the file (0: none).</summary>
        uint64_t NamesAt = 0;
    };

    /// <summary>Reads the archive's bytes from a place in it into the span; how many were read.</summary>
    using ReadAt = std::function<size_t(uint64_t, std::span<uint8_t>)>;

    /// <summary>
    /// The table of the archive <paramref name="readAt"/> reads, of <paramref name="length"/> bytes and named
    /// <paramref name="fileName"/> in what's said of it, its streams' dictionaries among <paramref name="dictionaries"/>;
    /// or what is wrong with it: it is cut short or damaged, its rows lie outside it, or a stream names a dictionary
    /// that isn't there.
    /// </summary>
    std::expected<Table, std::string> ReadTable(std::string_view fileName, uint64_t length, const ReadAt& readAt,
                                                MCOptionalRef<const MCZstd::Dictionaries> dictionaries);

    /// <summary>
    /// <paramref name="stream"/>'s bytes <paramref name="stored"/> unpacked, against its dictionary among
    /// <paramref name="dictionaries"/> (ReadTable checked it is there); or what is wrong with them.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> Unpack(const Stream& stream, std::span<const uint8_t> stored,
                                                            MCOptionalRef<const MCZstd::Dictionaries> dictionaries);

    /// <summary>The key an entry or folder of <paramref name="path"/> is found by (XXH3-64 of it lower-cased).</summary>
    uint64_t PathKey(std::string_view path);

    /// <summary>The index of <paramref name="key"/> in sorted <paramref name="keys"/>, if there.</summary>
    std::optional<size_t> KeyIndex(std::span<const uint64_t> keys, uint64_t key);
}
