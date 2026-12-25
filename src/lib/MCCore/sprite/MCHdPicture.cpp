#include "stdafx.h"
#include "sprite/MCHdPicture.h"
#include "lib/MCPackArchive.h"
#include "sprite/MCBc7.h"
#include "sprite/MCHdfFile.h"
#include "zstd.h"

namespace
{
    constexpr const char* ArchiveExtension = ".hda";
    constexpr const char* DictionariesFile = "dicts.hdd";
    constexpr size_t Channels = 4;
    constexpr size_t AlphaAt = 3;
    /// <summary>The bytes an original pixel's index and mark take after a frame's colours.</summary>
    constexpr size_t IndexBytes = 2;
    /// <summary>The least alpha that counts as drawn, below which a picture's edge is cut off.</summary>
    constexpr uint8_t DrawnAlpha = 8;
    /// <summary>The longest side read, over any the pack has.</summary>
    constexpr int32_t MostSide = 8192;
    /// <summary>The largest frame file read: over twice one of those sides' colours.</summary>
    constexpr size_t MostFileBytes = size_t{2} * MostSide * MostSide;

    /// <summary>A little-endian value of <paramref name="size"/> bytes at <paramref name="at"/>.</summary>
    uint32_t Little(std::span<const uint8_t> bytes, size_t at, size_t size)
    {
        uint32_t value = 0;

        for (size_t i = 0; i < size; ++i)
        {
            value |= static_cast<uint32_t>(bytes[at + i]) << (CHAR_BIT * i);
        }

        return value;
    }

    /// <summary>Reads <paramref name="bytes"/> of <paramref name="file"/> from <paramref name="at"/>; how many it had.</summary>
    size_t ReadFrom(std::ifstream& file, uint64_t at, std::span<uint8_t> bytes)
    {
        file.clear();
        file.seekg(static_cast<std::streamoff>(at));
        file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return static_cast<size_t>(file.gcount());
    }

    /// <summary>The picture in frame file <paramref name="bytes"/> (MCHdfFile), its see-through edges cut off.</summary>
    std::expected<MCHdPicture, std::string> PictureOf(std::span<const uint8_t> bytes)
    {
        if (bytes.size() < MCHdfFile::HeaderBytes || !std::ranges::equal(MCHdfFile::Magic, bytes.first(4)))
        {
            return std::unexpected(std::string("not an HD frame"));
        }

        const uint32_t version = Little(bytes, 4, 2);
        const uint32_t format = Little(bytes, 6, 1);
        const auto scale = static_cast<int32_t>(Little(bytes, 7, 1));
        const auto originalWidth = static_cast<int32_t>(Little(bytes, 8, 2));
        const auto originalHeight = static_cast<int32_t>(Little(bytes, 10, 2));
        const size_t colourBytes = Little(bytes, 12, 4);

        if ((version != MCHdfFile::Version && version != MCHdfFile::MarkedVersion) ||
            (format != MCHdfFile::Bc7 && format != MCHdfFile::Bc7Blended))
        {
            return std::unexpected(std::format("an HD frame of version {} and format {}", version, format));
        }

        const int32_t width = originalWidth * scale;
        const int32_t height = originalHeight * scale;

        if (width <= 0 || height <= 0 || width > MostSide || height > MostSide)
        {
            return std::unexpected(std::format("a {}x{} frame at {}x", originalWidth, originalHeight, scale));
        }

        const size_t blocks = static_cast<size_t>(MCBc7::Padded(width) / MCBc7::BlockSide) *
                              static_cast<size_t>(MCBc7::Padded(height) / MCBc7::BlockSide);
        const size_t indices = static_cast<size_t>(originalWidth) * static_cast<size_t>(originalHeight) * IndexBytes;

        if (colourBytes != blocks * MCBc7::BlockBytes || bytes.size() != MCHdfFile::HeaderBytes + colourBytes + indices)
        {
            return std::unexpected(std::format("a {}x{} frame at {}x with {} colour bytes in {}", originalWidth,
                                               originalHeight, scale, colourBytes, bytes.size()));
        }

        const std::vector<uint8_t> whole =
            MCBc7::Decode(bytes.subspan(MCHdfFile::HeaderBytes, colourBytes), width, height);
        const size_t rowBytes = static_cast<size_t>(width) * Channels;
        int32_t left = width;
        int32_t top = height;
        int32_t right = 0;
        int32_t bottom = 0;

        for (int32_t y = 0; y < height; ++y)
        {
            for (int32_t x = 0; x < width; ++x)
            {
                if (whole[static_cast<size_t>(y) * rowBytes + static_cast<size_t>(x) * Channels + AlphaAt] >=
                    DrawnAlpha)
                {
                    left = std::min(left, x);
                    right = std::max(right, x + 1);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y + 1);
                }
            }
        }

        if (left >= right)
        {
            return std::unexpected(std::string("an HD frame with nothing drawn"));
        }

        MCHdPicture picture{.Width = right - left, .Height = bottom - top, .Scale = scale, .Rgba = {}};
        picture.Rgba.reserve(static_cast<size_t>(picture.Width) * static_cast<size_t>(picture.Height) * Channels);

        for (int32_t y = top; y < bottom; ++y)
        {
            const auto row = whole.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(y) * rowBytes);
            picture.Rgba.insert(picture.Rgba.end(), row + static_cast<ptrdiff_t>(left * Channels),
                                row + static_cast<ptrdiff_t>(right * Channels));
        }

        return picture;
    }
}

MCHdPictureReader::MCHdPictureReader(std::filesystem::path pack) : _Pack(std::move(pack))
{
    std::ifstream file(_Pack / DictionariesFile, std::ios::binary);

    if (!file)
    {
        return;
    }

    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    // Without them the archives that need them are refused, each saying so (ReadTable).
    if (auto read = MCZstd::Dictionaries::Read(bytes); read.has_value())
    {
        _Dictionaries = std::move(*read);
    }
}

auto MCHdPictureReader::Read(std::string_view archive, int32_t packet, int32_t frame) const
    -> std::expected<MCHdPicture, std::string>
{
    const std::filesystem::path path = _Pack / (std::string(archive) + ArchiveExtension);
    std::ifstream file(path, std::ios::binary | std::ios::ate);

    if (!file)
    {
        return std::unexpected(std::format("{}: not in the pack", archive));
    }

    const auto length = static_cast<uint64_t>(file.tellg());
    std::array<uint8_t, MCPackArchive::Magic.size()> magic{};

    if (ReadFrom(file, 0, magic) != magic.size() || magic != MCPackArchive::Magic)
    {
        return std::unexpected(std::format("{}: not a version 2 HD archive", archive));
    }

    const MCOptionalRef<const MCZstd::Dictionaries> dictionaries = MCOptionalOf(_Dictionaries);
    const std::expected<MCPackArchive::Table, std::string> table = MCPackArchive::ReadTable(
        archive, length, [&](uint64_t at, std::span<uint8_t> bytes) { return ReadFrom(file, at, bytes); },
        dictionaries);

    if (!table.has_value())
    {
        return std::unexpected(table.error());
    }

    const std::string name = std::format("{}\\{}.hdf", packet, frame);
    const std::optional<size_t> entry = MCPackArchive::KeyIndex(table->EntryKeys, MCPackArchive::PathKey(name));

    if (!entry.has_value())
    {
        return std::unexpected(std::format("{}: no {}", archive, name));
    }

    const MCPackArchive::Placed& placed = table->Entries[*entry];
    const MCPackArchive::Stream& stream = table->Streams[placed.Stream];
    std::vector<uint8_t> stored(stream.Stored);

    if (ReadFrom(file, stream.At, stored) != stored.size())
    {
        return std::unexpected(std::format("{}: {} cut short", archive, name));
    }

    const std::expected<std::vector<uint8_t>, std::string> unpacked =
        MCPackArchive::Unpack(stream, stored, dictionaries);

    if (!unpacked.has_value())
    {
        return std::unexpected(std::format("{}: {}: {}", archive, name, unpacked.error()));
    }

    std::expected<MCHdPicture, std::string> picture =
        PictureOf(std::span<const uint8_t>(*unpacked).subspan(placed.At, placed.Bytes));

    if (!picture.has_value())
    {
        return std::unexpected(std::format("{}: {}: {}", archive, name, picture.error()));
    }

    return picture;
}

std::expected<MCHdPicture, std::string> ReadHdPictureFile(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);

    if (!file)
    {
        return std::unexpected(std::string("no such file"));
    }

    const std::vector<uint8_t> packed((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const unsigned long long size = ZSTD_getFrameContentSize(packed.data(), packed.size());

    // Its size is checked before the room for it is made: a damaged file may say anything.
    if (size == ZSTD_CONTENTSIZE_UNKNOWN || size == ZSTD_CONTENTSIZE_ERROR || size > MostFileBytes)
    {
        return std::unexpected(std::string("not a packed HD frame"));
    }

    return MCZstd::Unpack(packed, static_cast<size_t>(size))
        .and_then([](const std::vector<uint8_t>& bytes) { return PictureOf(bytes); });
}
