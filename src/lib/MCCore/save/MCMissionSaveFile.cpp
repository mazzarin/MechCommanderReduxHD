#include "stdafx.h"
#include "save/MCMissionSaveFile.h"
#include "lib/MCPacketFile.h"
#include "platform/MCFileSystem.h"
#include "update/MCUpdateDisk.h"

#define XXH_INLINE_ALL
#include <xxhash.h>

namespace
{
    /// <summary>The most a part unpacks to: over ten times the largest mission's battle.</summary>
    constexpr int32_t MostUnpacked = 128 << 20;
    /// <summary>Between a part's first line, its name and checksum, and its bytes.</summary>
    constexpr char LineEnd = '\n';
    /// <summary>The part that holds the header's checksum (Pack's and Read's own, never among Parts).</summary>
    constexpr std::string_view HeaderPart = "header";

    /// <summary>The checksum of part <paramref name="name"/>'s bytes, its name in it: one misnamed is damaged too.</summary>
    std::string SumOf(std::string_view name, std::span<const uint8_t> bytes)
    {
        const XXH64_hash_t named = XXH3_64bits(name.data(), name.size());
        return std::format("{:016x}", static_cast<uint64_t>(XXH3_64bits_withSeed(bytes.data(), bytes.size(), named)));
    }

    std::span<const uint8_t> BytesOf(std::string_view text)
    {
        return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
    }

    std::string_view TextOf(std::span<const uint8_t> bytes)
    {
        return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }
}

auto MCMissionSaveFile::Part(std::string_view name) const -> std::optional<std::span<const uint8_t>>
{
    const auto found = std::ranges::find(Parts, name, [](const auto& part) -> std::string_view { return part.first; });
    return found != Parts.end() ? std::optional(std::span<const uint8_t>(found->second)) : std::nullopt;
}

auto MCMissionSaveFile::Text(std::string_view name) const -> std::optional<std::string_view>
{
    return Part(name).transform(TextOf);
}

auto MCMissionSaveFile::Add(std::string_view name, std::span<const uint8_t> bytes) -> void
{
    Parts.emplace_back(std::string(name), std::vector<uint8_t>(bytes.begin(), bytes.end()));
}

auto MCMissionSaveFile::Add(std::string_view name, std::string_view text) -> void
{
    Add(name, BytesOf(text));
}

auto MCMissionSaveFile::Pack() const -> std::expected<std::vector<uint8_t>, std::string>
{
    MCPacketFile file;
    file.Open("a mission save", MCFileMode::CreateInMemory);
    // The file's own checksum isn't used: one byte wrong anywhere would hide every part.
    file.Reserve(static_cast<int32_t>(Parts.size()) + 2, false);
    const auto write = [&file](int32_t packet, std::span<const uint8_t> bytes)
    {
        std::vector<uint8_t> whole(bytes.begin(), bytes.end());
        return file.WritePacket(packet, whole, MCPacketStorage::Nul) > 0;
    };

    if (!write(0, BytesOf(Header)))
    {
        return std::unexpected("its header wasn't written");
    }

    const auto writePart = [&write](size_t packet, std::string_view name, std::span<const uint8_t> bytes)
    {
        const std::string line = std::format("{} {}{}", name, SumOf(name, bytes), LineEnd);
        std::vector<uint8_t> whole(line.begin(), line.end());
        whole.insert(whole.end(), bytes.begin(), bytes.end());
        return write(static_cast<int32_t>(packet), whole);
    };

    for (size_t i = 0; i < Parts.size(); i++)
    {
        const auto& [name, bytes] = Parts[i];

        if (!writePart(i + 1, name, bytes))
        {
            return std::unexpected(std::format("its part {} wasn't written", name));
        }
    }

    // The header is a FIT from its first byte, as LOAD GAME reads it: its checksum is a part of its own.
    if (!writePart(Parts.size() + 1, HeaderPart, BytesOf(SumOf(HeaderPart, BytesOf(Header)))))
    {
        return std::unexpected("its header's checksum wasn't written");
    }

    std::vector<uint8_t> packed = file.CloseToImage();

    if (file.WriteFailed())
    {
        return std::unexpected("there was no room for it");
    }

    return packed;
}

auto MCMissionSaveFile::HeaderWhole() const -> bool
{
    return !std::ranges::contains(Damaged, HeaderPart);
}

auto MCMissionSaveFile::Write(const std::filesystem::path& path) const -> bool
{
    return Write(*MakeDisk(), path);
}

auto MCMissionSaveFile::Write(MCUpdateDisk& disk, const std::filesystem::path& path) const -> bool
{
    const std::expected<std::vector<uint8_t>, std::string> packed = Pack();

    if (!packed.has_value())
    {
        SDL_Log("Mission save: %s isn't written: %s", MCFileSystem::ToUtf8(path).c_str(), packed.error().c_str());
        return false;
    }

    if (packed->size() > MostBytes)
    {
        SDL_Log("Mission save: %s isn't written: its %zu bytes are more than a save is read with",
                MCFileSystem::ToUtf8(path).c_str(), packed->size());
        return false;
    }

    return PutBytesDurably(disk, path, TextOf(*packed));
}

auto MCMissionSaveFile::Read(std::string_view name, std::vector<uint8_t> bytes)
    -> std::expected<MCMissionSaveFile, std::string>
{
    MCPacketFile file;

    if (const int32_t result = file.OpenImage(name, std::move(bytes)); result != 0)
    {
        return std::unexpected(std::format("it isn't a save ({})", result));
    }

    file.SetMostUnpacked(MostUnpacked);
    MCMissionSaveFile read;
    const auto packet = [&file](int32_t number) -> std::optional<std::vector<uint8_t>>
    {
        if (file.SeekPacket(number) != 0 || file.GetPacketSize() == 0)
        {
            return std::nullopt;
        }

        std::vector<uint8_t> whole(file.GetPacketSize());
        return std::cmp_equal(file.ReadPacket(number, whole), whole.size()) ? std::optional(std::move(whole))
                                                                            : std::nullopt;
    };

    const std::optional<std::vector<uint8_t>> header = packet(0);

    if (!header.has_value())
    {
        return std::unexpected("its header can't be read");
    }

    read.Header = TextOf(*header);

    for (int32_t number = 1; number < file.GetNumPackets(); number++)
    {
        const std::optional<std::vector<uint8_t>> whole = packet(number);
        const std::string_view text = whole.has_value() ? TextOf(*whole) : std::string_view();
        const size_t end = text.find(LineEnd);
        const std::string_view line = text.substr(0, end == std::string_view::npos ? 0 : end);
        const size_t space = line.rfind(' ');

        if (space == std::string_view::npos)
        {
            read.Damaged.push_back(std::format("part {}", number));
            continue;
        }

        const std::span<const uint8_t> part = std::span(*whole).subspan(end + 1);
        const std::string_view partName = line.substr(0, space);

        if (line.substr(space + 1) != SumOf(partName, part))
        {
            read.Damaged.emplace_back(partName);
            continue;
        }

        read.Add(partName, part);
    }

    const std::optional<std::string_view> sum = read.Text(HeaderPart);

    if (sum != SumOf(HeaderPart, BytesOf(read.Header)) && !std::ranges::contains(read.Damaged, HeaderPart))
    {
        read.Damaged.emplace_back(HeaderPart);
    }

    std::erase_if(read.Parts, [](const auto& part) { return part.first == HeaderPart; });
    return read;
}
