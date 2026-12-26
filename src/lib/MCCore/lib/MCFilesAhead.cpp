#include "stdafx.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCDiskFile.h"
#include "lib/MCReleaseData.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCLz.h"
#include "lib/MCWorkers.h"
#include "platform/MCFileSystem.h"

#include <atomic>
#include <charconv>
#include <condition_variable>
#include <limits>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace
{
    /// <summary>The helpers beside the reading thread, at most.</summary>
    constexpr size_t MostHelpers = 3;
    /// <summary>
    /// The files a part of the reads takes, in each archive's order (each part opens its own handles on the archives it
    /// reads: a stream can't be read from two threads at once).
    /// </summary>
    constexpr size_t FilesAPart = 64;

    /// <summary>
    /// A file's key: its game path upper-cased, its slashes as spelled (the archives match names so: MCFastFile::Find).
    /// </summary>
    std::string KeyOf(std::string_view gamePath)
    {
        std::string key;
        key.reserve(gamePath.size());

        for (const char c : gamePath)
        {
            key.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
        }

        return key;
    }

    /// <summary>
    /// <paramref name="key"/> with either slash a backslash: the loose file every spelling of it names (MCFileSystem
    /// takes both), which a write to any of them changes.
    /// </summary>
    std::string LooseOf(std::string_view key)
    {
        std::string loose(key);
        std::ranges::replace(loose, '/', '\\');
        return loose;
    }

    /// <summary>
    /// What the game's thread and the reads share, under Lock. A key asked for is in Pending until its read ends, then
    /// in Held if it was kept; a key dropped while pending goes in Dropped, and its read keeps nothing.
    /// </summary>
    struct State
    {
        std::mutex Lock;
        /// <summary>Told as each part of the reads ends.</summary>
        std::condition_variable Read;
        std::unordered_set<std::string> Pending;
        std::unordered_set<std::string> Dropped;
        std::unordered_map<std::string, MCFilesAhead::MCAheadFile> Held;
        /// <summary>Whether a read ahead is pending or held (Drop and Take look first, without the lock).</summary>
        std::atomic<bool> Any = false;
        size_t Taken = 0;
        size_t Looks = 0;
        /// <summary>The noting thread (none: not noting), and the files noted, by key and in order.</summary>
        std::optional<std::thread::id> Noting;
        std::unordered_set<std::string> NotedKeys;
        std::vector<std::string> Noted;
        /// <summary>The reading thread; last, so it stops before the rest goes.</summary>
        std::jthread Reader;
    };

    State& TheState()
    {
        static State state;
        return state;
    }

    /// <summary>
    /// <paramref name="gamePath"/> looked for as MCFile::Open looks for a file to read, past the loose files: the bytes
    /// of the first archive's entry of that name (through <paramref name="handles"/>, a handle of this thread's own on
    /// each archive, opened as needed), not found, or none when MCFile::Open must look itself (a file put, loose or in
    /// memory; an entry larger than MostFileBytes, or than <paramref name="room"/> leaves).
    /// </summary>
    std::optional<MCFilesAhead::MCAheadFile> ReadFromArchives(const std::string& gamePath,
                                                              const MCFastFileSet& archives,
                                                              std::vector<std::optional<MCDiskFile>>& handles,
                                                              std::atomic<size_t>& room);

    std::optional<MCFilesAhead::MCAheadFile> LookFor(const std::string& gamePath, MCFastFileSet& archives,
                                                     std::vector<std::optional<MCDiskFile>>& handles,
                                                     std::vector<std::optional<MCDiskFile>>& copyHandles,
                                                     std::atomic<size_t>& room)
    {
        const uint32_t switches = MCReleaseData::Switches();

        if (MCFileSystem::PutsImage(gamePath))
        {
            return std::nullopt;
        }

        std::optional<MCFilesAhead::MCAheadFile> found;

        // A file a match reads from the release's own copy (lib/MCReleaseData.h), where MCFile::Open reads it.
        // Port-only (0.9.2's menus' delays): from the copy's archives here; a loose one left to its open, as the game
        // folder's are.
        if (const MCReleaseData::MCHeld held = MCReleaseData::Find(gamePath); held)
        {
            if (!held.InArchive)
            {
                return std::nullopt;
            }

            found = ReadFromArchives(gamePath, MCReleaseData::Archives(), copyHandles, room);

            // The copy said it holds it: not found there is MCFile::Open's to say.
            if (found.has_value() && !found->Found)
            {
                return std::nullopt;
            }
        }
        else if (MCDiskFile::Open(MCFileSystem::Resolve(gamePath), MCDiskFileMode::Read, MCDiskFileReads::Buffered)
                     .has_value() ||
                 MCFileSystem::FindImage(gamePath).has_value())
        {
            return std::nullopt;
        }
        else
        {
            found = ReadFromArchives(gamePath, archives, handles, room);
        }

        if (found.has_value())
        {
            found->Switches = switches;
        }

        return found;
    }

    /// <summary>
    /// Port-only (0.9.2's menus' delays): <paramref name="file"/>, unless what's read changed while it was read (a match
    /// begun or ended: MCAheadFile::Switches); then none, left to MCFile::Open on the game's thread, so the pictures
    /// MCRmlArt and MCHdArt keep aren't the other copy's.
    /// </summary>
    std::optional<MCFilesAhead::MCAheadFile> Current(std::optional<MCFilesAhead::MCAheadFile> file)
    {
        if (file.has_value() && file->Switches != MCReleaseData::Switches())
        {
            return std::nullopt;
        }

        return file;
    }

    /// <summary>
    /// <paramref name="gamePath"/>'s entry in the first of <paramref name="archives"/> holding it, read through
    /// <paramref name="handles"/> (this thread's own, opened as needed) and unpacked; not found when none holds it;
    /// none when it's past MostFileBytes or what <paramref name="room"/> leaves, or its archive can't be opened.
    /// </summary>
    std::optional<MCFilesAhead::MCAheadFile> ReadFromArchives(const std::string& gamePath,
                                                              const MCFastFileSet& archives,
                                                              std::vector<std::optional<MCDiskFile>>& handles,
                                                              std::atomic<size_t>& room)
    {
        const std::vector<std::unique_ptr<MCFastFile>>& files = archives.Files();
        handles.resize(files.size());

        for (size_t archive = 0; archive < files.size(); ++archive)
        {
            const MCFastFile& fastFile = *files[archive];
            const std::optional<int32_t> index = fastFile.Find(gamePath);

            if (!index.has_value())
            {
                continue;
            }

            // Port-only (the Astra review of 0.9.2's menus): a version 2 archive (an HD pack's, put among the game's)
            // keeps no directory to read an entry by here (MCFastFile::GetEntries is empty): its entry left to
            // MCFile::Open, which reads it the archive's own way, not looked for further on.
            if (fastFile.IsVersion2())
            {
                return std::nullopt;
            }

            const MCFileEntry& entry = fastFile.GetEntries()[static_cast<size_t>(*index)];
            const auto size = static_cast<size_t>(std::max(entry.RealSize, 0));
            size_t left = room.load();

            do
            {
                if (size > MCFilesAhead::MostFileBytes || size > left)
                {
                    return std::nullopt;
                }
            } while (!room.compare_exchange_weak(left, left - size));

            if (!handles[archive].has_value())
            {
                handles[archive] = fastFile.OpenAnother();
            }

            if (!handles[archive].has_value())
            {
                room += size;
                return std::nullopt;
            }

            // As MCFastFileSet::Read reads it: a packed entry that doesn't unpack fully keeps what did, the rest zero.
            std::vector<uint8_t> stored = fastFile.ReadStored(*index, *handles[archive]);
            MCFilesAhead::MCAheadFile found{.Found = true, .Bytes = std::vector<uint8_t>(size)};

            if (entry.Size == entry.RealSize)
            {
                std::ranges::copy(std::span(stored).first(std::min(stored.size(), size)), found.Bytes.begin());
            }
            else
            {
                LZDecomp(found.Bytes, stored);
            }

            return found;
        }

        return MCFilesAhead::MCAheadFile{};
    }

    /// <summary>
    /// <paramref name="gamePaths"/> in the order they lie in <paramref name="archives"/>: by the first archive holding
    /// each, then its place there, those none holds last; so that a part reads one archive's neighbouring entries in
    /// turn, as HD art's readers read theirs.
    /// </summary>
    void InArchiveOrder(std::vector<std::string>& gamePaths, const MCFastFileSet& archives)
    {
        struct Place
        {
            size_t Archive = 0;
            int32_t Offset = 0;
        };

        const std::vector<std::unique_ptr<MCFastFile>>& files = archives.Files();
        std::vector<std::pair<Place, std::string>> placed;
        placed.reserve(gamePaths.size());

        for (std::string& gamePath : gamePaths)
        {
            Place place{.Archive = files.size()};

            for (size_t archive = 0; archive < files.size(); ++archive)
            {
                // A version 2 archive's entries by their rows (it keeps no directory: MCFastFile::EntryAt).
                if (const std::optional<int32_t> index = files[archive]->Find(gamePath); index.has_value())
                {
                    place = {archive, files[archive]->EntryAt(*index).Offset};
                    break;
                }
            }

            placed.emplace_back(place, std::move(gamePath));
        }

        std::ranges::stable_sort(
            placed, [](const auto& a, const auto& b)
            { return std::tie(a.first.Archive, a.first.Offset) < std::tie(b.first.Archive, b.first.Offset); });
        gamePaths.clear();

        for (auto& [place, gamePath] : placed)
        {
            gamePaths.push_back(std::move(gamePath));
        }
    }

    /// <summary>A piece's place in its file: where it starts, and its bytes.</summary>
    using Span = std::pair<uint64_t, uint64_t>;

    /// <summary>A piece a load read: its place, and how it joins its neighbours.</summary>
    struct NotedPiece
    {
        uint64_t Offset = 0;
        uint64_t Bytes = 0;
        MCPieceJoin Join = MCPieceJoin::AcrossGaps;
    };

    /// <summary>The watch told of every read from the disk (MCFilesAhead::WatchDiskReads; null: none).</summary>
    std::atomic<MCFilesAhead::MCDiskReadWatch> DiskReadWatch = nullptr;

    /// <summary>Whether this thread reads a list's pieces ahead (MCFilesAhead::ReadPiecesAhead's).</summary>
    thread_local bool ReadingPiecesAhead = false;

    /// <summary>
    /// What the noting of the load's pieces and their reads ahead share, under Lock (see MCFilesAhead::MCFilePiece).
    /// </summary>
    struct PieceState
    {
        std::mutex Lock;
        /// <summary>Whether a thread notes pieces (ReadFromDisk looks first, without the lock), and which.</summary>
        std::atomic<bool> Noting = false;
        std::optional<std::thread::id> NotingThread;
        /// <summary>The pieces the noting thread read, by the path it read them through, as read.</summary>
        std::map<std::filesystem::path, std::vector<NotedPiece>> Read;
        /// <summary>The bytes the reads ahead have read (PiecesReadBytes).</summary>
        std::atomic<uint64_t> ReadAheadBytes = 0;
        /// <summary>The thread reading pieces ahead; last, so it stops before the rest goes.</summary>
        std::jthread Reader;
    };

    PieceState& ThePieces()
    {
        static PieceState pieces;
        return pieces;
    }

    /// <summary>
    /// <paramref name="pieces"/> in order, those that overlap or meet joined, and those within MCDiskFile::RunGapBytes of
    /// each other too (one read takes both across the gap: SPEC-first-use.md's rule) unless either side of the gap is a
    /// table's (MCPieceJoin::Meeting: the gap is its packets, the original's pictures); those of no bytes left out.
    /// </summary>
    std::vector<Span> Joined(std::vector<NotedPiece> pieces)
    {
        std::ranges::sort(pieces, {}, [](const NotedPiece& piece) { return Span(piece.Offset, piece.Bytes); });
        std::vector<Span> joined;
        // Whether the last joined piece ends with a table's bytes.
        bool endsWithTable = false;

        for (const NotedPiece& piece : pieces)
        {
            if (piece.Bytes == 0)
            {
                continue;
            }

            const bool table = piece.Join == MCPieceJoin::Meeting;
            const uint64_t end = piece.Offset + piece.Bytes;
            const uint64_t gap = endsWithTable || table ? 0 : MCDiskFile::RunGapBytes;

            if (!joined.empty() && piece.Offset <= joined.back().first + joined.back().second + gap)
            {
                Span& last = joined.back();
                const uint64_t lastEnd = last.first + last.second;
                endsWithTable = end > lastEnd ? table : endsWithTable || (end == lastEnd && table);
                last.second = std::max(lastEnd, end) - last.first;
            }
            else
            {
                joined.emplace_back(piece.Offset, piece.Bytes);
                endsWithTable = table;
            }
        }

        return joined;
    }

    /// <summary>
    /// <paramref name="path"/>'s place under the game folder <paramref name="root"/> (both made absolute), <c>/</c>
    /// between its parts; none when it lies outside (the user folder, the HD pack).
    /// </summary>
    std::optional<std::string> InGameFolder(const std::filesystem::path& path, const std::filesystem::path& root)
    {
        std::error_code error;
        const std::filesystem::path absolute = std::filesystem::absolute(path, error).lexically_normal();
        const std::filesystem::path base = std::filesystem::absolute(root, error).lexically_normal();

        if (error || root.empty())
        {
            return std::nullopt;
        }

        const std::filesystem::path relative = absolute.lexically_relative(base);

        if (relative.empty() || relative.is_absolute() || *relative.begin() == "..")
        {
            return std::nullopt;
        }

        std::string name = MCFileSystem::ToUtf8(relative);
        std::ranges::replace(name, '\\', '/');
        return name;
    }

    /// <summary>Whether <paramref name="file"/>, as a list names it, lies under the game folder.</summary>
    bool UnderGameFolder(std::string_view file)
    {
        // No root of any kind: Windows takes "/etc/hosts", which names no drive, as relative.
        return !file.empty() && !MCFileSystem::FromUtf8(file).has_root_path() && !file.contains("..");
    }

    /// <summary>Reads <paramref name="piece"/> of <paramref name="file"/> into the system's cache, a run at a time.</summary>
    void ReadPiece(MCDiskFile& file, const MCFilesAhead::MCFilePiece& piece, std::vector<uint8_t>& buffer,
                   const std::stop_token& stop)
    {
        const uint64_t end = piece.Offset + piece.Bytes;

        for (uint64_t at = piece.Offset; at < end && !stop.stop_requested();)
        {
            // MCDiskFile places reads at 32-bit offsets, as the game's files are.
            if (at > std::numeric_limits<uint32_t>::max())
            {
                return;
            }

            const size_t ask = static_cast<size_t>(std::min<uint64_t>(buffer.size(), end - at));
            const size_t got = file.ReadAt(static_cast<uint32_t>(at), std::span(buffer).first(ask));
            ThePieces().ReadAheadBytes += got;

            // Fewer than asked: the file ends there.
            if (got < ask)
            {
                return;
            }

            at += got;
        }
    }

    /// <summary>Reads part <paramref name="part"/> of <paramref name="gamePaths"/>, keeping each file not dropped meanwhile.</summary>
    void ReadPart(const std::vector<std::string>& gamePaths, size_t part, MCFastFileSet& archives,
                  std::atomic<size_t>& room, const std::stop_token& stop)
    {
        State& state = TheState();
        std::vector<std::optional<MCDiskFile>> handles;
        std::vector<std::optional<MCDiskFile>> copyHandles;
        const size_t end = std::min(gamePaths.size(), (part + 1) * FilesAPart);

        for (size_t file = part * FilesAPart; file < end; ++file)
        {
            std::optional<MCFilesAhead::MCAheadFile> found;

            if (!stop.stop_requested())
            {
                try
                {
                    found = LookFor(gamePaths[file], archives, handles, copyHandles, room);
                }
                catch (const std::exception& error)
                {
                    SDL_Log("MCFilesAhead: reading %s ahead failed: %s (left to its open)", gamePaths[file].c_str(),
                            error.what());
                }
            }

            const std::string key = KeyOf(gamePaths[file]);
            std::scoped_lock lock(state.Lock);

            if (state.Pending.erase(key) != 0 && !state.Dropped.contains(key) && found.has_value())
            {
                state.Held.insert_or_assign(key, std::move(*found));
            }

            state.Read.notify_all();
        }
    }
}

std::optional<MCFilesAhead::MCAheadFile> MCFilesAhead::ReadOnAnyThread(std::string_view gamePath,
                                                                       MCFastFileSet& archives)
{
    const std::string path(gamePath);
    const uint32_t switches = MCReleaseData::Switches();
    // Port-only (0.9.2's menus' delays): in a match, a file the release's copy holds read from it (MCFile::Open's
    // place for it), as the files read ahead are.
    const MCReleaseData::MCHeld held = MCReleaseData::Find(path);

    // What LookFor leaves to MCFile::Open but a loose file, which is read here.
    if (MCFileSystem::PutsImage(path) || (!held && MCFileSystem::FindImage(path).has_value()))
    {
        return std::nullopt;
    }

    if (std::optional<MCDiskFile> loose = held.InArchive
                                              ? std::nullopt
                                              : MCDiskFile::Open(held.Loose.value_or(MCFileSystem::Resolve(path)),
                                                                 MCDiskFileMode::Read, MCDiskFileReads::Direct);
        loose.has_value())
    {
        MCAheadFile file{.Found = true, .Bytes = std::vector<uint8_t>(loose->Length()), .Switches = switches};

        if (loose->ReadAt(0, file.Bytes) != file.Bytes.size())
        {
            SDL_Log("MCFilesAhead: %s ended before its %zu bytes; left to its open", path.c_str(), file.Bytes.size());
            return std::nullopt;
        }

        return Current(std::move(file));
    }

    std::vector<std::optional<MCDiskFile>> handles;
    std::vector<std::optional<MCDiskFile>> copyHandles;
    std::atomic<size_t> room = MostFileBytes;
    return Current(LookFor(path, archives, handles, copyHandles, room));
}

void MCFilesAhead::StartNoting()
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);
    state.Noting = std::this_thread::get_id();
}

void MCFilesAhead::StopNoting()
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);
    state.Noting.reset();
}

void MCFilesAhead::Looked(std::string_view gamePath)
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);

    if (state.Noting != std::this_thread::get_id())
    {
        return;
    }

    ++state.Looks;

    if (state.NotedKeys.insert(KeyOf(gamePath)).second)
    {
        state.Noted.emplace_back(gamePath);
    }
}

std::vector<std::string> MCFilesAhead::Noted()
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);
    return state.Noted;
}

void MCFilesAhead::ReadAhead(std::vector<std::string> gamePaths, MCFastFileSet& archives)
{
    Forget();

    if (gamePaths.empty())
    {
        return;
    }

    State& state = TheState();

    {
        std::scoped_lock lock(state.Lock);

        for (const std::string& gamePath : gamePaths)
        {
            state.Pending.insert(KeyOf(gamePath));
        }

        state.Any = true;
    }

    state.Reader = std::jthread(
        [paths = std::move(gamePaths), &archives](const std::stop_token& stop) mutable
        {
            // Each file claims its room as it's read: past MostBytes in all, the rest are left to their opens.
            std::atomic<size_t> room = MostBytes;

            try
            {
                InArchiveOrder(paths, archives);
                MCWorkers helpers(MCWorkers::HelpersFor(MostHelpers));
                const size_t parts = (paths.size() + FilesAPart - 1) / FilesAPart;
                helpers.Run(parts, [&](size_t part) { ReadPart(paths, part, archives, room, stop); });
            }
            catch (const std::exception& error)
            {
                SDL_Log("MCFilesAhead: reading %zu files ahead failed: %s (left to their opens)", paths.size(),
                        error.what());
            }

            // Whatever a failed part left pending is its open's (this read ahead's are the only ones pending).
            State& state = TheState();
            std::scoped_lock lock(state.Lock);
            state.Pending.clear();
            state.Read.notify_all();
        });
}

std::optional<MCFilesAhead::MCAheadFile> MCFilesAhead::Take(std::string_view gamePath)
{
    State& state = TheState();

    if (!state.Any)
    {
        return std::nullopt;
    }

    const std::string key = KeyOf(gamePath);
    std::unique_lock lock(state.Lock);
    state.Read.wait(lock, [&] { return !state.Pending.contains(key); });
    const auto found = state.Held.find(key);

    // Port-only (0.9.2's menus' delays): looked for before a match began or ended (MCAheadFile::Switches), when it
    // was another file: MCFile::Open looks for it again.
    if (found == state.Held.end() || found->second.Switches != MCReleaseData::Switches())
    {
        return std::nullopt;
    }

    ++state.Taken;
    return found->second;
}

void MCFilesAhead::Drop(std::string_view gamePath)
{
    State& state = TheState();

    if (!state.Any)
    {
        return;
    }

    // Every spelling of the path, as a write to one is a write to all.
    const std::string loose = LooseOf(KeyOf(gamePath));
    std::scoped_lock lock(state.Lock);
    std::erase_if(state.Held, [&](const auto& held) { return LooseOf(held.first) == loose; });

    for (const std::string& pending : state.Pending)
    {
        if (LooseOf(pending) == loose)
        {
            state.Dropped.insert(pending);
        }
    }
}

void MCFilesAhead::Forget()
{
    State& state = TheState();

    if (state.Reader.joinable())
    {
        state.Reader.request_stop();
        state.Reader.join();
    }

    std::scoped_lock lock(state.Lock);
    state.Pending.clear();
    state.Dropped.clear();
    state.Held.clear();
    state.Any = false;
}

size_t MCFilesAhead::TakenCount()
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);
    return state.Taken;
}

size_t MCFilesAhead::LookedCount()
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);
    return state.Looks;
}

size_t MCFilesAhead::HeldCount()
{
    State& state = TheState();
    std::scoped_lock lock(state.Lock);
    return state.Held.size();
}

void MCFilesAhead::StartNotingPieces()
{
    PieceState& pieces = ThePieces();
    std::scoped_lock lock(pieces.Lock);
    pieces.Read.clear();
    pieces.NotingThread = std::this_thread::get_id();
    pieces.Noting = true;
}

void MCFilesAhead::StopNotingPieces()
{
    PieceState& pieces = ThePieces();
    std::scoped_lock lock(pieces.Lock);
    pieces.NotingThread.reset();
    pieces.Noting = false;
}

void MCFilesAhead::ReadFromDisk(const std::filesystem::path& path, uint64_t offset, uint64_t bytes, MCPieceJoin join)
{
    if (bytes == 0)
    {
        return;
    }

    if (const MCDiskReadWatch watch = DiskReadWatch.load(std::memory_order_acquire); watch != nullptr)
    {
        watch(path, offset, bytes, ReadingPiecesAhead);
    }

    PieceState& pieces = ThePieces();

    if (!pieces.Noting.load(std::memory_order_relaxed))
    {
        return;
    }

    std::scoped_lock lock(pieces.Lock);

    if (pieces.NotingThread == std::this_thread::get_id())
    {
        pieces.Read[path].push_back(NotedPiece{.Offset = offset, .Bytes = bytes, .Join = join});
    }
}

void MCFilesAhead::WatchDiskReads(MCDiskReadWatch watch)
{
    DiskReadWatch.store(watch, std::memory_order_release);
}

std::vector<MCFilesAhead::MCFilePiece> MCFilesAhead::NotedPieces()
{
    std::map<std::filesystem::path, std::vector<NotedPiece>> read;

    {
        PieceState& pieces = ThePieces();
        std::scoped_lock lock(pieces.Lock);
        read = pieces.Read;
    }

    // By name: two spellings of one file's path (a slash's way, a folder's case) are one file's pieces.
    const std::filesystem::path& root = MCFileSystem::GameRoot();
    std::map<std::string, std::vector<NotedPiece>> named;

    for (auto& [path, spans] : read)
    {
        if (const std::optional<std::string> file = InGameFolder(path, root); file.has_value())
        {
            std::vector<NotedPiece>& into = named[*file];
            into.insert(into.end(), spans.begin(), spans.end());
        }
    }

    std::vector<MCFilePiece> noted;

    for (auto& [file, spans] : named)
    {
        for (const auto& [offset, bytes] : Joined(std::move(spans)))
        {
            noted.push_back(MCFilePiece{.File = file, .Offset = offset, .Bytes = bytes});
        }
    }

    return noted;
}

void MCFilesAhead::ReadPiecesAhead(std::vector<MCFilePiece> pieces)
{
    ForgetPieces();

    if (pieces.empty())
    {
        return;
    }

    ThePieces().Reader = std::jthread(
        [root = MCFileSystem::GameRoot(), pieces = std::move(pieces)](const std::stop_token& stop)
        {
            ReadingPiecesAhead = true;

            try
            {
                std::vector<uint8_t> buffer(MCDiskFile::RunMostBytes);
                std::optional<MCDiskFile> file;
                // The file open: the piece's name, in the pieces this job keeps.
                MCOptionalRef<const std::string> open;

                for (const MCFilePiece& piece : pieces)
                {
                    if (stop.stop_requested())
                    {
                        return;
                    }

                    if (!open.has_value() || open->get() != piece.File)
                    {
                        open = piece.File;
                        file = MCDiskFile::Open(MCFileSystem::AsOnDisk(root / MCFileSystem::FromUtf8(piece.File)),
                                                MCDiskFileMode::Read, MCDiskFileReads::Direct);
                    }

                    if (file.has_value())
                    {
                        ReadPiece(*file, piece, buffer, stop);
                    }
                }
            }
            catch (const std::exception& error)
            {
                SDL_Log("MCFilesAhead: reading %zu pieces of the game's files ahead failed: %s (left to the load)",
                        pieces.size(), error.what());
            }
        });
}

void MCFilesAhead::ForgetPieces()
{
    PieceState& pieces = ThePieces();

    if (pieces.Reader.joinable())
    {
        pieces.Reader.request_stop();
        pieces.Reader.join();
    }
}

uint64_t MCFilesAhead::PiecesReadBytes()
{
    return ThePieces().ReadAheadBytes.load();
}

std::string MCFilesAhead::PiecesText(const std::vector<MCFilePiece>& pieces)
{
    std::string text;

    for (const MCFilePiece& piece : pieces)
    {
        text += std::format("{}\t{}\t{}\n", piece.File, piece.Offset, piece.Bytes);
    }

    return text;
}

std::vector<MCFilesAhead::MCFilePiece> MCFilesAhead::PiecesOfText(std::string_view text)
{
    std::vector<MCFilePiece> pieces;

    while (!text.empty())
    {
        const size_t lineEnd = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, lineEnd);
        text.remove_prefix(std::min(text.size(), lineEnd + 1));

        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }

        const size_t first = line.find('\t');
        const size_t second = first == std::string_view::npos ? first : line.find('\t', first + 1);

        if (second == std::string_view::npos)
        {
            continue;
        }

        MCFilePiece piece{.File = std::string(line.substr(0, first))};
        const std::string_view offset = line.substr(first + 1, second - first - 1);
        const std::string_view bytes = line.substr(second + 1);
        const auto readOffset = std::from_chars(offset.data(), offset.data() + offset.size(), piece.Offset);
        const auto readBytes = std::from_chars(bytes.data(), bytes.data() + bytes.size(), piece.Bytes);

        // A list from another program's file (a user's edit) names only pieces of the game folder's files.
        if (readOffset.ec == std::errc{} && readOffset.ptr == offset.data() + offset.size() &&
            readBytes.ec == std::errc{} && readBytes.ptr == bytes.data() + bytes.size() && piece.Bytes > 0 &&
            UnderGameFolder(piece.File))
        {
            pieces.push_back(std::move(piece));
        }
    }

    return pieces;
}
