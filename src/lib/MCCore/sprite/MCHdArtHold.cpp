#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFastFile.h"
#include "lib/MCFilesAhead.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCMemoryLedger.h"
#include "platform/MCMemoryRoom.h"
#include "sprite/MCHoldLists.h"
#include "terrain/MCGroundNames.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

// The mission held in memory (sprite/MCHdArt.h; the workspace's SPEC-memory.md): the archives' pieces the readers keep
// packed from the briefing or the load until the mission ends, as much as fits, the lists that say what a mission uses,
// and the 'Mechs placed and taken off.

using namespace MCHdArtParts;

namespace
{
    uint64_t UnpackedKept(const MCFastFile& file);
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (SPEC-memory.md's "From the briefing": a mission's list): notes <paramref name="folder"/> (one of the
    /// pack's, relative to it) among those the load handed the hold (MCHdArt::LoadFolders), while a load's fill runs.
    /// </summary>
    void NoteLoadFolder(const std::filesystem::path& folder)
    {
        State& state = TheState();

        if (state.RecordingLoad && state.LoadFolderKeys.insert(folder.generic_string()).second)
        {
            state.LoadFolders.push_back(folder);
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "The GPU from the briefing"): notes <paramref name="folders"/> (the pack's, relative to
    /// it) among those the briefing's hold was handed, each once, for the fill on the GPU (State::BriefingFillFolders).
    /// </summary>
    void NoteBriefingFillFolders(State& state, std::span<const std::filesystem::path> folders)
    {
        for (const std::filesystem::path& folder : folders)
        {
            if (state.BriefingFillKeys.insert(folder.generic_string()).second)
            {
                state.BriefingFillFolders.push_back(folder);
            }
        }
    }
}

namespace
{
    /// <summary>
    /// Port-only (MCHdArt::MechTakenOff): the archives handed the hold that only mechs taken off need: an archive standing
    /// for a folder of theirs (the nearest of its folders that has one, as OpenArchivesAhead finds it) that no folder of a
    /// mech placed or of the mission's own lies under; a mech's archives found in a few lookups each. The game's thread's;
    /// call with ReadAhead::Lock held.
    /// </summary>
    std::unordered_set<std::shared_ptr<MCHdArchive>> TakenOffArchives(const State& state)
    {
        const HoldQueue& holding = state.Ahead.Holding;
        std::vector<const std::filesystem::path*> off;
        std::vector<std::string_view> needed(state.ManifestFolders.begin(), state.ManifestFolders.end());

        for (const auto& [key, placed] : state.PlacedFolders)
        {
            if (placed.Mechs == 0)
            {
                off.push_back(&placed.Folder);
            }
            else
            {
                needed.push_back(key);
            }
        }

        std::unordered_set<std::shared_ptr<MCHdArchive>> archives;

        for (const std::filesystem::path* folder : off)
        {
            // Port-only (SPEC-campaigns.md's "HD"): as its archives were opened ahead (AskArchiveOpens).
            const auto [start, root, unmade] = KnownFolder(state, *folder);

            for (std::filesystem::path at = start; !unmade && at.has_relative_path() && at != root;
                 at = at.parent_path())
            {
                // The game's thread's archives, or one the readers opened that it hasn't taken yet; a folder without
                // one of its own passed for those above it.
                std::shared_ptr<MCHdArchive> archive;

                if (const auto known = state.Archives.find(KeyOfPath(at)); known != state.Archives.end())
                {
                    archive = known->second;
                }
                else if (const auto opened = state.Ahead.Opened.find(at); opened != state.Ahead.Opened.end())
                {
                    if (!opened->second.Archive.has_value())
                    {
                        break;
                    }

                    archive = *opened->second.Archive;
                }

                if (archive == nullptr)
                {
                    continue;
                }

                const std::string name = at.lexically_relative(root).generic_string();

                if (holding.Handed.contains(archive) && !archives.contains(archive) &&
                    std::ranges::none_of(needed, [&name](std::string_view listed) { return Under(listed, name); }))
                {
                    archives.insert(archive);
                }

                break;
            }
        }

        return archives;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (MCHdArt::MechTakenOff): whether <paramref name="folder"/> (the pack's) is only the mechs' taken off: one
    /// of a mech's placed, none placed now, and none of the mission's own.
    /// </summary>
    bool TakenOff(const State& state, const std::filesystem::path& folder)
    {
        if (state.PlacedFolders.empty())
        {
            return false;
        }

        const std::string key = folder.generic_string();
        const auto placed = state.PlacedFolders.find(key);
        return placed != state.PlacedFolders.end() && placed->second.Mechs == 0 &&
               !std::ranges::contains(state.ManifestFolders, key);
    }

    /// <summary>
    /// Port-only (MCHdArt::MechTakenOff): the bytes unpacked (UnpackedKept) of the archives handed the hold that only
    /// mechs taken off need (TakenOffArchives). Counted again only when the mechs placed or the archives handed change, so
    /// swapping mechs costs a frame little. The game's thread's; call with ReadAhead::Lock held.
    /// </summary>
    uint64_t TakenOffBytes(State& state)
    {
        const size_t handed = state.Ahead.Holding.Handed.size();

        if (state.PlacedCounted == state.PlacedGeneration && state.PlacedHanded == handed)
        {
            return state.TakenOffGpuBytes;
        }

        state.PlacedCounted = state.PlacedGeneration;
        state.PlacedHanded = handed;
        state.TakenOffGpuBytes = 0;

        for (const std::shared_ptr<MCHdArchive>& archive : TakenOffArchives(state))
        {
            state.TakenOffGpuBytes += UnpackedKept(*archive->File);
        }

        return state.TakenOffGpuBytes;
    }
}

namespace
{
    /// <summary>
    /// Port-only (HoldRun): a run of an archive's pieces (MCFastFile::HoldPiece) for the hold to read: the first, one past
    /// the last, the bytes they span, and the stored bytes of those it keeps (the bar counts them: MCHdArt::LoadFillShare).
    /// </summary>
    struct HoldSpan
    {
        std::shared_ptr<MCHdArchive> Archive;
        uint32_t First = 0;
        uint32_t End = 0;
        uint64_t Start = 0;
        uint64_t Stop = 0;
        uint64_t Kept = 0;
    };

    /// <summary>
    /// Port-only (TakeHoldRun, QueueHold): the first of <paramref name="file"/>'s pieces from <paramref name="from"/> on
    /// that the hold keeps (MCFastFile::HoldPiece::Kept); its piece count when none.
    /// </summary>
    uint32_t NextHeldPiece(const MCFastFile& file, uint32_t from)
    {
        const uint32_t count = file.HoldPieceCount();

        while (from < count && !file.HoldPieceAt(from).Kept)
        {
            ++from;
        }

        return from;
    }

    /// <summary>
    /// Port-only (TakeHoldRun): NextHeldPiece's, past those held already (a reader's read kept, KeepRead; read before
    /// the hold stopped, ReadOnWithRoom).
    /// </summary>
    uint32_t NextMissingPiece(const MCFastFile& file, uint32_t from)
    {
        const uint32_t count = file.HoldPieceCount();

        while (true)
        {
            const uint32_t next = NextHeldPiece(file, from);
            from = next < count ? file.HeldPiecesEnd(next) : count;

            if (from == next)
            {
                return next;
            }
        }
    }

    /// <summary>
    /// Port-only (MCHdArt::Manifest, MCHdArt::FillGpu): the bytes <paramref name="file"/>'s pieces the hold keeps take
    /// unpacked: its frames' pictures as the GPU takes them (BC7 colours and indices).
    /// </summary>
    uint64_t UnpackedKept(const MCFastFile& file)
    {
        uint64_t bytes = 0;

        for (uint32_t piece = 0; piece < file.HoldPieceCount(); ++piece)
        {
            const MCFastFile::HoldPiece facts = file.HoldPieceAt(piece);
            bytes += facts.Kept ? facts.Unpacked : 0;
        }

        return bytes;
    }

    /// <summary>Port-only (MCHdArt::StartHold): the stored bytes of the pieces the hold keeps from first to end.</summary>
    uint64_t KeptBytes(const MCFastFile& file, uint32_t first, uint32_t end)
    {
        uint64_t bytes = 0;

        for (uint32_t piece = first; piece < end; ++piece)
        {
            const MCFastFile::HoldPiece facts = file.HoldPieceAt(piece);
            bytes += facts.Kept ? facts.Stored : 0;
        }

        return bytes;
    }

    /// <summary>
    /// Port-only (TakeHoldRun, SPEC-memory.md's ground): takes the hold's next run of the first archive's pieces named
    /// (HoldItem::Pieces), from its next one on: those lying no further than MCHdArt::ReaderRunGap past the bytes
    /// before, while they lie in <paramref name="most"/> bytes (a larger one alone), and what lies between them, those
    /// held already passed by; the archive leaves the queue with its last one. None when all left are held. Call with
    /// ReadAhead::Lock held, the first archive's pieces named.
    /// </summary>
    std::optional<HoldSpan> TakeNamedRun(HoldQueue& holding, uint64_t most)
    {
        const HoldItem& item = holding.Archives.front();
        const MCFastFile& file = *item.Archive->File;
        size_t at = holding.NextStream;

        while (at < item.Pieces.size() && file.HeldPiecesEnd(item.Pieces[at]) != item.Pieces[at])
        {
            ++at;
        }

        if (at == item.Pieces.size())
        {
            holding.Archives.pop_front();
            holding.NextStream = 0;
            return std::nullopt;
        }

        const MCFastFile::HoldPiece head = file.HoldPieceAt(item.Pieces[at]);
        HoldSpan span{item.Archive, item.Pieces[at], item.Pieces[at] + 1, head.At, head.At + head.Stored, head.Stored};

        for (++at; at < item.Pieces.size(); ++at)
        {
            const MCFastFile::HoldPiece next = file.HoldPieceAt(item.Pieces[at]);
            const uint64_t nextEnd = next.At + next.Stored;

            if (next.At > span.Stop + MCHdArt::ReaderRunGap || std::max(span.Stop, nextEnd) - span.Start > most)
            {
                break;
            }

            span.End = item.Pieces[at] + 1;
            span.Stop = std::max(span.Stop, nextEnd);
            span.Kept += next.Stored;
        }

        holding.NextStream = static_cast<uint32_t>(at);

        if (at == item.Pieces.size())
        {
            holding.Archives.pop_front();
            holding.NextStream = 0;
        }

        return span;
    }

    /// <summary>
    /// Port-only (HoldRun): takes the hold's next run: the first archive's pieces it keeps from its next one on, in the
    /// order they lie, none further than MCHdArt::ReaderRunGap past the bytes before, while they lie in
    /// MCHdArt::HoldRunBytes, or MCHdArt::BriefingRunBytes behind a briefing (a larger one alone; a version 1 entry stored
    /// once for two names within the run); an archive leaves the queue with its last one. None when none is left. Call
    /// with ReadAhead::Lock held: an archive's table never changes once read.
    /// </summary>
    std::optional<HoldSpan> TakeHoldRun(HoldQueue& holding)
    {
        // Port-only (SPEC-memory.md's "From the briefing"): behind a briefing's screens, and in play for what was given
        // back (ReadOnWithRoom), shorter runs.
        const bool behind = holding.Briefing || (holding.InPlay && !holding.Loading);
        const uint64_t most = behind ? MCHdArt::BriefingRunBytes : MCHdArt::HoldRunBytes;

        while (!holding.Archives.empty())
        {
            // Port-only (SPEC-memory.md's ground): an archive's pieces named (HoldItem::Pieces), read as its own are.
            if (!holding.Archives.front().Pieces.empty())
            {
                if (std::optional<HoldSpan> named = TakeNamedRun(holding, most); named.has_value())
                {
                    return named;
                }

                continue;
            }

            const std::shared_ptr<MCHdArchive> archive = holding.Archives.front().Archive;
            const MCFastFile& file = *archive->File;
            const uint32_t count = file.HoldPieceCount();
            const uint32_t first = NextMissingPiece(file, holding.NextStream);
            uint32_t last = first + 1;
            uint64_t start = 0;
            uint64_t end = 0;

            if (first < count)
            {
                const MCFastFile::HoldPiece head = file.HoldPieceAt(first);
                start = head.At;
                end = head.At + head.Stored;

                for (; last < count; ++last)
                {
                    const MCFastFile::HoldPiece next = file.HoldPieceAt(last);
                    const uint64_t nextEnd = next.At + next.Stored;

                    // In the order they lie, so none starts before the run.
                    if (!next.Kept || next.At > end + MCHdArt::ReaderRunGap || std::max(end, nextEnd) - start > most ||
                        file.HeldPiecesEnd(last) != last)
                    {
                        break;
                    }

                    end = std::max(end, nextEnd);
                }
            }

            // The archive leaves the queue with its last piece to keep, not at a later take, so the queue empties as
            // the hold's last run is read (NoteHeld then) whatever pieces it doesn't keep lie after.
            holding.NextStream = first < count ? NextMissingPiece(file, last) : count;

            if (holding.NextStream == count)
            {
                holding.Archives.pop_front();
                holding.NextStream = 0;
            }

            if (first < count)
            {
                return HoldSpan{archive, first, last, start, end, KeptBytes(file, first, last)};
            }
        }

        return std::nullopt;
    }
}

namespace MCHdArtParts
{
    /// <summary>Port-only (QueueHold): whether the hold keeps any of <paramref name="archive"/> (MCHdArchive::HoldBytes).</summary>
    bool HoldsArchive(const MCHdArchive& archive)
    {
        return archive.HoldBytes > 0;
    }
}

namespace
{
    /// <summary>
    /// Port-only (SPEC-memory.md's plan): the colours the frames kept may always hold past their records: those read
    /// ahead for the next few draws. It binds only when the room leaves the colours nothing (8 GB in a big fight), and
    /// is where more stopped mattering there: the canyon's battle at 8 GB unpacked 88 ms of frames on the game's thread
    /// at 64 MB, 61 ms at 256 and 59 ms at 512, while the hold gave way and the readers' disk reads doubled each step.
    /// </summary>
    constexpr uint64_t ColourFloorBytes = uint64_t{256} << 20;

    /// <summary>
    /// Port-only (SPEC-memory.md's "When the system says memory is short"): ColourFloorBytes while memory is scarce
    /// (MCMemoryRoom::MCArtRoom::Scarce): colours are unpacked again from the hold in a fraction of a millisecond, and
    /// what the hold gives back for them is read from the disk again.
    /// </summary>
    constexpr uint64_t ScarceColourFloorBytes = uint64_t{64} << 20;

    /// <summary>A ledger holder's bytes as allocated (and retired, not yet freed).</summary>
    uint64_t AllocatedOf(MCMemoryLedger::MCHolder holder)
    {
        const MCMemoryLedger::MCFigures figures = MCMemoryLedger::Of(holder);
        return static_cast<uint64_t>(std::max<int64_t>(figures.Allocated + figures.Retired, 0));
    }

    /// <summary>
    /// Port-only (MCHdArt::HoldRoom): the most bytes the hold may keep, by the readers' <paramref name="settings"/>: none
    /// (no limit) when <c>-hdhold on</c> forces it, else its share with the whole working set kept for the pictures.
    /// </summary>
    std::optional<uint64_t> HoldRoomOf(const MCHdArt::ReaderSettings& settings)
    {
        if (settings.Hold.value_or(false))
        {
            return std::nullopt;
        }

        const ArtParts parts = ArtPartsNow();
        return HoldShareOf(parts, parts.WorkingSet);
    }

    /// <summary>
    /// Port-only (KeepRead, GiveBackHold): the hold has let go of <paramref name="freed"/> bytes (MCFastFile::GiveBackHeld):
    /// it stops, to read them again once there's room (ReadOnWithRoom), the bar's share without them (FillShareOf). Call
    /// with ReadAhead::Lock held.
    /// </summary>
    void HasLetGo(HoldQueue& holding, size_t freed)
    {
        holding.ReadBytes = Less(holding.ReadBytes, freed);
        holding.Full = true;
        holding.Missing = true;
    }

    /// <summary>
    /// Port-only (ReadOnWithRoom, BeginHolding): the hold is to read all it was handed and doesn't hold: its archives
    /// queued again as they were, those pieces held passed by as they're read (TakeHoldRun). Call with ReadAhead::Lock
    /// held.
    /// </summary>
    void QueueMissing(HoldQueue& holding)
    {
        holding.Archives.clear();
        holding.NextStream = 0;
        holding.Missing = false;

        for (const std::shared_ptr<MCHdArchive>& archive : holding.Taken)
        {
            if (holding.Queued.contains(archive))
            {
                holding.Archives.push_back(HoldItem{archive, {}});
            }

            if (const auto named = holding.PiecesQueued.find(archive);
                named != holding.PiecesQueued.end() && !named->second.empty())
            {
                HoldItem item{archive, {named->second.begin(), named->second.end()}};
                std::ranges::sort(item.Pieces);
                holding.Archives.push_back(std::move(item));
            }
        }
    }

    /// <summary>
    /// Port-only (HoldRun): the hold has met its room (<paramref name="room"/> bytes): it reads no more until there's room
    /// again (ReadOnWithRoom), what it holds kept, and says so in the frame log. Call with ReadAhead::Lock held.
    /// </summary>
    void FillHold(HoldQueue& holding, uint64_t room)
    {
        holding.Full = true;

        if (MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD hold: full at {:.1f} MB, its room {:.1f} MB; the rest read as drawn",
                                         static_cast<double>(MCFastFile::HeldBytes()) / BytesPerMb,
                                         static_cast<double>(room) / BytesPerMb));
        }
    }

    /// <summary>
    /// Port-only (MCHdArt::StartHold): notes in the frame log what the hold keeps once it has read all it was handed:
    /// its bytes, its archives and the time since it began. Call with ReadAhead::Lock held.
    /// </summary>
    void NoteHeld(const HoldQueue& holding)
    {
        if (!MCFrameLog::Enabled())
        {
            return;
        }

        MCFrameLog::Note(
            std::format("HD hold: {:.1f} MB held of {} archives, {:.2f} s after it began",
                        static_cast<double>(MCFastFile::HeldBytes()) / BytesPerMb, holding.Queued.size(),
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - holding.Began).count()));
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (MCHdArt::LoadFillShare): what the hold has read of the bytes it was handed (HoldRun counts a run's
    /// pieces read or not, so it reaches them): none while a load has handed it nothing yet, all while it waits for
    /// room or once it was let go of, or outside a load when it was handed none. Call with ReadAhead::Lock held.
    /// </summary>
    double FillShareOf(const HoldQueue& holding)
    {
        if (holding.Full || !holding.On)
        {
            return 1.0;
        }

        if (holding.QueuedBytes == 0)
        {
            return holding.Loading ? 0.0 : 1.0;
        }

        return std::min(1.0, static_cast<double>(holding.ReadBytes) / static_cast<double>(holding.QueuedBytes));
    }

    ArtParts ArtPartsNow()
    {
        using MCMemoryLedger::MCHolder;
        ArtParts parts{.Room = MCMemoryRoom::ArtRoom(), .Held = MCFastFile::HeldBytes()};
        parts.Kept = AllocatedOf(MCHolder::HdKeptStreams);
        parts.Rest = parts.Kept + AllocatedOf(MCHolder::HdReadAhead) + AllocatedOf(MCHolder::HdFramesLetGo);
        parts.Floor = AllocatedOf(MCHolder::HdFrames) + (parts.Room.Scarce ? ScarceColourFloorBytes : ColourFloorBytes);
        parts.WorkingSet = parts.Room.Scarce ? MCMemoryRoom::ScarceWorkingSetBytes : MCMemoryRoom::WorkingSetBytes;
        parts.Pictures = parts.Room.Shared ? AllocatedOf(MCHolder::GpuHdPictures) : 0;
        return parts;
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "Filled in this order"): the hold's share of the room: what the rest and the floor
    /// leave, less the pictures' working set (ArtParts::WorkingSet) on shared memory, of which
    /// <paramref name="pictures"/> is counted (the hold reads into all of it, and gives back for what's drawn).
    /// </summary>
    uint64_t HoldShareOf(const ArtParts& parts, uint64_t pictures)
    {
        const uint64_t workingSet = parts.Room.Shared ? std::min(pictures, parts.WorkingSet) : 0;
        return Less(parts.Room.Bytes, parts.Rest + parts.Floor + workingSet);
    }
}

namespace
{
    void QueueHoldPieces(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive, std::span<const uint64_t> keys);

    /// <summary>
    /// Port-only (SPEC-memory.md's ground, HoldGround): has the hold read the pieces of <paramref name="archive"/> that
    /// hold the frames <paramref name="keys"/> names (a hashed folder's, MCHdArt::TerrainTileKey's), those it hasn't
    /// queued already while it holds, while it holds; a name the archive lacks is passed by. Call with ReadAhead::Lock
    /// held: an archive's table never changes once read.
    /// </summary>
    void QueueHoldPieces(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive, std::span<const uint64_t> keys)
    {
        HoldQueue& holding = ahead.Holding;
        const MCFastFile& file = *archive->File;
        const auto [at, fresh] = holding.PiecesQueued.try_emplace(archive);
        std::unordered_set<uint32_t>& queued = at->second;
        HoldItem item{archive, {}};

        if (fresh)
        {
            holding.Taken.push_back(archive);
        }

        for (const uint64_t key : keys)
        {
            const std::optional<int32_t> index = file.Find(HashName(key) + std::string(HdfExtension));
            const std::optional<uint32_t> piece = index.has_value() ? file.PieceOf(*index) : std::nullopt;

            if (piece.has_value() && queued.insert(*piece).second)
            {
                item.Pieces.push_back(*piece);
            }
        }

        if (item.Pieces.empty())
        {
            return;
        }

        // In the order they lie, so a run reads neighbours together (TakeHoldRun).
        std::ranges::sort(item.Pieces);

        for (const uint32_t piece : item.Pieces)
        {
            const MCFastFile::HoldPiece facts = file.HoldPieceAt(piece);
            holding.QueuedBytes += facts.Stored;
            holding.GroundGpuBytes += facts.Unpacked;
        }

        holding.Archives.push_back(std::move(item));
        StartReaders(ahead);
        ahead.Changed.notify_all();
    }

    /// <summary>
    /// Port-only (BeginHolding, StopHolding): the hold forgets what it was to read and what it was handed: its archives
    /// to read, those queued, the ground asked for, and the bytes counted for the bar. Call with ReadAhead::Lock held.
    /// </summary>
    void ForgetHoldQueue(HoldQueue& holding)
    {
        holding.Archives.clear();
        holding.Queued.clear();
        holding.PiecesQueued.clear();
        holding.Taken.clear();
        holding.GroundAsked.clear();
        holding.GroundGpuBytes = 0;
        holding.NextStream = 0;
        holding.Missing = false;
        holding.QueuedBytes = 0;
        holding.ReadBytes = 0;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (MCHdArt::StartHold): reads the hold's next run (TakeHoldRun) through a handle of a reader's own, in one
    /// read, without ReadAhead::Lock (<paramref name="lock"/>), and keeps each of its streams' stored bytes
    /// (MCFastFile::HoldStream), none unpacked, unless the hold was let go of or the pack set meanwhile. A read that fails
    /// is logged and its streams left to be read as they're drawn.
    /// </summary>
    void HoldRun(ReadAhead& ahead, std::unique_lock<std::mutex>& lock)
    {
        HoldQueue& holding = ahead.Holding;
        const std::optional<HoldSpan> run = TakeHoldRun(holding);

        if (!run.has_value())
        {
            return;
        }

        // Port-only (SPEC-memory.md's fill, as much as fits): a run past the room stops the hold's reads until there's
        // room again (ReadOnWithRoom).
        const uint64_t runBytes = run->Stop - run->Start;

        if (const std::optional<uint64_t> room = HoldRoomOf(ahead.Settings);
            room.has_value() && MCFastFile::HeldBytes() + holding.InFlightBytes + runBytes > *room)
        {
            FillHold(holding, *room);
            holding.Missing = true;
            return;
        }

        holding.InFlightBytes += runBytes;
        // The run belongs to the generations it was taken in: after a let-go or a pack set, none kept.
        const uint64_t generation = ahead.Generation;
        const uint64_t holdGeneration = holding.Generation;
        WaitWhileRunsHeld(ahead, lock);
        std::optional<ReaderHandle> handle = BorrowHandle(ahead, lock, run->Archive);
        // Borrowing may have let go of the lock: the hold may have been let go of, or the pack set, meanwhile.
        const bool current =
            handle.has_value() && ahead.Generation == generation && holding.Generation == holdGeneration;
        lock.unlock();
        const MCFastFile& file = *run->Archive->File;
        const uint64_t start = run->Start;
        const uint64_t end = run->Stop;
        const int64_t begun = TraceTime();
        std::vector<uint8_t> bytes;
        bool readWhole = false;

        if (current)
        {
            bytes.resize(end - start);
            readWhole = handle->File.ReadAt(static_cast<uint32_t>(start), bytes) == bytes.size();
        }

        const int64_t readBy = TraceTime();

        if (current && !readWhole)
        {
            SDL_Log("HD art: the hold's read of %s, %llu bytes at %llu, came short; its streams are read as drawn",
                    MCFileSystem::ToUtf8(run->Archive->Path).c_str(), static_cast<unsigned long long>(end - start),
                    static_cast<unsigned long long>(start));
        }

        lock.lock();
        holding.InFlightBytes -= runBytes;

        // The bar's share (MCHdArt::LoadFillShare) counts the run's pieces as read, held or not, so it ends.
        if (holding.Generation == holdGeneration)
        {
            holding.ReadBytes += run->Kept;
        }

        if (readWhole && ahead.Generation == generation && holding.On && holding.Generation == holdGeneration)
        {
            // Kept under the lock, so a let-go (StopHolding, then MCFastFile::LetGoHeld) can't miss them.
            file.HoldPieces(run->First, run->End, start, std::move(bytes));
            ++holding.Reads;
            TraceHold(run->Archive, begun, readBy, start, end - start, run->End - run->First);

            if (holding.Archives.empty())
            {
                NoteHeld(holding);
            }
        }

        // Kept only for the hold's next run of the same archive: the hold reads every archive once, so its handles kept
        // among the idle would close the readers' (GiveBack's least recently given back), which they read again.
        const bool again = !holding.Archives.empty() && holding.Archives.front().Archive == run->Archive;
        GiveBack(ahead, lock, std::move(handle), readWhole && again, generation);
    }

    /// <summary>
    /// Port-only (MCHdArt::StartHold): has the hold read <paramref name="archive"/>, while it holds, once, if it keeps
    /// any of it (HoldsArchive), and the ground's frames asked for of it by name (HoldGround). Call with ReadAhead::Lock
    /// held.
    /// </summary>
    void QueueHold(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive)
    {
        HoldQueue& holding = ahead.Holding;

        if (!holding.On || archive == nullptr)
        {
            return;
        }

        if (holding.Handed.insert(archive).second)
        {
            holding.HandedGpuBytes += UnpackedKept(*archive->File);
        }

        // Port-only (SPEC-memory.md's ground): the ground's frames asked for by name while it opened (HoldGround).
        if (auto asked = holding.GroundAsked.extract(KeyOfPath(archive->Path)); !asked.empty())
        {
            QueueHoldPieces(ahead, archive, asked.mapped());
        }

        if (!HoldsArchive(*archive) || !holding.Queued.insert(archive).second)
        {
            return;
        }

        // Port-only (SPEC-memory.md's fill): its bytes counted to read, for the loading bar (MCHdArt::LoadFillShare).
        holding.QueuedBytes += archive->HoldBytes;
        holding.Archives.push_back(HoldItem{archive, {}});
        holding.Taken.push_back(archive);
        StopGpuRoomWaits(ahead);
        StartReaders(ahead);
        ahead.Changed.notify_all();
    }

    /// <summary>
    /// Port-only (MCHdArt::StartHold, MCHdArt::StartLoadFill): the hold begins a mission's when it's off. One on holds
    /// what it holds and takes what's handed next, reading on what it had left or gave back if it had stopped for room
    /// (Full). Call with ReadAhead::Lock held.
    /// </summary>
    void BeginHolding(HoldQueue& holding)
    {
        const bool stopped = std::exchange(holding.Full, false);
        holding.InPlay = false;

        if (holding.On)
        {
            if (stopped)
            {
                QueueMissing(holding);
            }

            return;
        }

        holding.On = true;
        ForgetHoldQueue(holding);
        holding.Began = std::chrono::steady_clock::now();
    }

    /// <summary>
    /// Port-only (MCHdArt::StartLoadFill): the hold lets go of the archives that only mechs taken off need
    /// (TakenOffArchives: a mech tried and taken off, the last play's), those read and those still to read, as if they'd
    /// never been handed it: the mechs that play are known as the load begins, and theirs are handed it last. A run of
    /// one being read meanwhile stays held. The game's thread's; call with ReadAhead::Lock held.
    /// </summary>
    void LetGoTakenOff(State& state)
    {
        HoldQueue& holding = state.Ahead.Holding;
        const std::unordered_set<std::shared_ptr<MCHdArchive>> archives = TakenOffArchives(state);
        uint64_t freed = 0;

        for (const std::shared_ptr<MCHdArchive>& archive : archives)
        {
            const MCFastFile& file = *archive->File;
            holding.Handed.erase(archive);
            holding.HandedGpuBytes = Less(holding.HandedGpuBytes, UnpackedKept(file));

            if (holding.Queued.erase(archive) > 0)
            {
                // The bar's share (FillShareOf) counts neither its bytes nor what was read of them.
                const bool first = !holding.Archives.empty() && holding.Archives.front().Archive == archive;
                holding.QueuedBytes = Less(holding.QueuedBytes, archive->HoldBytes);
                holding.ReadBytes =
                    Less(holding.ReadBytes, std::min<uint64_t>(archive->HoldBytes, file.OwnHeldBytes()));
                std::erase(holding.Taken, archive);
                holding.NextStream = first ? 0 : holding.NextStream;
                std::erase_if(holding.Archives, [&archive](const HoldItem& item) { return item.Archive == archive; });
            }

            freed += file.LetGoOwnHeld();
        }

        // None of them is handed the hold now (TakenOffBytes): as many handed it after them would look like no change.
        state.PlacedCounted = state.PlacedGeneration;
        state.PlacedHanded = holding.Handed.size();
        state.TakenOffGpuBytes = 0;

        if (freed > 0 && MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD hold: let go of {:.1f} MB of mechs that don't play",
                                         static_cast<double>(freed) / BytesPerMb));
        }
    }

    /// <summary>
    /// Port-only (MCHdArt::LetGoHold): the hold holds no more until it's started again, its archives to read forgotten and
    /// a run being read keeping nothing; the caller lets go of what it keeps (MCFastFile::LetGoHeld) once none can be
    /// added. Call with ReadAhead::Lock held.
    /// </summary>
    void StopHolding(ReadAhead& ahead)
    {
        HoldQueue& holding = ahead.Holding;
        holding.On = false;
        ForgetHoldQueue(holding);
        holding.Handed.clear();
        holding.HandedGpuBytes = 0;
        holding.Loading = false;
        holding.Full = false;
        holding.InPlay = false;
        holding.Mission.clear();
        holding.Briefing = false;
        ++holding.Generation;
        ahead.Changed.notify_all();
    }
}

bool MCHdArt::HoldWanted()
{
    return !SoftwareDraws() && GetReaderSettings().Hold.value_or(true);
}

std::optional<uint64_t> MCHdArt::HoldRoom()
{
    return HoldRoomOf(GetReaderSettings());
}

void MCHdArt::StartHold()
{
    if (!Active() || !HoldWanted())
    {
        return;
    }

    State& state = TheState();
    std::vector<std::shared_ptr<MCHdArchive>> open;

    for (const auto& [folder, archive] : state.Archives)
    {
        if (archive != nullptr)
        {
            open.push_back(archive);
        }
    }

    ReadAhead& ahead = state.Ahead;
    std::scoped_lock lock(ahead.Lock);

    // Those the readers opened for the mission's types and the game's thread hasn't taken yet too: this hold's, not a
    // mission's let go of since (a briefing left before its opens were taken).
    for (const auto& [folder, opened] : ahead.Opened)
    {
        if (opened.HoldGeneration == ahead.Holding.Generation && opened.Archive.has_value() &&
            *opened.Archive != nullptr)
        {
            open.push_back(*opened.Archive);
        }
    }

    // In the pack's order, so a trace's reads are the same run to run.
    std::ranges::sort(open, [](const auto& a, const auto& b) { return a->Path < b->Path; });
    BeginHolding(ahead.Holding);

    for (const std::shared_ptr<MCHdArchive>& archive : open)
    {
        QueueHold(ahead, archive);
    }
}

void MCHdArt::LetGoHold()
{
    LetGoKeptForMission();
    State& state = TheState();
    ReadAhead& ahead = state.Ahead;

    // Port-only (MCHdArt::FillGpu): the mission's fill on the GPU ends with it, the briefing's too.
    state.GpuFillOn = false;
    state.GpuFits = false;
    state.GpuGround = GroundState::InRoom;
    state.BriefingFill = false;
    state.BriefingFillFolders.clear();
    state.BriefingFillKeys.clear();
    state.BriefingFillAsked = 0;
    state.GpuOrder.clear();
    state.GpuOrderAsked = 0;
    state.LoadFoldersAsked = 0;
    state.GpuAsked.clear();
    state.DrawnStaged.clear();

    {
        std::scoped_lock lock(ahead.Lock);
        DropGpuReads(ahead);
    }

    // The manifest goes with the hold (MCHdArt::Manifest), the mechs placed with it.
    state.ManifestPlayers.clear();
    state.ManifestPlayerKeys.clear();
    state.ManifestFolders.clear();
    state.PlacedFolders.clear();
    ++state.PlacedGeneration;
    state.ManifestFinal = false;
    ++state.ManifestGeneration;
    // Port-only (the opening): it goes with the hold too.
    ClearOpening(state);

    {
        std::scoped_lock lock(ahead.Lock);

        if (!ahead.Holding.On && ahead.Holding.Queued.empty() && MCFastFile::HeldBytes() == 0)
        {
            return;
        }

        StopHolding(ahead);
    }

    // Let go of without the lock (a couple of GB at most): nothing is held once the hold stopped under it.
    const size_t held = MCFastFile::HeldBytes();
    MCFastFile::LetGoHeld();

    if (held > 0 && MCFrameLog::Enabled())
    {
        MCFrameLog::Note(std::format("HD hold: let go of {:.1f} MB", static_cast<double>(held) / BytesPerMb));
    }
}

size_t MCHdArt::HeldBytes()
{
    return MCFastFile::HeldBytes();
}

void MCHdArt::SetBriefingHold(bool on)
{
    TheState().BriefingHoldOff = !on;
}

bool MCHdArt::BriefingHoldWanted()
{
    return HoldWanted() && !TheState().BriefingHoldOff;
}

void MCHdArt::SetBriefingFill(bool on)
{
    TheState().BriefingFillOff = !on;
}

bool MCHdArt::BriefingFillWanted()
{
    return BriefingHoldWanted() && !TheState().BriefingFillOff;
}

bool MCHdArt::BriefingFilling()
{
    const State& state = TheState();
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    // Port-only (the opening): the fill's whether the mission fits or only its opening goes up.
    return state.BriefingFill && state.GpuFillOn && !ahead.Holding.Loading;
}

namespace
{
    /// <summary>
    /// Port-only (SPEC-memory.md's ground): the ground's frame a list's line names (a hold list's
    /// <c>terrain/&lt;hash&gt;</c> or <c>overlays/&lt;hash&gt;</c>: NoteLoadGround), its archive's folder and its key;
    /// none for any other folder.
    /// </summary>
    std::optional<std::pair<std::string_view, uint64_t>> GroundNameOf(const std::filesystem::path& folder)
    {
        constexpr size_t GroundNameParts = 2;
        const std::vector<std::filesystem::path> parts(folder.begin(), folder.end());

        if (parts.size() != GroundNameParts)
        {
            return std::nullopt;
        }

        const std::string kind = parts[0].generic_string();
        const std::optional<uint64_t> key = HashOfName(parts[1].generic_string());

        if ((kind != MCHdArt::TerrainFolder && kind != MCHdArt::OverlayFolder) || !key.has_value())
        {
            return std::nullopt;
        }

        return std::pair{kind == MCHdArt::TerrainFolder ? MCHdArt::TerrainFolder : MCHdArt::OverlayFolder, *key};
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's ground): has the hold read the ground's frames <paramref name="names"/> (keys by the
    /// folder of their archive: terrain.hda's, relief.hda's, overlays.hda's), the pieces of those archives that hold
    /// them and no others: at once for an archive open already, else as the readers open it (QueueHold).
    /// </summary>
    void HoldGround(const std::map<std::string_view, std::vector<uint64_t>>& names)
    {
        const std::filesystem::path pack = MCHdArt::PackFolder();
        State& state = TheState();
        std::vector<std::filesystem::path> toOpen;

        {
            ReadAhead& ahead = state.Ahead;
            std::scoped_lock lock(ahead.Lock);

            for (const auto& [folder, keys] : names)
            {
                const std::filesystem::path at = pack / folder;

                if (const auto known = state.Archives.find(KeyOfPath(at)); known != state.Archives.end())
                {
                    if (known->second != nullptr)
                    {
                        QueueHoldPieces(ahead, known->second, keys);
                    }

                    continue;
                }

                std::vector<uint64_t>& asked =
                    ahead.Holding.GroundAsked[KeyOfPath(std::filesystem::path(at).concat(ArchiveExtension))];
                asked.insert(asked.end(), keys.begin(), keys.end());
                toOpen.emplace_back(folder);
            }
        }

        MCHdArt::OpenArchivesAhead(toOpen);
    }
}

void MCHdArt::StartBriefingHold(std::string_view mission, std::span<const std::filesystem::path> folders, bool relief)
{
    if (!Active() || !BriefingHoldWanted() || mission.empty())
    {
        return;
    }

    // Another mission's (a save loaded at a briefing, the match changed) let go of first, as its load would.
    if (!HoldsFor(mission))
    {
        LetGoHold();
    }

    // Port-only (SPEC-memory.md's "The GPU from the briefing"): the fill on the GPU from here, not under a load (its own
    // fill runs then).
    State& state = TheState();
    const bool fillWanted = BriefingFillWanted();
    bool fill = false;

    {
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        HoldQueue& holding = ahead.Holding;
        BeginHolding(holding);
        holding.Mission = mission;
        holding.Briefing = !holding.Loading;
        fill = holding.Briefing && fillWanted;

        if (fill && !state.BriefingFill)
        {
            state.GpuReadsAtLoad = ahead.GpuReads;
        }
    }

    // The manifest's mission part (MCHdArt::Manifest): the players' kept for the same mission, gone with another's.
    ++state.ManifestGeneration;
    state.ManifestFolders.clear();

    for (const std::filesystem::path& folder : folders)
    {
        state.ManifestFolders.push_back(folder.generic_string());
    }

    // Port-only (SPEC-memory.md's "The GPU from the briefing": the opening): its list's, kept while the mission's held.
    if (!MCIEquals(state.OpeningMission, mission))
    {
        SetMissionOpening(state, mission, OpeningOf(mission), folders);
    }

    // Port-only (SPEC-memory.md's ground): the ground's frames by name, only their pieces of the ground's archives, and
    // with relief maps each tile's beside it; the other folders' archives whole.
    std::map<std::string_view, std::vector<uint64_t>> ground;
    std::vector<std::filesystem::path> archives;

    for (const std::filesystem::path& folder : folders)
    {
        if (const auto name = GroundNameOf(folder); name.has_value())
        {
            ground[name->first].push_back(name->second);

            if (relief && name->first == TerrainFolder)
            {
                ground[ReliefFolder].push_back(name->second);
            }
        }
        else
        {
            archives.push_back(folder);
        }
    }

    // Port-only (SPEC-memory.md's "The GPU from the briefing"): the mission goes up at play's pace (one reader, the
    // renderer's share of each frame) while it fits, its archives once held, its ground counted ahead until the load puts
    // it up; each mech's after it as placed (MCHdArt::HoldMechAhead).
    if (fill)
    {
        if (!state.BriefingFill)
        {
            state.GpuUpAtLoad = state.GpuUp;
            state.GpuPagesMeasured = false;
        }

        NoteBriefingFillFolders(state, archives);
        state.BriefingFill = true;
        state.GpuFillOn = true;
        state.GpuMissionKnown = true;
        state.GpuGround = GroundState::Waiting;
    }

    // Their archives held as the readers open them (QueueHold), or at once when open already: the opening's first.
    OpenArchivesAhead(OpeningFolders(state));
    OpenArchivesAhead(archives);
    HoldGround(ground);
}

bool MCHdArt::HoldsFor(std::string_view mission)
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    const HoldQueue& holding = ahead.Holding;
    return holding.On && !holding.Mission.empty() && MCIEquals(holding.Mission, mission);
}

std::vector<std::filesystem::path> MCHdArt::LoadFolders()
{
    return TheState().LoadFolders;
}

namespace
{
    /// <summary>
    /// Port-only (sprite/MCHoldLists.h, SPEC-memory.md's ground by name): adds to <paramref name="folders"/> the ground's
    /// frames <paramref name="listed"/>'s load asked for, as a learned list names them (<c>terrain/&lt;hash&gt;</c>,
    /// <c>overlays/&lt;hash&gt;</c>: NoteLoadGround), from the slots of its tile set the table marks; none when the set
    /// isn't among those in use (MCGroundNamesInUse), whose ground the load reads.
    /// </summary>
    void HoldListGround(const MCHoldLists::Mission& listed, std::vector<std::filesystem::path>& folders)
    {
        const std::span<const MCKnownGroundNames> sets = MCGroundNamesInUse();
        const auto set = std::ranges::find(sets, listed.GroundSet, &MCKnownGroundNames::FilesHash);

        if (listed.GroundSet == 0 || set == sets.end())
        {
            return;
        }

        constexpr int32_t BitsAWord = 64;
        const auto add = [&](std::span<const uint64_t> marked, std::string_view folder,
                             std::optional<MCGroundName> MCGroundSlotNames::* name)
        {
            for (int32_t slot = 0; slot < set->Slots && slot / BitsAWord < std::ssize(marked); ++slot)
            {
                if (((marked[static_cast<size_t>(slot / BitsAWord)] >> (slot % BitsAWord)) & 1) == 0)
                {
                    continue;
                }

                if (const std::optional<MCGroundName> named = set->At(slot).*name; named.has_value())
                {
                    folders.push_back(std::filesystem::path(folder) / HashName(named->Key));
                }
            }
        };

        add(listed.Tiles, MCHdArt::TerrainFolder, &MCGroundSlotNames::Tile);
        add(listed.Overlays, MCHdArt::OverlayFolder, &MCGroundSlotNames::Overlay);
    }

    /// <summary>Port-only (sprite/MCHoldLists.h): the pack's folders a list of the program's names.</summary>
    std::vector<std::filesystem::path> HoldListFolders(std::span<const uint16_t> indices)
    {
        std::vector<std::filesystem::path> folders;
        folders.reserve(indices.size());

        for (const uint16_t index : indices)
        {
            folders.push_back(MCFileSystem::FromUtf8(MCHoldLists::Folders[index]));
        }

        return folders;
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "The mission's manifest"): the user folder's folder of the hold lists the missions'
    /// loads learned (MCHdArt::KeepHoldList), a file each, named by the mission in lower case.
    /// </summary>
    constexpr std::string_view LearnedListsFolder = "hold-lists";
    constexpr std::string_view LearnedListSuffix = ".txt";
    /// <summary>The pieces of the game folder's files the load read (MCHdArt::KeepFilePieces), beside its list.</summary>
    constexpr std::string_view LearnedPiecesSuffix = ".files.txt";

    /// <summary>
    /// <paramref name="mission"/>'s list's file name: the mission in lower case, then <paramref name="suffix"/>.
    /// </summary>
    std::filesystem::path ListName(std::string_view mission, std::string_view suffix)
    {
        std::string name(mission);
        std::ranges::transform(name, name.begin(),
                               [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        return MCFileSystem::FromUtf8(name + std::string(suffix));
    }

    std::filesystem::path LearnedListPath(std::string_view mission, std::string_view suffix = LearnedListSuffix)
    {
        // Port-only (SPEC-campaigns.md's "HD"): a fan campaign's in its writes' folder (the user folder's
        // Campaigns\<id>), as its missions may share a name with the game's own or another campaign's.
        const std::filesystem::path& campaign = MCFileSystem::CampaignWriteRoot();
        return (campaign.empty() ? MCFileSystem::UserRoot() : campaign) / LearnedListsFolder /
               ListName(mission, suffix);
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "Its read-ahead lists"): <paramref name="mission"/>'s list as the fan campaign's
    /// package ships it (its own LearnedListsFolder, recorded with HD as a player's load learns it), for a first play;
    /// none outside a fan campaign.
    /// </summary>
    std::optional<std::filesystem::path> ShippedListPath(std::string_view mission,
                                                         std::string_view suffix = LearnedListSuffix)
    {
        const std::filesystem::path& campaign = MCFileSystem::CampaignRoot();
        return campaign.empty() ? std::nullopt
                                : std::optional(campaign / LearnedListsFolder / ListName(mission, suffix));
    }

    /// <summary>
    /// Writes <paramref name="text"/> as <paramref name="mission"/>'s learned <paramref name="what"/> at
    /// <paramref name="path"/>: written whole, then put in place, so a list is never read half written.
    /// </summary>
    void KeepLearned(std::string_view mission, std::string_view what, const std::filesystem::path& path,
                     std::string_view text)
    {
        std::filesystem::path written = path;
        written += ".new";
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);

        if (error)
        {
            SDL_Log("HD art: the %s of %s not kept: its folder %s couldn't be made (%s)", std::string(what).c_str(),
                    std::string(mission).c_str(), MCFileSystem::ToUtf8(path.parent_path()).c_str(),
                    error.message().c_str());
            return;
        }

        {
            std::ofstream out(written, std::ios::binary | std::ios::trunc);
            out << text;

            if (!out.flush())
            {
                SDL_Log("HD art: the %s of %s not kept: %s couldn't be written", std::string(what).c_str(),
                        std::string(mission).c_str(), MCFileSystem::ToUtf8(written).c_str());
                return;
            }
        }

        std::filesystem::rename(written, path, error);

        if (error)
        {
            SDL_Log("HD art: the %s of %s not kept: %s couldn't replace %s (%s)", std::string(what).c_str(),
                    std::string(mission).c_str(), MCFileSystem::ToUtf8(written).c_str(),
                    MCFileSystem::ToUtf8(path).c_str(), error.message().c_str());
        }
    }

    /// <summary>
    /// The list at <paramref name="path"/> (a load's, learned or shipped), a folder a line; none when none is there.
    /// </summary>
    std::vector<std::filesystem::path> ListFolders(const std::filesystem::path& path)
    {
        std::vector<std::filesystem::path> folders;
        std::ifstream file(path, std::ios::binary);

        for (std::string line; std::getline(file, line);)
        {
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }

            // A list from another program's file (a user's edit) names only folders under the pack.
            if (const std::filesystem::path folder = MCFileSystem::FromUtf8(line);
                !line.empty() && folder.is_relative() && !line.contains(".."))
            {
                folders.push_back(folder);
            }
        }

        return folders;
    }

    /// <summary>
    /// The pieces of the game folder's files the list at <paramref name="path"/> names; none when none is there.
    /// </summary>
    std::vector<MCFilesAhead::MCFilePiece> PiecesAt(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);

        if (!file)
        {
            return {};
        }

        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        return MCFilesAhead::PiecesOfText(text);
    }
}

std::vector<std::filesystem::path> MCHdArt::BriefingFolders(std::string_view mission)
{
    // The mission's last load's list first: a mod's or another mission without a list in the program's table, or a
    // stock one a mod changed.
    if (std::vector<std::filesystem::path> learned = ListFolders(LearnedListPath(mission)); !learned.empty())
    {
        return learned;
    }

    // Port-only (SPEC-campaigns.md's "Its read-ahead lists"): the program's table is the game's own missions'; a fan
    // campaign's mission of the same name may load other files and art, so its package's list, as shipped.
    if (const std::optional<std::filesystem::path> shipped = ShippedListPath(mission); shipped.has_value())
    {
        return ListFolders(*shipped);
    }

    const auto found = std::ranges::find_if(MCHoldLists::Missions, [mission](const MCHoldLists::Mission& listed)
                                            { return MCIEquals(listed.Name, mission); });

    if (found == MCHoldLists::Missions.end())
    {
        return {};
    }

    std::vector<std::filesystem::path> folders = HoldListFolders(found->Folders);
    HoldListGround(*found, folders);
    return folders;
}

void MCHdArt::KeepHoldList(std::string_view mission, std::span<const std::string> folders)
{
    if (mission.empty() || folders.empty())
    {
        return;
    }

    std::string text;

    for (const std::string& folder : folders)
    {
        text += folder + '\n';
    }

    KeepLearned(mission, "hold list", LearnedListPath(mission), text);
}

std::vector<MCFilesAhead::MCFilePiece> MCHdArt::MissionFilePieces(std::string_view mission)
{
    // The mission's last load's first, as its list's (BriefingFolders).
    if (std::vector<MCFilesAhead::MCFilePiece> learned = PiecesAt(LearnedListPath(mission, LearnedPiecesSuffix));
        !learned.empty())
    {
        return learned;
    }

    // Port-only: as BriefingFolders, a fan campaign's mission its package's (its files are the package's over the
    // game's).
    if (const std::optional<std::filesystem::path> shipped = ShippedListPath(mission, LearnedPiecesSuffix);
        shipped.has_value())
    {
        return PiecesAt(*shipped);
    }

    const auto found = std::ranges::find_if(MCHoldLists::Missions, [mission](const MCHoldLists::Mission& listed)
                                            { return MCIEquals(listed.Name, mission); });
    std::vector<MCFilesAhead::MCFilePiece> pieces;

    if (found == MCHoldLists::Missions.end())
    {
        return pieces;
    }

    for (const MCHoldLists::Piece& piece : found->Pieces)
    {
        pieces.push_back(MCFilesAhead::MCFilePiece{
            .File = std::string(MCHoldLists::Files[piece.File]), .Offset = piece.Offset, .Bytes = piece.Bytes});
    }

    return pieces;
}

void MCHdArt::KeepFilePieces(std::string_view mission, const std::vector<MCFilesAhead::MCFilePiece>& pieces)
{
    if (!mission.empty() && !pieces.empty())
    {
        KeepLearned(mission, "files' pieces", LearnedListPath(mission, LearnedPiecesSuffix),
                    MCFilesAhead::PiecesText(pieces));
    }
}

void MCHdArt::HoldMechAhead(std::span<const std::filesystem::path> folders)
{
    if (!Active() || !HoldWanted())
    {
        return;
    }

    {
        ReadAhead& ahead = TheState().Ahead;
        std::scoped_lock lock(ahead.Lock);

        // Only while a briefing's mission is held (StartBriefingHold): a lance changed otherwise reads nothing.
        if (!ahead.Holding.On || ahead.Holding.Mission.empty())
        {
            return;
        }
    }

    // The manifest's players' part (MCHdArt::Manifest), each folder's mechs placed counted (MCHdArt::MechTakenOff).
    State& state = TheState();

    for (const std::filesystem::path& folder : folders)
    {
        std::string key = folder.generic_string();
        State::PlacedFolder& placed = state.PlacedFolders[key];
        placed.Folder = folder;
        ++placed.Mechs;

        if (state.ManifestPlayerKeys.insert(std::move(key)).second)
        {
            state.ManifestPlayers.push_back(folder);
            ++state.ManifestGeneration;
        }
    }

    ++state.PlacedGeneration;

    // Port-only (SPEC-memory.md's "The GPU from the briefing"): after the mission's, as placed.
    if (state.BriefingFill)
    {
        NoteBriefingFillFolders(state, folders);
    }

    OpenArchivesAhead(folders);
}

void MCHdArt::MechTakenOff(std::span<const std::filesystem::path> folders)
{
    State& state = TheState();

    for (const std::filesystem::path& folder : folders)
    {
        const std::string key = folder.generic_string();

        // Only a mech placed while a mission was held counts (HoldMechAhead).
        if (const auto placed = state.PlacedFolders.find(key);
            // NOLINTNEXTLINE(bugprone-inc-dec-in-conditions): counted down only when above 0
            placed != state.PlacedFolders.end() && placed->second.Mechs > 0 && --placed->second.Mechs == 0)
        {
            // Placed again, it goes up after the mission's again (NoteBriefingFillFolders).
            state.BriefingFillKeys.erase(key);
            ++state.PlacedGeneration;
        }
    }
}

void MCHdArt::TakeMechsOff()
{
    State& state = TheState();

    for (auto& [key, placed] : state.PlacedFolders)
    {
        placed.Mechs = 0;
        state.BriefingFillKeys.erase(key);
    }

    ++state.PlacedGeneration;
}

size_t MCHdArt::MechFoldersPlaced()
{
    return std::ranges::fold_left(TheState().PlacedFolders | std::views::values |
                                      std::views::transform(&State::PlacedFolder::Mechs),
                                  size_t{0}, std::plus{});
}

MCHdArt::MissionManifest MCHdArt::Manifest()
{
    State& state = TheState();
    MissionManifest manifest{.Generation = state.ManifestGeneration};
    // Each archive the hold took: whole (no pieces), or the pieces its list names.
    std::vector<std::pair<std::shared_ptr<MCHdArchive>, std::vector<uint32_t>>> taken;
    bool opening = false;

    {
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        const HoldQueue& holding = ahead.Holding;

        if (!holding.On)
        {
            return manifest;
        }

        manifest.Mission = holding.Mission;
        opening = !ahead.Opens.empty() || !ahead.Opening.empty() || !holding.GroundAsked.empty();

        for (const std::shared_ptr<MCHdArchive>& archive : holding.Taken)
        {
            std::vector<uint32_t> pieces;

            if (const auto named = holding.PiecesQueued.find(archive);
                named != holding.PiecesQueued.end() && !holding.Queued.contains(archive))
            {
                pieces.assign(named->second.begin(), named->second.end());
            }

            taken.emplace_back(archive, std::move(pieces));
        }
    }

    const std::filesystem::path pack = PackFolder();

    for (const auto& [archive, pieces] : taken)
    {
        const MCFastFile& file = *archive->File;
        // Port-only (SPEC-campaigns.md's "HD"): a fan campaign's HD's or the shared HD's archive is listed by the folder
        // it stands for in the pack, as the pack's is (AskArchiveOpens finds it again).
        std::filesystem::path folder =
            archive->Path.lexically_relative(CampaignPackOf(state, archive->Path).value_or(pack));
        folder.replace_extension();
        ManifestEntry entry{.Folder = folder};

        if (pieces.empty())
        {
            entry.Bytes = archive->HoldBytes;
            entry.GpuBytes = UnpackedKept(file);
            entry.Frames = static_cast<uint32_t>(file.GetEntries().size());
        }
        else
        {
            for (const uint32_t piece : pieces)
            {
                const MCFastFile::HoldPiece facts = file.HoldPieceAt(piece);
                entry.Bytes += facts.Stored;
                entry.GpuBytes += facts.Unpacked;
            }

            entry.Frames = static_cast<uint32_t>(pieces.size());
        }

        // The players' part: an archive that only their mechs' folders lie under.
        const std::string name = folder.generic_string();
        const auto named = [&name](std::string_view listed) { return Under(listed, name); };
        const bool players = std::ranges::any_of(state.ManifestPlayers, [&named](const std::filesystem::path& listed)
                                                 { return named(listed.generic_string()); }) &&
                             !std::ranges::any_of(state.ManifestFolders, named);
        (players ? manifest.Players : manifest.Entries).push_back(std::move(entry));
    }

    manifest.Complete = state.ManifestFinal && !opening;
    return manifest;
}

size_t MCHdArt::HeldReads()
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return ahead.Holding.Reads;
}

void MCHdArt::WaitForHold()
{
    AskIndexWaiting(TheState(), true);
    ReadAhead& ahead = TheState().Ahead;
    std::unique_lock lock(ahead.Lock);
    ahead.Changed.wait(lock, [&ahead]
                       { return !HoldPending(ahead) && ahead.InFlight[std::to_underlying(AheadKind::Hold)] == 0; });
}

void MCHdArt::DropGround()
{
    State& state = TheState();
    const std::filesystem::path pack = PackFolder();
    std::vector<uint32_t> folders;

    for (const std::string_view name : {TerrainFolder, ReliefFolder})
    {
        if (const auto found = state.FolderIndices.find(KeyOfPath(pack / name)); found != state.FolderIndices.end())
        {
            folders.push_back(found->second);
        }
    }

    for (auto& [key, cached] : state.Frames)
    {
        if (cached.Frame != nullptr && std::ranges::contains(folders, key.Folder))
        {
            Drop(state, key, cached);
        }
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (SPEC-memory.md's "When the system says memory is short"): <paramref name="stored"/>, just read from the
    /// disk as <paramref name="archive"/>'s entries <paramref name="first"/> to <paramref name="last"/> lie, kept as the
    /// hold's own runs are, if they're of the pieces it keeps: art outside the hold (what didn't fit, or was given back)
    /// is read once, then drawn from memory, in place of what the battle has used least recently. Call with
    /// ReadAhead::Lock held.
    /// </summary>
    void KeepRead(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive, int32_t first, int32_t last,
                  std::vector<uint8_t>&& stored)
    {
        HoldQueue& holding = ahead.Holding;
        const MCFastFile& file = *archive->File;
        const std::optional<uint32_t> from = file.PieceOf(first);
        const std::optional<uint32_t> to = file.PieceOf(last);

        if (!holding.On || !from.has_value() || !to.has_value())
        {
            return;
        }

        const auto named = holding.PiecesQueued.find(archive);
        const auto keeps = [&](uint32_t piece)
        {
            return file.HoldPieceAt(piece).Kept ||
                   (named != holding.PiecesQueued.end() && named->second.contains(piece));
        };

        // Not what the hold has read itself meanwhile.
        if (!keeps(*from) || !keeps(*to) || file.HeldPiecesEnd(*from) > *to)
        {
            return;
        }

        const uint64_t bytes = stored.size();

        if (const std::optional<uint64_t> room = HoldRoomOf(ahead.Settings);
            room.has_value() && MCFastFile::HeldBytes() + holding.InFlightBytes + bytes > *room)
        {
            if (bytes > *room)
            {
                return;
            }

            // A run's worth at a time, so it isn't looked for at every read.
            HasLetGo(holding, MCFastFile::GiveBackHeld(std::max<size_t>(bytes, MCHdArt::HoldRunBytes)));
        }

        if (file.HoldPieces(*from, *to + 1, static_cast<uint64_t>(file.EntryAt(first).Offset), std::move(stored), true))
        {
            holding.ReadBytes += bytes;
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's give-back): the hold lets go of up to <paramref name="bytes"/>, its runs asked for
    /// least recently first, to be read again once there's room (ReadOnWithRoom), saying so in the frame log.
    /// </summary>
    void GiveBackHold(size_t bytes)
    {
        const size_t freed = MCFastFile::GiveBackHeld(bytes);

        if (freed == 0)
        {
            return;
        }

        {
            ReadAhead& ahead = TheState().Ahead;
            std::scoped_lock lock(ahead.Lock);
            HasLetGo(ahead.Holding, freed);
        }

        if (MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD hold: gave back {:.1f} MB, {:.1f} MB held",
                                         static_cast<double>(freed) / BytesPerMb,
                                         static_cast<double>(MCFastFile::HeldBytes()) / BytesPerMb));
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's give-back): the hold, stopped for want of room (HoldQueue::Full), reads on once its room
    /// has grown by a step past what it holds, with pieces left to read: those it never got to and those it gave back.
    /// Each frame's, on the game's thread, while memory isn't low.
    /// </summary>
    void ReadOnWithRoom()
    {
        ReadAhead& ahead = TheState().Ahead;
        std::scoped_lock lock(ahead.Lock);
        HoldQueue& holding = ahead.Holding;

        if (!holding.On || !holding.Full || (holding.Archives.empty() && !holding.Missing))
        {
            return;
        }

        const uint64_t held = MCFastFile::HeldBytes();

        if (const std::optional<uint64_t> room = HoldRoomOf(ahead.Settings);
            room.has_value() && held + holding.InFlightBytes + MCMemoryRoom::LowStepBytes > *room)
        {
            return;
        }

        holding.Full = false;
        holding.InPlay = true;
        QueueMissing(holding);
        StartReaders(ahead);
        ahead.Changed.notify_all();

        if (MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD hold: room again, reading on from {:.1f} MB held",
                                         static_cast<double>(held) / BytesPerMb));
        }
    }
}
