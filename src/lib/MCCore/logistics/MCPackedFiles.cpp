// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCPackedFiles.h"

#include "lib/MCLz.h"
#include "platform/MCSafePath.h"

// miniz is built without stdio or time (MCCore.vcxproj, MCEditor.vcxproj, src/cmake/libraries.cmake); its header is
// read the same.
#define MINIZ_NO_STDIO
#define MINIZ_NO_TIME
#include "miniz.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <iterator>
#include <numeric>
#include <ranges>
#include <set>
#include <utility>

using namespace MCPackedFiles;

namespace
{
    constexpr char Separator = '/';
    /// <summary>The first word of a packet file whose checksum isn't checked (MCPacketFile::PacketFileMagic).</summary>
    constexpr uint32_t PacketMagic = 0xFEEDFACE;
    /// <summary>A packet file's words before its table: that one, and where its first packet is.</summary>
    constexpr size_t WordsBeforeTable = 2;
    /// <summary>A packet's place in the table: how it's stored (MCPacketStorage) in the top bits, over its offset.</summary>
    constexpr uint32_t StorageShift = 29;
    constexpr uint32_t OffsetMask = (1u << StorageShift) - 1;

    /// <summary>The most packets of a file that's taken: the game's own have a few hundred at most.</summary>
    constexpr size_t MostPackets = 4096;

    enum class MCStorage : uint32_t
    {
        Raw = 0,
        AlsoRaw = 1,
        Lz = 2,
        Empty = 7
    };

    uint32_t WordAt(std::span<const uint8_t> bytes, size_t offset)
    {
        uint32_t word = 0;
        std::memcpy(&word, bytes.data() + offset, sizeof(word));
        return word;
    }

    /// <summary>What <paramref name="stored"/> unpacks to; none when that isn't what its entry says.</summary>
    std::optional<std::vector<uint8_t>> Unpacked(std::span<const uint8_t> stored, size_t size)
    {
        if (stored.size() == size)
        {
            return std::vector<uint8_t>(stored.begin(), stored.end());
        }

        // Each 12-bit code gives at most a 4096-byte string (MCFastFile::Open checks the same).
        constexpr size_t MostGrowth = 4096;

        if (size / MostGrowth > stored.size())
        {
            return std::nullopt;
        }

        std::vector<uint8_t> bytes(size);
        return std::cmp_equal(LZDecomp(bytes, stored), size) ? std::optional(std::move(bytes)) : std::nullopt;
    }

    /// <summary>Whether <paramref name="entry"/>'s bytes are inside an archive of <paramref name="whole"/> bytes, after its directory.</summary>
    bool IsInside(const MCEntry& entry, uint64_t directoryEnd, uint64_t whole)
    {
        return entry.Offset >= 0 && entry.Stored >= 0 && entry.Unpacked >= 0 &&
               (entry.Stored == 0 || static_cast<uint64_t>(entry.Offset) >= directoryEnd) &&
               static_cast<uint64_t>(entry.Offset) + static_cast<uint64_t>(entry.Stored) <= whole;
    }

    uint64_t DirectoryEnd(size_t entries)
    {
        return sizeof(int32_t) + entries * sizeof(MCEntry);
    }
}

std::string MCPackedFiles::Shown(std::string_view path)
{
    constexpr size_t Longest = 80;
    std::string shown(path.substr(0, Longest));
    std::ranges::replace_if(shown, [](char c) { return c < ' ' || c > '~'; }, '?');
    return path.size() > Longest ? shown + "..." : shown;
}

struct MCZipIn::MCOpen
{
    mz_zip_archive Zip{};
    bool IsOpen = false;
};

MCZipIn::MCZipIn(std::span<const uint8_t> bytes, uint32_t mostEntries, MCWords words)
    : _Open(std::make_unique<MCOpen>()), _MostEntries(mostEntries), _Words(words)
{
    _Open->IsOpen = mz_zip_reader_init_mem(&_Open->Zip, bytes.data(), bytes.size(), 0) != MZ_FALSE;
}

MCZipIn::~MCZipIn()
{
    if (_Open->IsOpen)
    {
        mz_zip_reader_end(&_Open->Zip);
    }
}

std::optional<std::string> MCZipIn::Look(MCOptionalRef<std::vector<std::string>> leftOut)
{
    const uint32_t count = _Open->IsOpen ? mz_zip_reader_get_num_files(&_Open->Zip) : 0;

    if (count == 0 || count > _MostEntries)
    {
        return std::string(count == 0 ? _Words.NotOne : _Words.TooLarge);
    }

    std::set<std::string> folded;

    for (uint32_t index = 0; index < count; index++)
    {
        mz_zip_archive_file_stat entry{};

        if (mz_zip_reader_file_stat(&_Open->Zip, index, &entry) == MZ_FALSE)
        {
            return std::string(Damaged);
        }

        // The name's length with its end: one with a 0 in it, or cut short, isn't what it shows.
        std::string_view name = entry.m_filename;
        const bool isCut = mz_zip_reader_get_filename(&_Open->Zip, index, nullptr, 0) != name.size() + 1;

        if (entry.m_is_directory != MZ_FALSE && name.ends_with(Separator))
        {
            name.remove_suffix(1);
        }

        if (const std::string problem = isCut ? "isn't whole" : MCSafePath::Problem(name); !problem.empty())
        {
            if (leftOut.has_value())
            {
                if (entry.m_is_directory == MZ_FALSE)
                {
                    leftOut->get().push_back(Shown(name));
                }

                continue;
            }

            return std::format("One of its files' names, \"{}\", {}.", Shown(name), problem);
        }

        if (entry.m_is_encrypted != MZ_FALSE || entry.m_is_supported == MZ_FALSE)
        {
            return std::format("Its {} is packed in a way the game can't read.", name);
        }

        if (entry.m_is_directory != MZ_FALSE)
        {
            continue;
        }

        if (!folded.insert(MCSafePath::Folded(name)).second)
        {
            return std::format("It has two files called {}.", name);
        }

        _Files.emplace(name, MCPlace{.Index = index, .Bytes = entry.m_uncomp_size});
    }

    return std::nullopt;
}

std::vector<std::string> MCZipIn::Names() const
{
    const auto names = std::views::keys(_Files);
    return {names.begin(), names.end()};
}

uint64_t MCZipIn::SizeOf(std::string_view name) const
{
    const auto found = _Files.find(name);
    return found == _Files.end() ? 0 : found->second.Bytes;
}

std::optional<std::vector<uint8_t>> MCZipIn::Unpack(std::string_view name, uint64_t most)
{
    const auto found = _Files.find(name);

    if (found == _Files.end() || found->second.Bytes > most)
    {
        return std::nullopt;
    }

    // miniz fills this and no more, and fails on an entry that holds more or less than it claims.
    std::vector<uint8_t> bytes(static_cast<size_t>(found->second.Bytes));
    return mz_zip_reader_extract_to_mem(&_Open->Zip, found->second.Index, bytes.data(), bytes.size(), 0) != MZ_FALSE
               ? std::optional(std::move(bytes))
               : std::nullopt;
}

std::optional<std::vector<uint8_t>> MCPackedFiles::ZipOf(std::span<const MCPackedFile> files)
{
    mz_zip_archive zip{};
    void* data = nullptr;
    size_t size = 0;
    bool made = mz_zip_writer_init_heap(&zip, 0, 0) != MZ_FALSE;

    for (const MCPackedFile& file : files)
    {
        made = made && mz_zip_writer_add_mem(&zip, file.Path.c_str(), file.Bytes.data(), file.Bytes.size(),
                                             MZ_DEFAULT_LEVEL) != MZ_FALSE;
    }

    made = made && mz_zip_writer_finalize_heap_archive(&zip, &data, &size) != MZ_FALSE;
    // Finalized, the archive's memory is the caller's, freed once copied.
    const std::unique_ptr<void, decltype(&mz_free)> owned(data, &mz_free);
    mz_zip_writer_end(&zip);

    if (!made)
    {
        return std::nullopt;
    }

    const auto* const first = static_cast<const uint8_t*>(owned.get());
    return std::vector<uint8_t>(first, first + size);
}

std::optional<std::vector<MCEntry>> MCPackedFiles::DirectoryIn(std::span<const uint8_t> start, uint64_t whole)
{
    int32_t count = 0;

    if (start.size() < sizeof(count))
    {
        return std::nullopt;
    }

    std::memcpy(&count, start.data(), sizeof(count));

    if (count <= 0 || static_cast<uint64_t>(count) > (whole - sizeof(count)) / sizeof(MCEntry) ||
        static_cast<uint64_t>(count) > (start.size() - sizeof(count)) / sizeof(MCEntry))
    {
        return std::nullopt;
    }

    std::vector<MCEntry> entries(static_cast<size_t>(count));
    std::memcpy(entries.data(), start.data() + sizeof(count), entries.size() * sizeof(MCEntry));
    return entries;
}

std::string MCPackedFiles::PathOf(const MCEntry& entry)
{
    std::string path(entry.Name.begin(), std::ranges::find(entry.Name, '\0'));
    std::ranges::transform(
        path, path.begin(),
        [](char c) { return c == '\\'              ? Separator
                            : c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a')
                                                   : c; });
    return path;
}

std::expected<std::vector<MCPackedFile>, std::string> MCPackedFiles::FilesIn(std::span<const uint8_t> archive,
                                                                             MCRoom& room, MCWords words)
{
    const std::optional<std::vector<MCEntry>> entries = DirectoryIn(archive, archive.size());

    if (!entries.has_value())
    {
        return std::unexpected(std::string(words.NotOne));
    }

    if (entries->size() > room.Files)
    {
        return std::unexpected(std::string(words.TooLarge));
    }

    room.Files -= entries->size();
    std::vector<MCPackedFile> files;
    const uint64_t directoryEnd = DirectoryEnd(entries->size());
    // Files that share their bytes would unpack a small archive again and again: together they're no more than it has.
    uint64_t stillStored = archive.size() - directoryEnd;

    for (const MCEntry& entry : *entries)
    {
        if (!IsInside(entry, directoryEnd, archive.size()) || static_cast<uint64_t>(entry.Stored) > stillStored)
        {
            return std::unexpected(std::string(Damaged));
        }

        stillStored -= static_cast<uint64_t>(entry.Stored);

        if (static_cast<uint64_t>(entry.Unpacked) > room.Bytes)
        {
            return std::unexpected(std::string(words.TooLarge));
        }

        room.Bytes -= static_cast<uint64_t>(entry.Unpacked);
        std::optional<std::vector<uint8_t>> bytes =
            Unpacked(archive.subspan(static_cast<size_t>(entry.Offset), static_cast<size_t>(entry.Stored)),
                     static_cast<size_t>(entry.Unpacked));

        if (!bytes.has_value())
        {
            return std::unexpected(std::string(Damaged));
        }

        files.push_back({.Path = PathOf(entry), .Bytes = std::move(*bytes)});
    }

    return files;
}

std::optional<MCArchive> MCArchive::Open(const std::filesystem::path& path)
{
    std::error_code error;
    const uint64_t whole = std::filesystem::file_size(path, error);
    std::ifstream file(path, std::ios::binary);
    int32_t count = 0;

    if (error || !file.read(reinterpret_cast<char*>(&count), sizeof(count)) || count <= 0 ||
        DirectoryEnd(static_cast<size_t>(count)) > whole)
    {
        return std::nullopt;
    }

    std::vector<uint8_t> start(static_cast<size_t>(DirectoryEnd(static_cast<size_t>(count))));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(start.data()), static_cast<std::streamsize>(start.size()));
    const std::optional<std::vector<MCEntry>> entries = file ? DirectoryIn(start, whole) : std::nullopt;

    if (!entries.has_value())
    {
        return std::nullopt;
    }

    MCArchive archive;
    archive._Path = path;

    for (const MCEntry& entry : *entries)
    {
        // The game reads one that lies in the directory too.
        if (IsInside(entry, 0, whole))
        {
            archive._Files.emplace(PathOf(entry), entry);
        }
    }

    return archive;
}

std::optional<std::vector<uint8_t>> MCArchive::Read(std::string_view path) const
{
    const auto found = _Files.find(path);

    if (found == _Files.end())
    {
        return std::nullopt;
    }

    std::ifstream file(_Path, std::ios::binary);
    std::vector<uint8_t> stored(static_cast<size_t>(found->second.Stored));
    file.seekg(found->second.Offset);
    file.read(reinterpret_cast<char*>(stored.data()), static_cast<std::streamsize>(stored.size()));
    return file ? Unpacked(stored, static_cast<size_t>(found->second.Unpacked)) : std::nullopt;
}

std::optional<std::vector<std::vector<uint8_t>>> MCPackedFiles::PacketsIn(std::span<const uint8_t> file, uint64_t most)
{
    constexpr size_t TableStart = WordsBeforeTable * sizeof(uint32_t);

    if (file.size() < TableStart + sizeof(uint32_t) || file.size() > most)
    {
        return std::nullopt;
    }

    // Its first word is the format's own, or the sum of the bytes after it, which the game checks.
    const std::span<const uint8_t> summed = file.subspan(sizeof(uint32_t));

    if (const uint32_t first = WordAt(file, 0);
        first != PacketMagic && first != std::accumulate(summed.begin(), summed.end(), uint32_t{0}))
    {
        return std::nullopt;
    }

    const size_t tableEnd = WordAt(file, sizeof(uint32_t));

    if (tableEnd < TableStart + sizeof(uint32_t) || tableEnd > file.size() || tableEnd % sizeof(uint32_t) != 0 ||
        tableEnd > TableStart + MostPackets * sizeof(uint32_t))
    {
        return std::nullopt;
    }

    std::vector<std::vector<uint8_t>> packets;

    for (size_t at = TableStart; at < tableEnd; at += sizeof(uint32_t))
    {
        const uint32_t word = WordAt(file, at);
        const size_t start = word & OffsetMask;
        const size_t next = at + sizeof(uint32_t);
        const size_t end = next < tableEnd ? WordAt(file, next) & OffsetMask : file.size();

        if (start < tableEnd || end < start || end > file.size())
        {
            return std::nullopt;
        }

        const std::span<const uint8_t> stored = file.subspan(start, end - start);
        const auto storage = static_cast<MCStorage>(word >> StorageShift);
        std::optional<std::vector<uint8_t>> packet;

        if (storage == MCStorage::Raw || storage == MCStorage::AlsoRaw)
        {
            packet.emplace(stored.begin(), stored.end());
        }
        else if (storage == MCStorage::Empty)
        {
            packet.emplace();
        }
        else if (storage == MCStorage::Lz && stored.size() >= sizeof(uint32_t) && WordAt(stored, 0) <= most)
        {
            std::vector<uint8_t> bytes(WordAt(stored, 0));

            if (std::cmp_equal(LZDecomp(bytes, stored.subspan(sizeof(uint32_t))), bytes.size()))
            {
                packet = std::move(bytes);
            }
        }

        if (!packet.has_value() || packet->size() > most)
        {
            return std::nullopt;
        }

        most -= packet->size();
        packets.push_back(std::move(*packet));
    }

    return packets;
}

std::vector<uint8_t> MCPackedFiles::PacketFileOf(std::span<const std::vector<uint8_t>> packets)
{
    std::vector<uint32_t> words = {PacketMagic,
                                   static_cast<uint32_t>((WordsBeforeTable + packets.size()) * sizeof(uint32_t))};
    uint32_t offset = words.back();

    for (const std::vector<uint8_t>& packet : packets)
    {
        const MCStorage storage = packet.empty() ? MCStorage::Empty : MCStorage::Raw;
        words.push_back(static_cast<uint32_t>(storage) << StorageShift | offset);
        offset += static_cast<uint32_t>(packet.size());
    }

    std::vector<uint8_t> file(words.size() * sizeof(uint32_t));
    std::memcpy(file.data(), words.data(), file.size());

    for (const std::vector<uint8_t>& packet : packets)
    {
        file.insert(file.end(), packet.begin(), packet.end());
    }

    return file;
}
