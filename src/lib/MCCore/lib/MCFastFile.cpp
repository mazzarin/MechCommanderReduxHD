#include "stdafx.h"
#include "lib/MCFastFile.h"
#include "lib/MCFirstUse.h"
#include "lib/MCPackArchive.h"
#include "lib/MCInflate.h"
#include "lib/MCLz.h"
#include "lib/MCZstd.h"
#include "platform/MCFileSystem.h"
#include "platform/MCNeverDestroyed.h"

namespace
{
    /// <summary>The name in the case the index keys use.</summary>
    std::string IndexKey(std::string_view name)
    {
        std::string key(name);

        for (char& c : key)
        {
            if (c >= 'a' && c <= 'z')
            {
                c = static_cast<char>(c - 'a' + 'A');
            }
        }

        return key;
    }

    /// <summary>Port-only: the head of a facts record: its type and size.</summary>
    constexpr size_t RecordHeadBytes = 8;
    /// <summary>The most bytes of a version 2 archive's names read (the menus' 1,478: about 45 KB, 19 Nov).</summary>
    constexpr uint64_t MostNamesBytes = 64u << 20;

    /// <summary>A little-endian value at <paramref name="at"/> of <paramref name="bytes"/>, which must hold it.</summary>
    template <typename T> T ValueAt(std::span<const uint8_t> bytes, size_t at)
    {
        T value{};
        std::memcpy(&value, bytes.data() + at, sizeof(T));
        return value;
    }

    /// <summary>Port-only: a kept unpacked stream's archive, by its number (MCFastFile::_Serial), and its own.</summary>
    struct KeptStreamKey
    {
        uint64_t Archive = 0;
        uint32_t Stream = 0;

        bool operator==(const KeptStreamKey&) const = default;
    };

    struct KeptStreamKeyHash
    {
        /// <summary>Over a stream's number, so neighbouring archives' streams lie apart.</summary>
        static constexpr int ArchiveShift = 32;

        size_t operator()(const KeptStreamKey& key) const
        {
            return std::hash<uint64_t>{}((key.Archive << ArchiveShift) ^ key.Stream);
        }
    };

    /// <summary>Port-only: an unpacked stream kept a while.</summary>
    struct KeptStream
    {
        KeptStreamKey Key;
        std::shared_ptr<const std::vector<uint8_t>> Bytes;
    };

    /// <summary>
    /// Port-only: the unpacked streams kept, each once, the latest used first, where each lies in that order, and their
    /// bytes in all. Looked in for every stream a reader takes, with the readers' own lock held too, and mostly for one
    /// that isn't there: walking the 3,800 blocks 256 MiB holds took 35 us a look (27 Dec, an M4 Pro).
    /// </summary>
    struct KeptStreams
    {
        std::mutex Lock;
        std::list<KeptStream> Kept;
        std::unordered_map<KeptStreamKey, std::list<KeptStream>::iterator, KeptStreamKeyHash> Places;
        size_t Bytes = 0;
        /// <summary>The most Bytes kept (MCFastFile::KeepStreamsUpTo), the latest stream kept whatever its size.</summary>
        size_t Most = MCFastFile::KeptStreamsLeast;
        /// <summary>Bytes, in the ledger.</summary>
        MCMemoryLedger::MCShare Ledger{MCMemoryLedger::MCHolder::HdKeptStreams};
    };

    KeptStreams& TheKeptStreams()
    {
        // Never destroyed, as the held runs below: the HD art's readers may still use it while the process ends.
        static MCNeverDestroyed<KeptStreams> kept;
        return *kept;
    }

    /// <summary>Lets go of the oldest streams kept past their most, the latest kept whatever its size. With kept's lock held.</summary>
    void TrimKept(KeptStreams& kept)
    {
        while (kept.Bytes > kept.Most && kept.Kept.size() > 1)
        {
            kept.Bytes -= kept.Kept.back().Bytes->size();
            kept.Places.erase(kept.Kept.back().Key);
            kept.Kept.pop_back();
        }

        kept.Ledger.SetBytes(kept.Bytes);
    }

    /// <summary>
    /// Port-only: the stream <paramref name="key"/> names, now the latest used; null when it isn't kept. With kept's lock
    /// held.
    /// </summary>
    std::shared_ptr<const std::vector<uint8_t>> UseKept(KeptStreams& kept, const KeptStreamKey& key)
    {
        const auto place = kept.Places.find(key);

        if (place == kept.Places.end())
        {
            return nullptr;
        }

        // Moved within the list, so its place there stays good.
        kept.Kept.splice(kept.Kept.begin(), kept.Kept, place->second);
        return place->second->Bytes;
    }

    /// <summary>
    /// A run held: its bytes, its pieces (MCFastFile::HoldPieceAt), from the first to one past the last, and when an entry
    /// in it was last asked for (HeldStreams::Uses).
    /// </summary>
    struct HeldRun
    {
        std::shared_ptr<const std::vector<uint8_t>> Bytes;
        uint32_t First = 0;
        uint32_t End = 0;
        uint64_t LastUse = 0;
    };

    /// <summary>An archive's runs held, each by where it starts in the archive (MCFastFile::HoldPieces).</summary>
    using HeldRuns = std::map<uint64_t, HeldRun>;

    /// <summary>
    /// Port-only (the hold, SPEC-memory.md's fill): the runs of the archives' stored bytes held, by their archive's own
    /// number (MCFastFile::_Serial), and their bytes in all.
    /// </summary>
    struct HeldStreams
    {
        std::mutex Lock;
        std::unordered_map<uint64_t, HeldRuns> Runs;
        size_t Bytes = 0;
        /// <summary>Counts the asks for an entry held (MCFastFile::HeldOf), the runs' clock for giving back the oldest.</summary>
        uint64_t Uses = 0;
        /// <summary>Bytes, in the ledger.</summary>
        MCMemoryLedger::MCShare Ledger{MCMemoryLedger::MCHolder::HdHold};
    };

    HeldStreams& TheHeldStreams()
    {
        // Never destroyed: the HD art's readers (MCHdArt's read-ahead threads, which stop only as its own state goes)
        // may still ask for a run held while the process ends, and a static made after that state would go first, its
        // mutex with it.
        static MCNeverDestroyed<HeldStreams> held;
        return *held;
    }

    /// <summary>
    /// Port-only (the hold): keeps <paramref name="run"/>, an archive's stored bytes from <paramref name="start"/>, among
    /// archive <paramref name="serial"/>'s runs held, its pieces <paramref name="first"/> to <paramref name="end"/> (one
    /// past the last): those held that lie whole in it go, the latest of their uses its own (now, when it was read as
    /// <paramref name="asked"/> for; before every use, when read ahead of any), and one that lies whole in one held
    /// isn't kept. So of the runs held none lies in another, and the last that starts at or before an entry is the one
    /// that has it, if any does (MCFastFile::HeldOf).
    /// </summary>
    void KeepRun(uint64_t serial, uint64_t start, uint32_t first, uint32_t end, std::vector<uint8_t>&& run,
                 bool asked = false)
    {
        auto bytes = std::make_shared<const std::vector<uint8_t>>(std::move(run));
        HeldStreams& held = TheHeldStreams();
        std::scoped_lock lock(held.Lock);
        HeldRuns& runs = held.Runs[serial];
        const uint64_t stop = start + bytes->size();
        const auto stopOf = [](const HeldRuns::value_type& one) { return one.first + one.second.Bytes->size(); };
        const auto after = runs.upper_bound(start);

        if (after != runs.begin() && stopOf(*std::prev(after)) >= stop)
        {
            return;
        }

        uint64_t lastUse = asked ? ++held.Uses : 0;

        for (auto inside = runs.lower_bound(start); inside != runs.end() && stopOf(*inside) <= stop;)
        {
            lastUse = std::max(lastUse, inside->second.LastUse);
            held.Bytes -= inside->second.Bytes->size();
            inside = runs.erase(inside);
        }

        held.Bytes += bytes->size();
        runs.insert_or_assign(start, HeldRun{std::move(bytes), first, end, lastUse});
        held.Ledger.SetBytes(held.Bytes);
    }

    /// <summary>Port-only: each archive's own number (KeptStream::Archive, HeldStreams::Runs).</summary>
    std::atomic<uint64_t> NextSerial{1};

    /// <summary><paramref name="entry"/>'s stored bytes, read through <paramref name="file"/>.</summary>
    std::vector<uint8_t> StoredBytes(const MCFileEntry& entry, MCDiskFile& file)
    {
        std::vector<uint8_t> stored(static_cast<size_t>(std::max(entry.Size, 0)));
        stored.resize(file.ReadAt(static_cast<uint32_t>(entry.Offset), stored));
        return stored;
    }
}

std::expected<std::unique_ptr<MCFastFile>, std::string> MCFastFile::Create(
    std::string_view fileName, std::shared_ptr<const MCZstd::Dictionaries> dictionaries)
{
    return CreateAt(MCFileSystem::Resolve(fileName), fileName, std::move(dictionaries));
}

std::expected<std::unique_ptr<MCFastFile>, std::string> MCFastFile::CreateAt(
    const std::filesystem::path& path, std::string_view fileName,
    std::shared_ptr<const MCZstd::Dictionaries> dictionaries)
{
    auto fastFile = std::make_unique<MCFastFile>(Key());
    fastFile->_Dictionaries = std::move(dictionaries);
    fastFile->_Path = path;

    // Port-only: a file another archive read, unchanged since, has that one's directory, and opens at its first read.
    if (std::shared_ptr<const Directory> shared = SharedDirectoryOf(path, fastFile->_Length, fastFile->_Written);
        shared != nullptr)
    {
        fastFile->_Directory = std::move(shared);
        fastFile->_Serial = NextSerial.fetch_add(1);
        fastFile->CountTables();
        return fastFile;
    }

    fastFile->_Handle = MCDiskFile::Open(fastFile->_Path, MCDiskFileMode::Read, MCDiskFileReads::Direct);

    if (!fastFile->_Handle.has_value())
    {
        return std::unexpected(std::format("{}: not found", fileName));
    }

    MCDiskFile& file = *fastFile->_Handle;
    std::array<uint8_t, sizeof(int32_t)> countBytes{};

    if (file.Read(countBytes) != countBytes.size())
    {
        return std::unexpected(std::format("{}: no directory", fileName));
    }

    if (countBytes == MCPackArchive::Magic)
    {
        if (std::expected<void, std::string> read = fastFile->ReadVersion2(fileName); !read.has_value())
        {
            return std::unexpected(std::move(read.error()));
        }

        fastFile->CountTables();
        return fastFile;
    }

    // Issue #25: the directory must lie in the file (the original allocated whatever the count said).
    const int32_t count = std::bit_cast<int32_t>(countBytes);
    const uint32_t length = file.Length();
    fastFile->_Length = length;
    std::error_code timeError;
    fastFile->_Written = std::filesystem::last_write_time(fastFile->_Path, timeError);

    if (count < 0 || static_cast<uint64_t>(count) * sizeof(MCFileEntry) > length - std::min<uint64_t>(length, 4))
    {
        return std::unexpected(std::format("{}: a directory of {} entries", fileName, count));
    }

    // The directory in one read (an HD archive has thousands of entries). The original ignores the byte count; a
    // short directory leaves the rest zeroed.
    auto directory = std::make_shared<Directory>();
    std::vector<MCFileEntry>& entries = directory->Entries;
    entries.assign(static_cast<size_t>(count), MCFileEntry{});
    file.Read(std::span(reinterpret_cast<uint8_t*>(entries.data()), entries.size() * sizeof(MCFileEntry)));
    directory->Index.reserve(entries.size());

    for (size_t i = 0; i < entries.size(); ++i)
    {
        MCFileEntry& entry = entries[i];
        entry.Name.back() = 0;

        // Its stored bytes lie in the archive, and it unpacks to no more than its LZ data can (each 12-bit code
        // gives at most a 4096-byte string); readers allocate the unpacked size.
        const int64_t stored = entry.Size;
        const int64_t unpacked = entry.RealSize;

        if (entry.Offset < 0 || stored < 0 || entry.Offset + stored > static_cast<int64_t>(length) || unpacked < 0 ||
            unpacked > (stored == unpacked ? stored : stored * 4096))
        {
            return std::unexpected(
                std::format("{}: entry {} ({}) lies outside the archive", fileName, i, entry.GetName()));
        }

        directory->Index.try_emplace(IndexKey(entry.GetName()), static_cast<int32_t>(i));
    }

    // Port-only (the hold): its entries in the order their bytes lie, the longest first where two start together (an
    // entry stored once for two names), and a number of its own for what is held of it.
    std::vector<int32_t>& byOffset = directory->ByOffset;
    byOffset.resize(entries.size());
    std::iota(byOffset.begin(), byOffset.end(), 0);
    std::ranges::sort(byOffset,
                      [&entries](int32_t a, int32_t b)
                      {
                          const MCFileEntry& first = entries[static_cast<size_t>(a)];
                          const MCFileEntry& second = entries[static_cast<size_t>(b)];
                          return first.Offset != second.Offset ? first.Offset < second.Offset
                                                               : first.Size > second.Size;
                      });
    CountDirectory(*directory);
    fastFile->_Directory = directory;

    if (!timeError)
    {
        ShareDirectory(path, length, fastFile->_Written, fastFile->_Directory);
    }

    fastFile->_Serial = NextSerial.fetch_add(1);
    fastFile->CountTables();
    return fastFile;
}

struct MCFastFile::SharedDirectories
{
    /// <summary>A directory read, while some archive has it, and its file's length and time then.</summary>
    struct Known
    {
        std::weak_ptr<const Directory> Read;
        uint32_t Length = 0;
        std::filesystem::file_time_type Written{};
    };

    /// <summary>Those gone are swept out as the map reaches this many, then twice those left (at least SweepLeast).</summary>
    static constexpr size_t SweepLeast = 1024;

    std::mutex Lock;
    std::map<std::filesystem::path, Known> Kept;
    size_t SweepAt = SweepLeast;

    static SharedDirectories& The()
    {
        // Never destroyed, as the held runs: a reader's thread may still make an archive while the process ends.
        static MCNeverDestroyed<SharedDirectories> shared;
        return *shared;
    }
};

std::shared_ptr<const MCFastFile::Directory> MCFastFile::SharedDirectoryOf(const std::filesystem::path& path,
                                                                           uint32_t& length,
                                                                           std::filesystem::file_time_type& written)
{
    SharedDirectories& shared = SharedDirectories::The();

    {
        // No look at the disk for a file no archive has read.
        std::scoped_lock lock(shared.Lock);

        if (!shared.Kept.contains(path))
        {
            return nullptr;
        }
    }

    std::error_code sizeError;
    std::error_code timeError;
    const uintmax_t size = std::filesystem::file_size(path, sizeError);
    const std::filesystem::file_time_type time = std::filesystem::last_write_time(path, timeError);

    if (sizeError || timeError)
    {
        return nullptr;
    }

    std::scoped_lock lock(shared.Lock);
    const auto found = shared.Kept.find(path);

    if (found == shared.Kept.end() || found->second.Length != size || found->second.Written != time)
    {
        return nullptr;
    }

    std::shared_ptr<const Directory> directory = found->second.Read.lock();

    if (directory != nullptr)
    {
        length = found->second.Length;
        written = time;
    }

    return directory;
}

void MCFastFile::ShareDirectory(const std::filesystem::path& path, uint32_t length,
                                std::filesystem::file_time_type written,
                                const std::shared_ptr<const Directory>& directory)
{
    SharedDirectories& shared = SharedDirectories::The();
    std::scoped_lock lock(shared.Lock);
    shared.Kept.insert_or_assign(path,
                                 SharedDirectories::Known{.Read = directory, .Length = length, .Written = written});

    if (shared.Kept.size() >= shared.SweepAt)
    {
        std::erase_if(shared.Kept, [](const auto& kept) { return kept.second.Read.expired(); });
        shared.SweepAt = std::max(SharedDirectories::SweepLeast, shared.Kept.size() * 2);
    }
}

std::expected<void, std::string> MCFastFile::ReadVersion2(std::string_view fileName)
{
    MCDiskFile& file = *_Handle;
    _Length = file.Length();
    std::error_code timeError;
    _Written = std::filesystem::last_write_time(_Path, timeError);
    std::expected<MCPackArchive::Table, std::string> table = MCPackArchive::ReadTable(
        fileName, _Length, [&](uint64_t at, std::span<uint8_t> bytes)
        { return file.ReadAt(static_cast<uint32_t>(at), bytes); }, MCOptionalOf(_Dictionaries));

    if (!table.has_value())
    {
        return std::unexpected(std::move(table.error()));
    }

    // Within the entries' 32-bit offsets (MCFileEntry), as a version 1 archive is.
    for (size_t i = 0; i < table->Streams.size(); ++i)
    {
        const Stream& stream = table->Streams[i];

        if (stream.At + stream.Stored > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
        {
            return std::unexpected(std::format("{}: stream {} lies outside the data", fileName, i));
        }
    }

    _Streams = std::move(table->Streams);
    _EntryKeys = std::move(table->EntryKeys);
    _Placed = std::move(table->Entries);
    _FolderKeys = std::move(table->FolderKeys);
    _FolderFacts = std::move(table->FolderFacts);
    _Facts = std::move(table->Facts);
    _NamesAt = table->NamesAt;
    _Version2 = true;
    _Serial = NextSerial.fetch_add(1);
    return {};
}

std::expected<std::vector<std::string>, std::string> MCFastFile::Names() const
{
    const std::string name = MCFileSystem::ToUtf8(_Path);
    std::vector<std::string> names;

    if (!_Version2)
    {
        const std::span<const MCFileEntry> entries = GetEntries();
        names.reserve(entries.size());

        for (const MCFileEntry& entry : entries)
        {
            names.emplace_back(entry.GetName());
        }

        return names;
    }

    if (_NamesAt == 0)
    {
        return std::unexpected(std::format("{} keeps no names", name));
    }

    if (_NamesAt < MCPackArchive::HeaderBytes || _NamesAt >= _Length || _Length - _NamesAt > MostNamesBytes)
    {
        return std::unexpected(std::format("{}: its names at {} don't fit its {} bytes", name, _NamesAt, _Length));
    }

    std::optional<MCDiskFile> file = OpenAnother();
    std::vector<uint8_t> bytes(static_cast<size_t>(_Length - _NamesAt));

    if (!file.has_value() || file->ReadAt(static_cast<uint32_t>(_NamesAt), bytes) != bytes.size())
    {
        return std::unexpected(std::format("{}: its names can't be read", name));
    }

    // Each zero-terminated, one an entry.
    names.reserve(_Placed.size());
    size_t start = 0;

    for (size_t at = 0; at < bytes.size(); ++at)
    {
        if (bytes[at] == 0)
        {
            names.emplace_back(reinterpret_cast<const char*>(bytes.data() + start), at - start);
            start = at + 1;
        }
    }

    if (start != bytes.size() || names.size() != _Placed.size())
    {
        return std::unexpected(std::format("{}: {} names for {} entries{}", name, names.size(), _Placed.size(),
                                           start != bytes.size() ? ", the last unterminated" : ""));
    }

    return names;
}

uint64_t MCFastFile::PathKey(std::string_view path)
{
    return MCPackArchive::PathKey(path);
}

bool MCFastFile::HasFolder(std::string_view path) const
{
    return _Version2 && MCPackArchive::KeyIndex(_FolderKeys, PathKey(path)).has_value();
}

std::vector<std::pair<uint16_t, std::span<const uint8_t>>> MCFastFile::Facts(std::string_view path) const
{
    std::vector<std::pair<uint16_t, std::span<const uint8_t>>> records;
    const std::optional<size_t> folder = _Version2 ? MCPackArchive::KeyIndex(_FolderKeys, PathKey(path)) : std::nullopt;

    if (!folder.has_value())
    {
        return records;
    }

    const auto [start, bytes] = _FolderFacts[*folder];
    const std::span<const uint8_t> facts = std::span<const uint8_t>(_Facts).subspan(start, bytes);

    for (size_t at = 0; at + RecordHeadBytes <= facts.size();)
    {
        const auto type = ValueAt<uint16_t>(facts, at);
        const auto size = ValueAt<uint32_t>(facts, at + 4);

        if (size > facts.size() - at - RecordHeadBytes)
        {
            break;
        }

        records.emplace_back(type, facts.subspan(at + RecordHeadBytes, size));
        at += RecordHeadBytes + size;
    }

    return records;
}

std::expected<std::vector<uint8_t>, std::string> MCFastFile::Unpack(int32_t index,
                                                                    std::span<const uint8_t> stored) const
{
    std::expected<std::shared_ptr<const std::vector<uint8_t>>, std::string> stream = StreamOf(index, stored);

    if (!stream.has_value())
    {
        return std::unexpected(std::move(stream.error()));
    }

    const std::span<const uint8_t> bytes = EntryIn(index, **stream);
    return std::vector<uint8_t>(bytes.begin(), bytes.end());
}

std::expected<std::shared_ptr<const std::vector<uint8_t>>, std::string> MCFastFile::StreamOf(
    int32_t index, std::span<const uint8_t> stored) const
{
    const MCFileEntry entry = EntryAt(index);

    if (stored.size() != static_cast<size_t>(std::max(entry.Size, 0)))
    {
        return std::unexpected(std::format("{} of {} stored bytes read", stored.size(), entry.Size));
    }

    if (!_Version2)
    {
        if (entry.Size == entry.RealSize)
        {
            return std::make_shared<const std::vector<uint8_t>>(stored.begin(), stored.end());
        }

        std::expected<std::vector<uint8_t>, std::string> inflated =
            MCInflate::Inflate(stored, static_cast<size_t>(std::max(entry.RealSize, 0)));

        if (!inflated.has_value())
        {
            return std::unexpected(std::move(inflated.error()));
        }

        return std::make_shared<const std::vector<uint8_t>>(std::move(*inflated));
    }

    if (std::shared_ptr<const std::vector<uint8_t>> kept = KeptStreamOf(index); kept != nullptr)
    {
        return kept;
    }

    const Placed& placed = _Placed[static_cast<size_t>(index)];
    const Stream& stream = _Streams[placed.Stream];
    std::expected<std::vector<uint8_t>, std::string> unpacked =
        MCPackArchive::Unpack(stream, stored, MCOptionalOf(_Dictionaries));

    if (!unpacked.has_value())
    {
        return std::unexpected(std::format("stream {}: {}", placed.Stream, unpacked.error()));
    }

    auto bytes = std::make_shared<const std::vector<uint8_t>>(std::move(*unpacked));
    KeptStreams& kept = TheKeptStreams();
    const KeptStreamKey key{_Serial, placed.Stream};
    std::scoped_lock lock(kept.Lock);

    // Another thread may have unpacked it meanwhile: its bytes serve both.
    if (std::shared_ptr<const std::vector<uint8_t>> already = UseKept(kept, key); already != nullptr)
    {
        return already;
    }

    kept.Kept.push_front(KeptStream{key, bytes});
    kept.Places.emplace(key, kept.Kept.begin());
    kept.Bytes += bytes->size();
    TrimKept(kept);
    return bytes;
}

std::shared_ptr<const std::vector<uint8_t>> MCFastFile::KeptStreamOf(int32_t index) const
{
    if (!_Version2)
    {
        return nullptr;
    }

    const uint32_t stream = _Placed.at(static_cast<size_t>(index)).Stream;
    KeptStreams& kept = TheKeptStreams();
    std::scoped_lock lock(kept.Lock);
    return UseKept(kept, KeptStreamKey{_Serial, stream});
}

MCFastFile::StreamFacts MCFastFile::StreamAt(uint32_t stream) const
{
    const Stream& place = _Streams.at(stream);
    return StreamFacts{.At = place.At, .Stored = place.Stored, .Kind = place.Kind};
}

bool MCFastFile::HoldStream(uint32_t stream, std::vector<uint8_t>&& stored) const
{
    if (!_Version2 || stream >= _Streams.size() || stored.size() != _Streams[stream].Stored)
    {
        return false;
    }

    KeepRun(_Serial, _Streams[stream].At, stream, stream + 1, std::move(stored));
    return true;
}

MCFileEntry MCFastFile::EntryAt(int32_t index) const
{
    if (!_Version2)
    {
        return _Directory->Entries.at(static_cast<size_t>(index));
    }

    // Its stream's place, so a read of neighbouring entries reads the stream once, and its own bytes.
    const Placed& placed = _Placed.at(static_cast<size_t>(index));
    const Stream& stream = _Streams.at(placed.Stream);
    return MCFileEntry{.Offset = static_cast<int32_t>(stream.At),
                       .Size = static_cast<int32_t>(stream.Stored),
                       .RealSize = static_cast<int32_t>(placed.Bytes),
                       .Name = {}};
}

uint32_t MCFastFile::HoldPieceCount() const
{
    return _Version2 ? static_cast<uint32_t>(_Streams.size()) : static_cast<uint32_t>(_Directory->ByOffset.size());
}

MCFastFile::HoldPiece MCFastFile::HoldPieceAt(uint32_t piece) const
{
    if (_Version2)
    {
        const Stream& stream = _Streams.at(piece);
        return HoldPiece{.At = stream.At,
                         .Stored = stream.Stored,
                         .Kept = stream.Kind == StreamKind::Packet || stream.Kind == StreamKind::Heads,
                         .Unpacked = stream.Unpacked};
    }

    const MCFileEntry& entry = _Directory->Entries.at(static_cast<size_t>(_Directory->ByOffset.at(piece)));
    return HoldPiece{.At = static_cast<uint64_t>(entry.Offset),
                     .Stored = static_cast<uint32_t>(std::max(entry.Size, 0)),
                     .Kept = true,
                     .Unpacked = static_cast<uint32_t>(std::max(entry.RealSize, 0))};
}

std::optional<uint32_t> MCFastFile::PieceOf(int32_t index) const
{
    if (index < 0)
    {
        return std::nullopt;
    }

    if (_Version2)
    {
        return static_cast<size_t>(index) < _Placed.size() ? std::optional(_Placed[static_cast<size_t>(index)].Stream)
                                                           : std::nullopt;
    }

    const std::vector<MCFileEntry>& entries = _Directory->Entries;
    const std::vector<int32_t>& byOffset = _Directory->ByOffset;

    if (static_cast<size_t>(index) >= entries.size())
    {
        return std::nullopt;
    }

    // The first piece at its offset: the longest of those starting there (ByOffset's order), which covers its bytes.
    const int32_t offset = entries[static_cast<size_t>(index)].Offset;
    const auto at = std::ranges::lower_bound(byOffset, offset, {}, [&entries](int32_t entry)
                                             { return entries[static_cast<size_t>(entry)].Offset; });
    return static_cast<uint32_t>(at - byOffset.begin());
}

bool MCFastFile::HoldPieces(uint32_t first, uint32_t end, uint64_t start, std::vector<uint8_t>&& run, bool asked) const
{
    if (first >= end || end > HoldPieceCount())
    {
        return false;
    }

    // Every piece within the run's bytes.
    for (uint32_t piece = first; piece < end; ++piece)
    {
        const HoldPiece facts = HoldPieceAt(piece);

        if (facts.At < start || facts.At + facts.Stored > start + run.size())
        {
            return false;
        }
    }

    KeepRun(_Serial, start, first, end, std::move(run), asked);
    return true;
}

uint32_t MCFastFile::HeldPiecesEnd(uint32_t piece) const
{
    const HoldPiece facts = HoldPieceAt(piece);
    HeldStreams& held = TheHeldStreams();
    std::scoped_lock lock(held.Lock);
    const auto runs = held.Runs.find(_Serial);

    if (runs == held.Runs.end())
    {
        return piece;
    }

    const auto after = runs->second.upper_bound(facts.At);

    if (after == runs->second.begin())
    {
        return piece;
    }

    const auto& [start, run] = *std::prev(after);
    return facts.At + facts.Stored <= start + run.Bytes->size() ? std::max(run.End, piece + 1) : piece;
}

std::optional<MCFastFile::Held> MCFastFile::HeldOf(int32_t index) const
{
    // A version 2 entry's Offset and Size are its stream's (ReadVersion2).
    const MCFileEntry entry = EntryAt(index);
    HeldStreams& held = TheHeldStreams();
    std::scoped_lock lock(held.Lock);
    const auto runs = held.Runs.find(_Serial);

    if (runs == held.Runs.end())
    {
        return std::nullopt;
    }

    // The run starting at or before the entry, if the entry lies whole in it.
    const auto offset = static_cast<uint64_t>(entry.Offset);
    const auto size = static_cast<uint64_t>(std::max(entry.Size, 0));
    auto run = runs->second.upper_bound(offset);

    if (run == runs->second.begin())
    {
        return std::nullopt;
    }

    --run;
    const std::vector<uint8_t>& bytes = *run->second.Bytes;

    if (offset + size > run->first + bytes.size())
    {
        return std::nullopt;
    }

    run->second.LastUse = ++held.Uses;
    return Held{run->second.Bytes, std::span<const uint8_t>(bytes).subspan(offset - run->first, size)};
}

size_t MCFastFile::GiveBackHeld(size_t bytes)
{
    // Freed outside the lock.
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> going;
    HeldStreams& held = TheHeldStreams();
    std::scoped_lock lock(held.Lock);
    // Every run's last use and place, the least recently used first.
    std::vector<std::tuple<uint64_t, uint64_t, uint64_t>> runs;

    for (const auto& [serial, archive] : held.Runs)
    {
        for (const auto& [start, run] : archive)
        {
            runs.emplace_back(run.LastUse, serial, start);
        }
    }

    std::ranges::sort(runs);
    size_t freed = 0;

    for (const auto& [use, serial, start] : runs)
    {
        if (freed >= bytes)
        {
            break;
        }

        HeldRuns& archive = held.Runs.at(serial);
        const auto run = archive.find(start);
        freed += run->second.Bytes->size();
        going.push_back(std::move(run->second.Bytes));
        archive.erase(run);

        if (archive.empty())
        {
            held.Runs.erase(serial);
        }
    }

    held.Bytes -= freed;
    held.Ledger.SetBytes(held.Bytes);
    return freed;
}

size_t MCFastFile::OwnHeldBytes() const
{
    HeldStreams& held = TheHeldStreams();
    std::scoped_lock lock(held.Lock);
    const auto runs = held.Runs.find(_Serial);
    size_t bytes = 0;

    if (runs != held.Runs.end())
    {
        for (const auto& [start, run] : runs->second)
        {
            bytes += run.Bytes->size();
        }
    }

    return bytes;
}

size_t MCFastFile::LetGoOwnHeld() const
{
    // Freed outside the lock, as LetGoHeld's.
    HeldRuns going;
    size_t freed = 0;
    HeldStreams& held = TheHeldStreams();
    std::scoped_lock lock(held.Lock);
    const auto runs = held.Runs.find(_Serial);

    if (runs == held.Runs.end())
    {
        return freed;
    }

    going.swap(runs->second);
    held.Runs.erase(runs);

    for (const auto& [start, run] : going)
    {
        freed += run.Bytes->size();
    }

    held.Bytes -= freed;
    held.Ledger.SetBytes(held.Bytes);
    return freed;
}

void MCFastFile::LetGoHeld()
{
    // Freed outside the lock: a mission's hold is up to a couple of GB in thousands of streams.
    std::unordered_map<uint64_t, HeldRuns> going;
    HeldStreams& held = TheHeldStreams();

    {
        std::scoped_lock lock(held.Lock);
        going.swap(held.Runs);
        held.Bytes = 0;
        held.Ledger.SetBytes(0);
    }
}

void MCFastFile::KeepStreamsUpTo(size_t bytes)
{
    KeptStreams& kept = TheKeptStreams();
    std::scoped_lock lock(kept.Lock);
    kept.Most = bytes;
    TrimKept(kept);
}

size_t MCFastFile::KeptStreamsUpTo()
{
    KeptStreams& kept = TheKeptStreams();
    std::scoped_lock lock(kept.Lock);
    return kept.Most;
}

size_t MCFastFile::KeptStreamBytes()
{
    KeptStreams& kept = TheKeptStreams();
    std::scoped_lock lock(kept.Lock);
    return kept.Bytes;
}

size_t MCFastFile::HeldBytes()
{
    HeldStreams& held = TheHeldStreams();
    std::scoped_lock lock(held.Lock);
    return held.Bytes;
}

namespace
{
    /// <summary>Port-only (SPEC-memory.md's ledger): an archive's tables' bytes as read and as allocated.</summary>
    struct TableBytes
    {
        size_t Payload = 0;
        size_t Allocated = 0;

        template <typename Vector> void Add(const Vector& vector)
        {
            using Value = typename Vector::value_type;
            Payload += vector.size() * sizeof(Value);
            Allocated += vector.capacity() * sizeof(Value);
        }

        /// <summary>
        /// The index by name (version 1's): a node a name (its key, its number, the link and the hash) and the buckets;
        /// a name longer than the string's own room is allocated apart. The allocator's rounding isn't known.
        /// </summary>
        void Add(const std::unordered_map<std::string, int32_t>& index)
        {
            constexpr size_t NodeBytes = sizeof(std::pair<const std::string, int32_t>) + sizeof(void*) + sizeof(size_t);
            const size_t inlineRoom = std::string().capacity();
            size_t bytes = index.size() * NodeBytes + index.bucket_count() * sizeof(void*);

            for (const auto& [name, entry] : index)
            {
                bytes += name.capacity() > inlineRoom ? name.capacity() + 1 : 0;
            }

            Payload += bytes;
            Allocated += bytes;
        }

        void CountIn(MCMemoryLedger::MCShare& ledger) const
        {
            ledger.Set({.Payload = static_cast<int64_t>(Payload), .Allocated = static_cast<int64_t>(Allocated)});
        }
    };
}

void MCFastFile::CountTables()
{
    TableBytes bytes;
    bytes.Add(_Streams);
    bytes.Add(_EntryKeys);
    bytes.Add(_Placed);
    bytes.Add(_FolderKeys);
    bytes.Add(_FolderFacts);
    bytes.Add(_Facts);
    bytes.CountIn(_Ledger);
}

MCFastFile::OpenFileShares MCFastFile::OpenFileSharesOf(std::optional<uint64_t> limit)
{
    // Of the files the process may hold open: half left to the game's others, the HD art at most a quarter.
    constexpr uint64_t OthersShare = 2;
    constexpr uint64_t HdArtShare = 4;

    if (!limit.has_value())
    {
        return OpenFileShares{.HdArt = HdArtMostOpen, .Archives = std::numeric_limits<size_t>::max()};
    }

    const uint64_t ours = *limit / OthersShare;
    const uint64_t hdArt = std::min<uint64_t>(HdArtMostOpen, *limit / HdArtShare);
    return OpenFileShares{
        .HdArt = static_cast<size_t>(hdArt),
        .Archives = static_cast<size_t>(std::min<uint64_t>(ours - hdArt, std::numeric_limits<size_t>::max()))};
}

void MCFastFile::CountDirectory(Directory& directory)
{
    TableBytes bytes;
    bytes.Add(directory.Entries);
    bytes.Add(directory.ByOffset);
    bytes.Add(directory.Index);
    bytes.CountIn(directory.Ledger);
}

std::span<const uint8_t> MCFastFile::EntryIn(int32_t index, const std::vector<uint8_t>& stream) const
{
    if (!_Version2)
    {
        return stream;
    }

    const Placed& placed = _Placed.at(static_cast<size_t>(index));
    return std::span<const uint8_t>(stream).subspan(placed.At, placed.Bytes);
}

std::optional<int32_t> MCFastFile::Find(std::string_view gamePath) const
{
    if (_Version2)
    {
        const std::optional<size_t> found = MCPackArchive::KeyIndex(_EntryKeys, PathKey(gamePath));
        return found.has_value() ? std::optional<int32_t>(static_cast<int32_t>(*found)) : std::nullopt;
    }

    if (const auto found = _Directory->Index.find(IndexKey(gamePath)); found != _Directory->Index.end())
    {
        return found->second;
    }

    return std::nullopt;
}

std::optional<MCDiskFile> MCFastFile::OpenAnother() const
{
    // A file changed since (another written in its place) would be read by the old directory's offsets.
    std::error_code error;
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(_Path, error);

    if (error || written != _Written)
    {
        return std::nullopt;
    }

    std::optional<MCDiskFile> file = MCDiskFile::Open(_Path, MCDiskFileMode::Read, MCDiskFileReads::Direct);

    if (file.has_value() && file->Length() != _Length)
    {
        file.reset();
    }

    return file;
}

MCOptionalRef<MCDiskFile> MCFastFile::File()
{
    if (!_Handle.has_value())
    {
        // Released: opened again only if it is the file the directory was read from.
        _Handle = OpenAnother();
    }

    return _Handle.has_value() ? MCOptionalRef<MCDiskFile>(*_Handle) : std::nullopt;
}

std::vector<uint8_t> MCFastFile::ReadStored(int32_t index)
{
    const MCFileEntry entry = EntryAt(index);

    // Port-only: bytes held (HoldPieces) are taken from memory, the file not opened again.
    if (const std::optional<Held> held = HeldOf(index); held.has_value())
    {
        return std::vector<uint8_t>(held->Stored.begin(), held->Stored.end());
    }

    const MCOptionalRef<MCDiskFile> opened = File();
    return opened ? StoredBytes(entry, *opened) : std::vector<uint8_t>();
}

std::vector<uint8_t> MCFastFile::ReadStored(int32_t index, MCDiskFile& file) const
{
    if (const std::optional<Held> held = HeldOf(index); held.has_value())
    {
        return std::vector<uint8_t>(held->Stored.begin(), held->Stored.end());
    }

    return StoredBytes(EntryAt(index), file);
}

int32_t MCFastFile::ReadEntry(int32_t index, std::span<uint8_t> data)
{
    const MCFileEntry entry = EntryAt(index);
    const MCOptionalRef<MCDiskFile> opened = File();

    if (!opened)
    {
        return 0;
    }

    MCDiskFile& file = *opened;
    data = data.first(std::min(data.size(), static_cast<size_t>(std::max(entry.RealSize, 0))));
    const auto offset = static_cast<uint32_t>(entry.Offset);
    // Port-only (lib/MCFirstUse.h): the entry a read or unpack below is for.
    const auto name = [&entry] { return std::string(entry.GetName()); };
    const MCFirstUseContext context(name);

    if (entry.Size == entry.RealSize)
    {
        return static_cast<int32_t>(file.ReadAt(offset, data));
    }

    // Packed: read the whole stored entry and unpack it (no more than the archive holds past the entry's start).
    const uint32_t stored = file.Length() - std::min(file.Length(), offset);
    std::vector<uint8_t> packed(std::min<size_t>(static_cast<size_t>(std::max(entry.Size, 0)), stored));
    packed.resize(file.ReadAt(offset, packed));
    const int32_t unpacked = LZDecomp(data, packed);
    return unpacked == entry.RealSize ? unpacked : 0;
}
