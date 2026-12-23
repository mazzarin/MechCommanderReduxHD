#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCFastFile.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCPacketFile.h"
#include "platform/MCFileSystem.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// What HD art says of itself, for the tests, the tools and the frame log (sprite/MCHdArt.h): the trace of its reads
// (OpenTrace), the guard that notes reads of the original's art (GuardOriginalReads), and its counts.

using namespace MCHdArtParts;

namespace
{
    /// <summary>
    /// The trace's number for <paramref name="archive"/>, its path (from the pack's folder) written the first time:
    /// <c>P number path</c>. With Trace::Lock held.
    /// </summary>
    size_t TraceArchive(Trace& trace, const std::shared_ptr<MCHdArchive>& archive)
    {
        const auto [found, fresh] = trace.Archives.try_emplace(archive, trace.Archives.size());

        if (fresh)
        {
            trace.Out << std::format("P\t{}\t{}\n", found->second,
                                     MCFileSystem::ToUtf8(archive->Path.lexically_relative(trace.Pack)));
        }

        return found->second;
    }

    /// <summary>The name the trace gives reads of <paramref name="kind"/>.</summary>
    std::string_view TraceKind(AheadKind kind)
    {
        constexpr std::array<std::string_view, AheadKinds> names{"load", "next",  "start", "soon",
                                                                 "set",  "steps", "hold",  "gpu"};
        return names[std::to_underlying(kind)];
    }
}

namespace MCHdArtParts
{
    Trace& TheTrace()
    {
        static Trace trace;
        return trace;
    }

    /// <summary>Whether the HD trace is open: its lines cost a test each while it isn't.</summary>
    bool Tracing()
    {
        return TheTrace().On.load(std::memory_order_relaxed);
    }

    /// <summary>The microseconds since the trace opened. With Trace::Lock held.</summary>
    int64_t TraceNow(const Trace& trace)
    {
        return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - trace.Start)
            .count();
    }

    /// <summary>
    /// Traces <paramref name="read"/> asked for as a read of <paramref name="kind"/>: <c>A time kind archive offset
    /// stored entry</c>.
    /// </summary>
    void TraceAsked(const AheadRead& read, AheadKind kind)
    {
        if (!Tracing())
        {
            return;
        }

        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        const MCFileEntry& entry = read.From->Archive->File->EntryAt(read.Entry.Index);
        trace.Out << std::format("A\t{}\t{}\t{}\t{}\t{}\t{}\n", TraceNow(trace), TraceKind(kind),
                                 TraceArchive(trace, read.From->Archive), entry.Offset, entry.Size, read.Entry.Entry);
    }

    /// <summary>
    /// Traces a reader's read of <paramref name="run"/> and the <paramref name="joined"/> reads it served that were asked
    /// for while it read (JoinRead), begun <paramref name="begun"/> (TraceNow's), its bytes in by <paramref name="read"/>,
    /// its frames unpacked by now: <c>R begun read unpacked kind archive offset bytes entries</c>, the entries the run's
    /// and the joined; or, none read (its streams kept unpacked from an earlier read), <c>K begun unpacked kind archive
    /// offset entries</c>.
    /// </summary>
    void TraceRun(const std::vector<AheadRead>& run, size_t joined, int64_t begun, std::optional<int64_t> read)
    {
        if (!Tracing() || run.empty())
        {
            return;
        }

        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        const auto [start, end] = RunSpan(run);
        const std::string_view kind = TraceKind(run.front().From->Kind);
        const size_t archive = TraceArchive(trace, run.front().From->Archive);

        if (!read.has_value())
        {
            trace.Out << std::format("K\t{}\t{}\t{}\t{}\t{}\t{}\n", begun, TraceNow(trace), kind, archive, start,
                                     run.size() + joined);
            return;
        }

        trace.Out << std::format("R\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", begun, *read, TraceNow(trace), kind, archive,
                                 start, end - start, run.size() + joined);
    }

    /// <summary>
    /// Port-only: traces one of the hold's reads (HoldRun) of <paramref name="archive"/>, begun <paramref name="begun"/>
    /// (TraceNow's), its bytes in by <paramref name="read"/>: <c>H begun read archive offset bytes streams</c>, the
    /// streams those it holds.
    /// </summary>
    void TraceHold(const std::shared_ptr<MCHdArchive>& archive, int64_t begun, int64_t read, uint64_t offset,
                   uint64_t bytes, size_t streams)
    {
        if (!Tracing())
        {
            return;
        }

        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        trace.Out << std::format("H\t{}\t{}\t{}\t{}\t{}\t{}\n", begun, read, TraceArchive(trace, archive), offset,
                                 bytes, streams);
    }

    /// <summary>TraceNow's time, when tracing (0 when not).</summary>
    int64_t TraceTime()
    {
        if (!Tracing())
        {
            return 0;
        }

        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        return TraceNow(trace);
    }

    /// <summary>
    /// Traces frame <paramref name="key"/>'s first use, <paramref name="how"/> it came (kept: read ahead and kept; taken
    /// from the readers as drawn; read by the game's thread; lacked: not in the pack), the game's thread's
    /// <paramref name="micros"/> on it: <c>U time how folder name micros</c>, the folder from the pack's.
    /// </summary>
    void TraceUse(const FrameKey& key, std::string_view how, int64_t micros)
    {
        if (!Tracing())
        {
            return;
        }

        const FrameFolder& folder = TheState().Folders.at(key.Folder);
        const std::string name = folder.Names == Naming::Hash ? HashName(key.Name) : NumberedName(key.Name);
        const std::string path = MCFileSystem::ToUtf8(folder.Path.lexically_relative(folder.Root));
        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        trace.Out << std::format("U\t{}\t{}\t{}\t{}\t{}\n", TraceNow(trace), how, path, name, micros);
    }
}

size_t MCHdArt::FramesRead()
{
    return TheState().Read;
}

bool MCHdArt::OpenTrace(const std::filesystem::path& path)
{
    CloseTrace();
    Trace& trace = TheTrace();
    std::scoped_lock lock(trace.Lock);
    trace.Out.open(path, std::ios::binary | std::ios::trunc);

    if (!trace.Out)
    {
        return false;
    }

    trace.Start = std::chrono::steady_clock::now();
    trace.Archives.clear();
    trace.Pack = PackFolder();
    trace.On = true;
    return true;
}

void MCHdArt::CloseTrace()
{
    Trace& trace = TheTrace();
    std::scoped_lock lock(trace.Lock);
    trace.On = false;
    trace.Out.close();
}

void MCHdArt::TraceNote(std::string_view text)
{
    if (Tracing())
    {
        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        trace.Out << std::format("N\t{}\t{}\n", TraceNow(trace), text);
    }
}

namespace
{
    /// <summary>
    /// Port-only (MCHdArt::GuardOriginalReads): the reads of the original's art noted while the guard is on, by kind,
    /// each with its first few; whether it's on (tested without the lock).
    /// </summary>
    struct Guard
    {
        /// <summary>A packet file's read from the disk while the guard is on, judged when the reads are asked for.</summary>
        struct DiskRead
        {
            std::filesystem::path Path;
            uint64_t Offset = 0;
            uint64_t Bytes = 0;
            bool Ahead = false;
        };

        std::mutex Lock;
        std::atomic<bool> On = false;
        std::map<std::string, MCHdArt::GuardedRead, std::less<>> Reads;
        size_t Examples = MCHdArt::GuardExamples;
        /// <summary>The packet files' reads from the disk not judged yet (GuardDiskRead).</summary>
        std::vector<DiskRead> DiskReads;
        /// <summary>The original's art files (MCHdArt::GuardArtFile), by their names in upper case.</summary>
        std::set<std::string, std::less<>> ArtFiles;
        /// <summary>Each art file's tables, read once (MCPacketFile::TablesIn), by its path.</summary>
        std::map<std::filesystem::path, std::vector<MCPacketTable>> Tables;
    };

    Guard& TheGuard()
    {
        static Guard guard;
        return guard;
    }

    /// <summary>
    /// The guard's note of <paramref name="kind"/>'s read, <paramref name="what"/> an example, with its lock held.
    /// </summary>
    void AddGuardedRead(Guard& guard, std::string_view kind, std::string_view what)
    {
        auto found = guard.Reads.find(kind);

        if (found == guard.Reads.end())
        {
            found = guard.Reads.emplace(std::string(kind), MCHdArt::GuardedRead{.Kind = std::string(kind)}).first;
        }

        if (found->second.Examples.size() < guard.Examples)
        {
            found->second.Examples.emplace_back(what);
        }

        found->second.Count++;
    }

    /// <summary>The upper-case name of the file <paramref name="gamePath"/> names, without its folders.</summary>
    std::string FileNameOf(std::string_view gamePath)
    {
        const size_t slash = gamePath.find_last_of("/\\");
        return Upper(slash == std::string_view::npos ? gamePath : gamePath.substr(slash + 1));
    }

    /// <summary>
    /// MCFilesAhead's watch while the guard is on (any thread): a packet file's read from the disk kept to be judged
    /// against its tables (JudgeDiskReads), the game's art files being known only once the load opens them.
    /// </summary>
    void GuardDiskRead(const std::filesystem::path& path, uint64_t offset, uint64_t bytes, bool ahead)
    {
        Guard& guard = TheGuard();

        if (!guard.On.load(std::memory_order_relaxed) || Upper(MCFileSystem::ToUtf8(path.extension())) != ".PAK")
        {
            return;
        }

        std::scoped_lock lock(guard.Lock);
        guard.DiskReads.push_back(Guard::DiskRead{.Path = path, .Offset = offset, .Bytes = bytes, .Ahead = ahead});
    }

    /// <summary>
    /// <paramref name="path"/>'s tables, read through a handle of the guard's own (not the game's files, whose reads
    /// the guard watches).
    /// </summary>
    std::vector<MCPacketTable> GuardTablesOf(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::error_code error;
        const uint64_t length = std::filesystem::file_size(path, error);

        if (!file || error)
        {
            SDL_Log("MCHdArt: the guard couldn't read the tables of %s (%s): its reads count whole",
                    MCFileSystem::ToUtf8(path).c_str(), error ? error.message().c_str() : "not opened");
            return {};
        }

        return MCPacketFile::TablesIn(
            [&file](uint64_t at, std::span<uint8_t> into)
            {
                file.clear();
                file.seekg(static_cast<std::streamoff>(at));
                file.read(reinterpret_cast<char*>(into.data()), static_cast<std::streamsize>(into.size()));
                return file.gcount() == static_cast<std::streamsize>(into.size());
            },
            length);
    }

    /// <summary>
    /// Judges the packet files' reads from the disk kept so far (GuardDiskRead), with the guard's lock held: each read
    /// of an art file's bytes (MCHdArt::GuardArtFile) past its tables is a read of the original's pictures, noted by
    /// whether a list's read ahead or the game read it. Reads of other packet files are let go; <paramref name="noting"/>
    /// false (no version 2 pack drawn) notes none.
    /// </summary>
    void JudgeDiskReads(Guard& guard, bool noting)
    {
        for (const Guard::DiskRead& read : std::exchange(guard.DiskReads, {}))
        {
            const std::string name = FileNameOf(MCFileSystem::ToUtf8(read.Path));

            if (!noting || !guard.ArtFiles.contains(name))
            {
                continue;
            }

            auto tables = guard.Tables.find(read.Path);

            if (tables == guard.Tables.end())
            {
                tables = guard.Tables.emplace(read.Path, GuardTablesOf(read.Path)).first;
            }

            uint64_t inTables = 0;

            for (const MCPacketTable& table : tables->second)
            {
                const uint64_t from = std::max(read.Offset, table.Offset);
                const uint64_t to = std::min(read.Offset + read.Bytes, table.Offset + table.Bytes);
                inTables += to > from ? to - from : 0;
            }

            if (const uint64_t past = read.Bytes - inTables; past > 0)
            {
                AddGuardedRead(
                    guard, read.Ahead ? MCHdArt::ArtFileReadAhead : MCHdArt::ArtFileRead,
                    std::format("{} at {}: {} bytes, {} past its tables", name, read.Offset, read.Bytes, past));
            }
        }
    }
}

void MCHdArt::GuardOriginalReads(bool on, size_t examples)
{
    Guard& guard = TheGuard();
    std::scoped_lock lock(guard.Lock);
    guard.Reads.clear();
    guard.DiskReads.clear();
    guard.Examples = examples;
    guard.On = on;
    MCFilesAhead::WatchDiskReads(on ? &GuardDiskRead : nullptr);
}

void MCHdArt::GuardArtFile(std::string_view gamePath)
{
    Guard& guard = TheGuard();
    std::scoped_lock lock(guard.Lock);
    guard.ArtFiles.insert(FileNameOf(gamePath));
}

bool MCHdArt::GuardingOriginalReads()
{
    return TheGuard().On.load(std::memory_order_relaxed) && Active() && TheState().PackFormatRead >= PackFormat;
}

void MCHdArt::NoteOriginalRead(std::string_view kind, std::string_view what)
{
    if (!GuardingOriginalReads())
    {
        return;
    }

    Guard& guard = TheGuard();
    std::scoped_lock lock(guard.Lock);
    AddGuardedRead(guard, kind, what);
}

auto MCHdArt::GuardedReads() -> std::optional<std::vector<GuardedRead>>
{
    const bool noting = GuardingOriginalReads();
    Guard& guard = TheGuard();
    std::scoped_lock lock(guard.Lock);

    if (!guard.On)
    {
        return std::nullopt;
    }

    JudgeDiskReads(guard, noting);

    std::vector<GuardedRead> reads;
    std::ranges::transform(guard.Reads, std::back_inserter(reads), [](const auto& entry) { return entry.second; });
    return reads;
}

size_t MCHdArt::ArchivesOpen()
{
    State& state = TheState();
    const auto open = [](const auto& archive) { return archive.second != nullptr; };
    ReadAhead& ahead = state.Ahead;
    std::scoped_lock lock(ahead.Lock);
    const auto openedAhead = [](const auto& archive)
    { return archive.second.Archive.has_value() && *archive.second.Archive != nullptr; };
    return static_cast<size_t>(std::ranges::count_if(state.Archives, open) +
                               std::ranges::count_if(ahead.Opened, openedAhead));
}

size_t MCHdArt::ReaderFilesOpened()
{
    State& state = TheState();
    std::scoped_lock lock(state.ArchiveFiles);
    return state.ReaderOpens;
}

size_t MCHdArt::ArchiveFilesOpen()
{
    State& state = TheState();
    std::scoped_lock lock(state.ArchiveFiles);
    return state.ReaderFiles + static_cast<size_t>(std::ranges::count_if(state.OpenFiles,
                                                                         [](const std::weak_ptr<MCFastFile>& kept)
                                                                         {
                                                                             const std::shared_ptr<MCFastFile> file =
                                                                                 kept.lock();
                                                                             return file != nullptr && file->IsOpen();
                                                                         }));
}

std::chrono::nanoseconds MCHdArt::ReadTime()
{
    return TheState().ReadTime;
}
