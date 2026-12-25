#include "stdafx.h"
#include "lib/MCPackArchive.h"
#include "lib/MCInflate.h"

// xxHash, header-only: its functions inline in this file alone.
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    constexpr uint16_t Format = 2;
    constexpr size_t FolderRowBytes = 16;
    constexpr size_t StreamRowBytes = 24;
    /// <summary>Where a stream's row holds its kind (MCPackArchive::StreamKind).</summary>
    constexpr size_t StreamRowKindAt = 17;
    /// <summary>Where a stream's row holds the number of the dictionary it was packed against (0: none).</summary>
    constexpr size_t StreamRowDictionaryAt = 18;
    constexpr size_t EntryRowBytes = 20;

    /// <summary>A stream's codec (SPEC-pack-v2.md's streams).</summary>
    enum class Codec : uint8_t
    {
        Stored = 0,
        Deflate = 1,
        Zstd = 2,
    };

    /// <summary>
    /// The most bytes a version 2 table or stream may unpack to (a malformed pack can't make the game allocate more);
    /// the builder cuts a packet's stream well below it.
    /// </summary>
    constexpr uint32_t MostUnpackedBytes = 256u << 20;

    /// <summary>A little-endian value at <paramref name="at"/> of <paramref name="bytes"/>, which must hold it.</summary>
    template <typename T> T ValueAt(std::span<const uint8_t> bytes, size_t at)
    {
        T value{};
        std::memcpy(&value, bytes.data() + at, sizeof(T));
        return value;
    }

    /// <summary>
    /// <paramref name="stored"/> unpacked by <paramref name="codec"/> to <paramref name="size"/> bytes, against
    /// <paramref name="dictionary"/> (Zstandard's alone; the table's checks keep it from any other codec).
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> UnpackBytes(
        uint8_t codec, std::span<const uint8_t> stored, size_t size,
        MCOptionalRef<const MCZstd::Dictionary> dictionary = std::nullopt)
    {
        switch (static_cast<Codec>(codec))
        {
            case Codec::Stored:
            {
                if (stored.size() != size)
                {
                    return std::unexpected(std::format("{} bytes stored where {} are said", stored.size(), size));
                }

                return std::vector<uint8_t>(stored.begin(), stored.end());
            }
            case Codec::Deflate:
                return MCInflate::Inflate(stored, size);
            case Codec::Zstd:
                return MCZstd::Unpack(stored, size, dictionary);
        }

        return std::unexpected(std::format("codec {} isn't one this build reads", codec));
    }
}

auto MCPackArchive::ReadTable(std::string_view fileName, uint64_t length, const ReadAt& readAt,
                              MCOptionalRef<const MCZstd::Dictionaries> dictionaries)
    -> std::expected<Table, std::string>
{
    std::array<uint8_t, HeaderBytes> head{};

    if (readAt(0, head) != head.size())
    {
        return std::unexpected(std::format("{}: a version 2 header cut short", fileName));
    }

    const std::span<const uint8_t> header = head;
    const auto format = ValueAt<uint16_t>(header, 4);
    const auto tableStored = ValueAt<uint32_t>(header, 8);
    const auto tableUnpacked = ValueAt<uint32_t>(header, 12);
    const auto tableCodec = ValueAt<uint8_t>(header, 16);
    const auto folders = ValueAt<uint32_t>(header, 20);
    const auto streams = ValueAt<uint32_t>(header, 24);
    const auto entries = ValueAt<uint32_t>(header, 28);
    const auto factsBytes = ValueAt<uint32_t>(header, 32);
    const auto dataAt = ValueAt<uint64_t>(header, 40);
    const auto tableHash = ValueAt<uint64_t>(header, 48);

    if (format != Format)
    {
        return std::unexpected(std::format("{}: archive format {}, this build reads {}", fileName, format, Format));
    }

    const uint64_t rows = uint64_t{folders} * FolderRowBytes + uint64_t{streams} * StreamRowBytes +
                          uint64_t{entries} * EntryRowBytes + factsBytes;

    if (tableUnpacked > MostUnpackedBytes || rows != tableUnpacked || HeaderBytes + uint64_t{tableStored} > length ||
        dataAt < HeaderBytes + uint64_t{tableStored} || dataAt > length)
    {
        return std::unexpected(
            std::format("{}: a table of {} bytes ({} stored) that doesn't fit its counts or the file", fileName,
                        tableUnpacked, tableStored));
    }

    std::vector<uint8_t> stored(tableStored);

    if (readAt(HeaderBytes, stored) != stored.size())
    {
        return std::unexpected(std::format("{}: its table cut short", fileName));
    }

    std::expected<std::vector<uint8_t>, std::string> unpacked = UnpackBytes(tableCodec, stored, tableUnpacked);

    if (!unpacked.has_value())
    {
        return std::unexpected(std::format("{}: its table: {}", fileName, unpacked.error()));
    }

    const std::span<const uint8_t> bytes = *unpacked;

    if (XXH3_64bits(bytes.data(), bytes.size()) != tableHash)
    {
        return std::unexpected(std::format("{}: its table doesn't match its hash", fileName));
    }

    Table table;
    table.NamesAt = ValueAt<uint64_t>(header, 56);
    size_t at = 0;
    table.FolderKeys.reserve(folders);
    table.FolderFacts.reserve(folders);

    for (uint32_t i = 0; i < folders; ++i, at += FolderRowBytes)
    {
        const auto start = ValueAt<uint32_t>(bytes, at + 8);
        const auto size = ValueAt<uint32_t>(bytes, at + 12);

        if (uint64_t{start} + size > factsBytes)
        {
            return std::unexpected(std::format("{}: folder {}'s facts lie outside the facts", fileName, i));
        }

        table.FolderKeys.push_back(ValueAt<uint64_t>(bytes, at));
        table.FolderFacts.emplace_back(start, size);
    }

    table.Streams.reserve(streams);

    for (uint32_t i = 0; i < streams; ++i, at += StreamRowBytes)
    {
        const Stream stream{.At = ValueAt<uint64_t>(bytes, at),
                            .Stored = ValueAt<uint32_t>(bytes, at + 8),
                            .Unpacked = ValueAt<uint32_t>(bytes, at + 12),
                            .Codec = ValueAt<uint8_t>(bytes, at + 16),
                            .Kind = static_cast<StreamKind>(ValueAt<uint8_t>(bytes, at + StreamRowKindAt)),
                            .Dictionary = ValueAt<uint16_t>(bytes, at + StreamRowDictionaryAt)};

        // Its place first, so a place near the end of 64 bits can't come round to a small one with the size added.
        if (stream.At < dataAt || stream.At > length || stream.Stored > length - stream.At ||
            stream.Unpacked > MostUnpackedBytes)
        {
            return std::unexpected(std::format("{}: stream {} lies outside the data", fileName, i));
        }

        // A dictionary is Zstandard's alone, and must be one the pack's dicts.hdd holds: without it the stream can't
        // be unpacked, so the archive is refused whole here rather than an entry at a time later.
        if (stream.Dictionary != 0 && static_cast<Codec>(stream.Codec) != Codec::Zstd)
        {
            return std::unexpected(std::format("{}: stream {} names dictionary {} with codec {}, which takes none",
                                               fileName, i, stream.Dictionary, stream.Codec));
        }

        if (stream.Dictionary != 0 && (!dictionaries.has_value() || !dictionaries->get().Find(stream.Dictionary)))
        {
            return std::unexpected(
                std::format("{}: stream {} is packed against dictionary {}, which the pack's dicts.hdd lacks", fileName,
                            i, stream.Dictionary));
        }

        table.Streams.push_back(stream);
    }

    table.EntryKeys.reserve(entries);
    table.Entries.reserve(entries);

    for (uint32_t i = 0; i < entries; ++i, at += EntryRowBytes)
    {
        const Placed placed{.Stream = ValueAt<uint32_t>(bytes, at + 8),
                            .At = ValueAt<uint32_t>(bytes, at + 12),
                            .Bytes = ValueAt<uint32_t>(bytes, at + 16)};

        if (placed.Stream >= table.Streams.size() ||
            uint64_t{placed.At} + placed.Bytes > table.Streams[placed.Stream].Unpacked)
        {
            return std::unexpected(std::format("{}: entry {} lies outside its stream", fileName, i));
        }

        table.EntryKeys.push_back(ValueAt<uint64_t>(bytes, at));
        table.Entries.push_back(placed);
    }

    if (!std::ranges::is_sorted(table.EntryKeys) || !std::ranges::is_sorted(table.FolderKeys))
    {
        return std::unexpected(std::format("{}: its keys aren't in order", fileName));
    }

    table.Facts.assign(bytes.begin() + static_cast<ptrdiff_t>(at), bytes.end());
    return table;
}

auto MCPackArchive::Unpack(const Stream& stream, std::span<const uint8_t> stored,
                           MCOptionalRef<const MCZstd::Dictionaries> dictionaries)
    -> std::expected<std::vector<uint8_t>, std::string>
{
    const MCOptionalRef<const MCZstd::Dictionary> dictionary =
        stream.Dictionary != 0 && dictionaries.has_value() ? dictionaries->get().Find(stream.Dictionary) : std::nullopt;
    return UnpackBytes(stream.Codec, stored, stream.Unpacked, dictionary);
}

uint64_t MCPackArchive::PathKey(std::string_view path)
{
    std::string lower(path);

    for (char& c : lower)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }

    return XXH3_64bits(lower.data(), lower.size());
}

std::optional<size_t> MCPackArchive::KeyIndex(std::span<const uint64_t> keys, uint64_t key)
{
    const auto found = std::ranges::lower_bound(keys, key);
    return found != keys.end() && *found == key ? std::optional<size_t>(static_cast<size_t>(found - keys.begin()))
                                                : std::nullopt;
}
