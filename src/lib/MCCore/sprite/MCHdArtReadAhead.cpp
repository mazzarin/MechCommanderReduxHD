#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFastFile.h"
#include "lib/MCFirstUse.h"
#include "lib/MCOptionalRef.h"
#include "lib/MCZstd.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCThreadPriority.h"
#include "platform/MCUploadSlots.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Reading HD art ahead (sprite/MCHdArt.h; the workspace's SPEC-first-use.md): what the game's thread asks for, the
// readers' threads, the order they take reads in, reads joined into runs, archives opened ahead, and what a draw takes
// from them. What the two share is ReadAhead (sprite/MCHdArtParts.h), under its lock.

using namespace MCHdArtParts;

namespace
{
    /// <summary>
    /// Port-only (HD art): once one of a numbered folder's frames is drawn the first time, the reading thread reads the
    /// rest of its steps (its in-betweens, or its turn middle's), then this many frames on with theirs.
    /// </summary>
    constexpr int32_t FramesAhead = 1;
    /// <summary>
    /// The most first draws waiting for the reading thread to read after (the oldest left out past it); each hands it its
    /// own frame's follow and its neighbours' in a turn (up to four).
    /// </summary>
    constexpr size_t MaxFollows = 1024;
    /// <summary>
    /// Port-only (ExpandAsks): the frames a reader checks against what's kept, read and asked for at a time under the
    /// readers' lock, which the game's thread takes every frame.
    /// </summary>
    constexpr size_t AskChunk = 256;
    /// <summary>
    /// Port-only (MCHdArt::MCAskedPackets): the fewest frames between two asks for one packet, when its folder lost frames
    /// since (a quarter of a second at 120 Hz), so a folder losing frames every frame (a card too small for the view's
    /// pictures) isn't asked for every frame.
    /// </summary>
    constexpr uint64_t AskAgainFrames = 30;
    /// <summary>
    /// Port-only: the frame log's count of the packets asked for again for frames their folders lost
    /// (MCHdArt::MCAskedPackets).
    /// </summary>
    constexpr std::string_view FrameLogAskedAgain = "HD packets asked again";
    /// <summary>The most reads of the frames drawn next waiting (the oldest left out past it: the game has drawn on).</summary>
    constexpr size_t MaxNextReads = 4096;
    /// <summary>The readers' handles kept open for their next reads, for each reader (MCHdArt::SetReaderSettings).</summary>
    constexpr size_t IdleHandlesPerReader = 2;

    /// <summary>
    /// Port-only (MCHdArt::FillGpu): how many of the fill's reads may be in flight at once in play (a reader waits for free
    /// slots as the GPU copies, so the others are free for what's asked meanwhile); under the loading bar half the
    /// readers while the hold reads, all of them once it has read everything.
    /// </summary>
    constexpr size_t GpuReadsAtOnce = 1;
    /// <summary>Port-only: under the loading bar the fill reads with the readers' share of 1 in this many.</summary>
    constexpr size_t LoadGpuReadersDivisor = 2;
    /// <summary>
    /// Port-only (MCHdArt::FillGpu): the longest a fill reader waits for room in the slots at a time before it looks for
    /// other work again. Work queued for the readers ends its wait at once (StopGpuRoomWaits); this bounds it should a
    /// way of queueing work miss that.
    /// </summary>
    constexpr std::chrono::milliseconds FillRoomWaitMost{20};

    /// <summary>
    /// Port-only (MCHdArt::StartHold): how many of the hold's reads may be in flight at once: one, so the other readers
    /// are free for what's asked meanwhile, and a disk serves the hold one run at a time.
    /// </summary>
    constexpr size_t HoldReadsAtOnce = 1;

    /// <summary>
    /// Counts <paramref name="opened"/> more of the readers' own handles on the archives' files open (fewer: negative),
    /// making room for them among the files kept open (MaxOpenArchiveFiles). Takes State::ArchiveFiles, so never with
    /// ReadAhead::Lock held.
    /// </summary>
    void CountReaderFiles(ptrdiff_t opened)
    {
        State& state = TheState();
        std::scoped_lock lock(state.ArchiveFiles);
        state.ReaderFiles = static_cast<size_t>(static_cast<ptrdiff_t>(state.ReaderFiles) + opened);
        state.ReaderOpens += opened > 0 ? static_cast<size_t>(opened) : 0;
        TrimOpenFiles(state);
    }

    /// <summary>
    /// Closes the readers' <paramref name="handles"/>, letting go of ReadAhead::Lock (<paramref name="lock"/>)
    /// meanwhile: their count takes State::ArchiveFiles.
    /// </summary>
    void CloseHandles(std::unique_lock<std::mutex>& lock, std::list<ReaderHandle> handles)
    {
        if (handles.empty())
        {
            return;
        }

        const auto closed = static_cast<ptrdiff_t>(handles.size());
        lock.unlock();
        handles.clear();
        CountReaderFiles(-closed);
        lock.lock();
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// A handle of a reader's own on <paramref name="archive"/>'s file (a file's stream can't be read from two threads):
    /// one kept from an earlier read of it, else opened now, letting go of ReadAhead::Lock meanwhile; none when the file
    /// can't be opened or changed since its directory was read (the game's thread then reads, and logs, as it would have).
    /// Counted as reading (ReadAhead::Borrowed) until given back (GiveBack).
    /// </summary>
    std::optional<ReaderHandle> BorrowHandle(ReadAhead& ahead, std::unique_lock<std::mutex>& lock,
                                             const std::shared_ptr<MCHdArchive>& archive)
    {
        ++ahead.Borrowed;

        if (const auto kept = std::ranges::find(ahead.Idle, archive, &ReaderHandle::Archive); kept != ahead.Idle.end())
        {
            std::optional<ReaderHandle> handle(std::move(*kept));
            ahead.Idle.erase(kept);
            return handle;
        }

        lock.unlock();
        // Counted first, so that another file kept open closes to make room for it.
        CountReaderFiles(1);
        std::optional<MCDiskFile> file = archive->File->OpenAnother();

        if (!file.has_value())
        {
            CountReaderFiles(-1);
        }

        lock.lock();
        return file.has_value() ? std::optional<ReaderHandle>(ReaderHandle{archive, std::move(*file)}) : std::nullopt;
    }

    /// <summary>
    /// Gives back a handle BorrowHandle gave: kept for the next read of its archive (<paramref name="keep"/>: its read
    /// didn't fail, and the pack wasn't set since <paramref name="generation"/>), the least recently given back closed
    /// past IdleHandlesPerReader for each reader; else closed.
    /// </summary>
    /// <remarks>
    /// Kept across reads, as a pan's mostly read the same archives: a handle opened for each follow had one archive opened
    /// 136 times in 2 s on Windows (13 Nov).
    /// </remarks>
    void GiveBack(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, std::optional<ReaderHandle>&& handle, bool keep,
                  uint64_t generation)
    {
        --ahead.Borrowed;
        std::list<ReaderHandle> closing;

        if (handle.has_value() && keep && generation == ahead.Generation)
        {
            ahead.Idle.push_front(std::move(*handle));
            const size_t most = IdleHandlesPerReader * ahead.Settings.Readers;

            while (ahead.Idle.size() > most)
            {
                closing.splice(closing.end(), ahead.Idle, std::prev(ahead.Idle.end()));
            }
        }
        else if (handle.has_value())
        {
            closing.push_back(std::move(*handle));
        }

        handle.reset();
        CloseHandles(lock, std::move(closing));
        ahead.Changed.notify_all();
    }
}

namespace
{
    /// <summary>
    /// The frames drawn after <paramref name="follow"/>'s that its archive holds, the soonest drawn first: the rest of its
    /// step's family (its in-betweens, or its turn middle's), then each of the next FramesAhead frames' (looping round to
    /// the first), each family up to the first member the archive lacks.
    /// </summary>
    std::vector<AheadEntry> NextFrames(const Follow& follow)
    {
        const auto frame = static_cast<int32_t>(follow.Key.Name & FrameNumberMask);
        const StepFamily family = FamilyOf(follow.Key.Name >> InBetweenNameShift);
        std::vector<AheadEntry> next;

        // Frame at's family of steps (of) from member from on, up to the first member the archive lacks.
        const auto addFamily = [&](int32_t at, const StepFamily& of, int32_t from)
        {
            for (int32_t member = from; member < of.Members; ++member)
            {
                const uint64_t name = NumberedKey(at, of.StepOf(member));
                std::string entry = follow.Prefix + NumberedName(name) + std::string(HdfExtension);
                const std::optional<int32_t> index = follow.Archive->File->Find(entry);

                if (!index.has_value())
                {
                    return;
                }

                next.push_back(AheadEntry{name, *index, std::move(entry)});
            }
        };

        // Port-only: a neighbour's in a turn, its own frame.
        if (follow.Itself)
        {
            addFamily(frame, family, 0);
            return next;
        }

        addFamily(frame, family, family.Member + 1);

        for (int32_t on = 1; on <= FramesAhead && on < follow.Frames; ++on)
        {
            addFamily((frame + on) % follow.Frames, family.Unwrapped(), 0);
        }

        return next;
    }

    /// <summary>
    /// Keeps <paramref name="frame"/>, read ahead as <paramref name="key"/>, for the game's thread, dropping the oldest
    /// kept past ReadAhead::MaxBytes. Call with ReadAhead::Lock held.
    /// </summary>
    void Hold(ReadAhead& ahead, const FrameKey& key, std::shared_ptr<MCHdArt::Frame>&& frame)
    {
        const size_t bytes = frame->Bytes();

        if (!ahead.Ready.try_emplace(key, ReadyFrame{std::move(frame), ahead.Order.end()}).second)
        {
            return;
        }

        ahead.Bytes += bytes;
        ahead.Ready.at(key).InOrder = ahead.Order.insert(ahead.Order.end(), key);

        while (ahead.Bytes > ahead.MaxBytes && ahead.Order.size() > 1)
        {
            if (const auto oldest = ahead.Ready.find(ahead.Order.front()); oldest != ahead.Ready.end())
            {
                const uint32_t folder = oldest->first.Folder;
                ahead.Bytes -= oldest->second.Frame->Bytes();
                ahead.Ready.erase(oldest);
                ahead.LostFolders.push_back(folder);
            }

            ahead.Order.pop_front();
        }
    }

    /// <summary>The key a read's frame is kept under.</summary>
    FrameKey KeyOf(const AheadRead& read)
    {
        return FrameKey{read.From->Key.Folder, read.Entry.Name};
    }

    /// <summary>The entry <paramref name="read"/> reads, in its archive's directory.</summary>
    MCFileEntry EntryOf(const AheadRead& read)
    {
        return read.From->Archive->File->EntryAt(read.Entry.Index);
    }
}

namespace MCHdArtParts
{
    /// <summary>The bytes of its archive <paramref name="run"/>'s entries lie in, from its first to its last.</summary>
    std::pair<uint32_t, uint32_t> RunSpan(const std::vector<AheadRead>& run)
    {
        uint32_t start = std::numeric_limits<uint32_t>::max();
        uint32_t end = 0;

        for (const AheadRead& read : run)
        {
            const MCFileEntry& entry = EntryOf(read);
            start = std::min(start, static_cast<uint32_t>(entry.Offset));
            end = std::max(end, static_cast<uint32_t>(entry.Offset) + static_cast<uint32_t>(entry.Size));
        }

        return {start, end};
    }
}

namespace
{
    /// <summary>
    /// Whether <paramref name="entry"/> may be read with its neighbours: one a frame file can hold, in its place (one too
    /// large, or misplaced, is read alone, and ReadEntry says why).
    /// </summary>
    bool JoinsRun(const MCFileEntry& entry)
    {
        return FitsFrameFile(entry) && entry.Offset >= 0;
    }

    /// <summary>
    /// Puts <paramref name="read"/> among those waiting (ReadAhead::Waiting) as a read of <paramref name="kind"/>, after
    /// those of its kind asked before it, and in its archive's index; or, its entry lying in a span a reader reads now,
    /// has that read serve it (JoinRead). Call with ReadAhead::Lock held.
    /// </summary>
    bool StillToRead(const ReadAhead& ahead, const AheadRead& read);

    /// <summary>
    /// Marks <paramref name="read"/>'s frame as being read (ReadAhead::Reading, and GpuReading for the fill's). Call with
    /// ReadAhead::Lock held.
    /// </summary>
    void MarkReading(ReadAhead& ahead, const AheadRead& read)
    {
        const FrameKey key = KeyOf(read);

        if (ahead.Reading.insert(key).second && read.From->Kind == AheadKind::Gpu)
        {
            ahead.GpuReading.insert(key);
        }
    }

    /// <summary>
    /// Has the read of the span <paramref name="read"/>'s entry lies in, if a reader reads one now
    /// (ReadAhead::SpansRead), serve <paramref name="read"/> (a read of <paramref name="kind"/>) too, counted as being read:
    /// an entry asked while its stream is read waits on that read, not a read of its own. Whether it does (else
    /// <paramref name="read"/> is left as it was). Call with ReadAhead::Lock held.
    /// </summary>
    bool JoinRead(ReadAhead& ahead, AheadKind kind, AheadRead& read)
    {
        if (ahead.SpansRead.empty())
        {
            return false;
        }

        const MCFileEntry& entry = EntryOf(read);

        if (!JoinsRun(entry) || !StillToRead(ahead, read))
        {
            return false;
        }

        const auto start = static_cast<uint64_t>(entry.Offset);
        const uint64_t end = start + static_cast<uint64_t>(entry.Size);
        const auto span =
            std::ranges::find_if(ahead.SpansRead,
                                 [&](const SpanRead& one)
                                 {
                                     return !one.Archive.owner_before(read.From->Archive) &&
                                            !read.From->Archive.owner_before(one.Archive) &&
                                            one.Generation == ahead.Generation &&
                                            (kind != AheadKind::Gpu || one.GpuLeaves == ahead.GpuLeaves) &&
                                            one.Start <= start && end <= one.End;
                                 });

        if (span == ahead.SpansRead.end())
        {
            return false;
        }

        MarkReading(ahead, read);
        ++ahead.JoinedOfKind[std::to_underlying(kind)];
        span->Joined.emplace_back(kind, std::move(read));
        return true;
    }

    void AddWaiting(ReadAhead& ahead, AheadKind kind, AheadRead&& read)
    {
        TraceAsked(read, kind);

        if (JoinRead(ahead, kind, read))
        {
            return;
        }

        const uint64_t number = ahead.ReadNumbers++;
        std::multimap<int64_t, uint64_t>& index = ahead.ByOffset[read.From->Archive];
        const auto place = index.emplace(EntryOf(read).Offset, number);
        ahead.Waiting.emplace(number, WaitingRead{std::move(read), kind, place});
        ahead.Reads[std::to_underlying(kind)].push_back(number);
        ++ahead.WaitingOfKind[std::to_underlying(kind)];
    }

    /// <summary>Forgets every read waiting. Call with ReadAhead::Lock held.</summary>
    void ForgetWaiting(ReadAhead& ahead)
    {
        for (std::deque<uint64_t>& reads : ahead.Reads)
        {
            reads.clear();
        }

        ahead.Waiting.clear();
        ahead.WaitingOfKind.fill(0);
        ahead.ByOffset.clear();
    }

    /// <summary>
    /// Whether <paramref name="read"/> is to be read still: not looked at by the game's thread, read ahead or being read
    /// (else it is let go of: Unasked). Call with ReadAhead::Lock held.
    /// </summary>
    bool StillToRead(const ReadAhead& ahead, const AheadRead& read)
    {
        const FrameKey key = KeyOf(read);
        return !ahead.Known.contains(key) && !ahead.Ready.contains(key) && !ahead.Pictures.contains(key) &&
               !ahead.Reading.contains(key) && !ahead.Staged.contains(key);
    }

    /// <summary>
    /// How many of the sets' reads may be in flight at once (MCHdArt::ReaderSettings::SetReads; 0: as many as there are
    /// readers).
    /// </summary>
    size_t SetReadsAllowed(const ReadAhead& ahead)
    {
        return ahead.Settings.SetReads == 0 ? ahead.Settings.Readers : ahead.Settings.SetReads;
    }

    /// <summary>
    /// The kind of read a reader takes next (SPEC-first-use.md: what a load waits for, the frames drawn next with the
    /// follows still to make reads of, the frames gestures to come start on, the player's units' first steps whichever
    /// way they're sent, what the camera's surroundings draw soon, then the sets, as many at once as SetReadsAllowed;
    /// port-only, then the hold's, when nothing else waits, HoldReadsAtOnce at a time); none while there is none it may
    /// take.
    /// </summary>
    std::optional<AheadKind> NextKind(const ReadAhead& ahead)
    {
        const auto waiting = [&ahead](AheadKind kind) { return ahead.WaitingOfKind[std::to_underlying(kind)] > 0; };

        if (ahead.Held)
        {
            return std::nullopt;
        }

        if (waiting(AheadKind::Load))
        {
            return AheadKind::Load;
        }

        if (waiting(AheadKind::Next) || !ahead.Follows.empty())
        {
            return AheadKind::Next;
        }

        if (waiting(AheadKind::Starts))
        {
            return AheadKind::Starts;
        }

        if (waiting(AheadKind::Soon))
        {
            return AheadKind::Soon;
        }

        if (waiting(AheadKind::Set) && ahead.InFlight[std::to_underlying(AheadKind::Set)] < SetReadsAllowed(ahead))
        {
            return AheadKind::Set;
        }

        // Port-only (SPEC-first-use.md): a unit's first steps whichever way it's sent may never be drawn: the readers the
        // rest leave (the sets' cap among them), before the hold and the fill, which take what's left when nothing waits.
        if (waiting(AheadKind::FirstSteps))
        {
            return AheadKind::FirstSteps;
        }

        // Port-only (MCHdArt::FillGpu): the mission's fill on the GPU, beside the hold (from its memory once held): under
        // the bar half the readers while the hold reads, all once it's read everything.
        const bool holding = HoldPending(ahead) || ahead.InFlight[std::to_underlying(AheadKind::Hold)] > 0;
        const size_t gpuReads = !ahead.Holding.Loading ? GpuReadsAtOnce
                                : holding ? std::max(ahead.Settings.Readers / LoadGpuReadersDivisor, GpuReadsAtOnce)
                                          : ahead.Settings.Readers;

        if (!waiting(AheadKind::Set) && waiting(AheadKind::Gpu) && ahead.Slots != nullptr &&
            ahead.InFlight[std::to_underlying(AheadKind::Gpu)] < gpuReads)
        {
            return AheadKind::Gpu;
        }

        // Port-only (SPEC-memory.md's fill): under the loading bar, as many as there are readers.
        const size_t holdReads = ahead.Holding.Loading ? ahead.Settings.Readers : HoldReadsAtOnce;

        if (!waiting(AheadKind::Set) && HoldPending(ahead) &&
            ahead.InFlight[std::to_underlying(AheadKind::Hold)] < holdReads)
        {
            return AheadKind::Hold;
        }

        return std::nullopt;
    }

    /// <summary>
    /// Makes <paramref name="follow"/>'s frames drawn next (NextFrames) reads, the soonest drawn first, after those
    /// waiting (the oldest left out past MaxNextReads). Call with ReadAhead::Lock held: the archive's directory never
    /// changes once read, and looking in it is a few lookups.
    /// </summary>
    void MakeReads(ReadAhead& ahead, Follow&& follow)
    {
        std::vector<AheadEntry> next = NextFrames(follow);
        const auto from = std::make_shared<const Follow>(std::move(follow));
        constexpr auto kind = std::to_underlying(AheadKind::Next);

        for (AheadEntry& entry : next)
        {
            AddWaiting(ahead, AheadKind::Next, AheadRead{from, std::move(entry)});
        }

        while (ahead.WaitingOfKind[kind] > MaxNextReads)
        {
            if (std::optional<WaitingRead> dropped = TakeWaiting(ahead, ahead.Reads[kind].front()))
            {
                DropEmptyIndex(ahead, dropped->Read.From->Archive);
            }

            ahead.Reads[kind].pop_front();
        }
    }

    /// <summary>
    /// Adds to <paramref name="taken"/> (its first, an entry that joins a run: JoinsRun, being read) every read waiting
    /// of the archive's, of any kind and asked for in any order, whose entry lies in the span the read takes (a version 2
    /// archive's entries of one stream, however large it is: the stream is what is read), or within
    /// MCHdArt::ReaderRunGap of it, before it or after it, while the span takes at most MCHdArt::ReaderRunBytes: found by
    /// offset in the archive's index (ReadAhead::ByOffset), each counted as being read. Those no longer to read are let go
    /// of on the way. Call with ReadAhead::Lock held.
    /// </summary>
    void GatherNeighbours(ReadAhead& ahead, std::vector<std::pair<AheadKind, AheadRead>>& taken)
    {
        const auto index = ahead.ByOffset.find(taken.front().second.From->Archive);

        if (index == ahead.ByOffset.end())
        {
            return;
        }

        std::multimap<int64_t, uint64_t>& byOffset = index->second;
        const MCFileEntry& first = EntryOf(taken.front().second);
        auto start = static_cast<uint64_t>(first.Offset);
        uint64_t end = start + static_cast<uint64_t>(first.Size);

        for (bool grew = true; grew;)
        {
            grew = false;
            // An entry that starts further back than the most bytes a read takes before the span's end can't join,
            // unless it lies in the span.
            const uint64_t from = std::min(start, end > MCHdArt::ReaderRunBytes ? end - MCHdArt::ReaderRunBytes : 0);

            for (auto at = byOffset.lower_bound(static_cast<int64_t>(from));
                 at != byOffset.end() && static_cast<uint64_t>(at->first) <= end + MCHdArt::ReaderRunGap;)
            {
                // On before it may be taken (which takes it from the index).
                const uint64_t number = (at++)->second;
                const MCFileEntry& entry = EntryOf(ahead.Waiting.at(number).Read);

                if (!JoinsRun(entry))
                {
                    continue;
                }

                const auto entryStart = static_cast<uint64_t>(entry.Offset);
                const uint64_t entryEnd = entryStart + static_cast<uint64_t>(entry.Size);
                const bool near = entryStart >= end   ? entryStart - end <= MCHdArt::ReaderRunGap
                                  : entryEnd <= start ? start - entryEnd <= MCHdArt::ReaderRunGap
                                                      : true;
                const bool inside = entryStart >= start && entryEnd <= end;
                const uint64_t spanStart = std::min(start, entryStart);
                const uint64_t spanEnd = std::max(end, entryEnd);

                if (!inside && (!near || spanEnd - spanStart > MCHdArt::ReaderRunBytes))
                {
                    continue;
                }

                std::optional<WaitingRead> read = TakeWaiting(ahead, number);

                if (!StillToRead(ahead, read->Read))
                {
                    Unasked(ahead, read->Read);
                    continue;
                }

                MarkReading(ahead, read->Read);
                taken.emplace_back(read->Kind, std::move(read->Read));
                // Another look only once the span grows: an entry passed over may be near it then.
                grew = grew || spanStart != start || spanEnd != end;
                start = spanStart;
                end = spanEnd;
            }
        }
    }

    /// <summary>
    /// Takes the next reads for one read of their archive: the first of <paramref name="kind"/>'s asked for that is still
    /// to read (those before it that aren't are left out), and with it its archive's reads waiting near it
    /// (GatherNeighbours); the first first, then the rest by kind, the more urgent first, then by offset, as ReadRun
    /// hands them over. Each counted as being read (ReadAhead::Reading). Call with ReadAhead::Lock held.
    /// </summary>
    std::vector<AheadRead> TakeRun(ReadAhead& ahead, AheadKind kind)
    {
        std::deque<uint64_t>& queue = ahead.Reads[std::to_underlying(kind)];
        std::vector<std::pair<AheadKind, AheadRead>> taken;

        while (!queue.empty() && taken.empty())
        {
            std::optional<WaitingRead> first = TakeWaiting(ahead, queue.front());
            queue.pop_front();

            if (!first.has_value())
            {
                continue;
            }

            if (!StillToRead(ahead, first->Read))
            {
                Unasked(ahead, first->Read);
                DropEmptyIndex(ahead, first->Read.From->Archive);
                continue;
            }

            MarkReading(ahead, first->Read);
            taken.emplace_back(first->Kind, std::move(first->Read));
        }

        if (taken.empty())
        {
            return {};
        }

        const std::shared_ptr<MCHdArchive> archive = taken.front().second.From->Archive;

        if (JoinsRun(EntryOf(taken.front().second)))
        {
            GatherNeighbours(ahead, taken);
        }

        DropEmptyIndex(ahead, archive);
        std::stable_sort(
            taken.begin() + 1, taken.end(), [](const auto& a, const auto& b)
            { return a.first != b.first ? a.first < b.first : EntryOf(a.second).Offset < EntryOf(b.second).Offset; });
        std::vector<AheadRead> run;
        run.reserve(taken.size());

        for (auto& [readKind, read] : taken)
        {
            run.push_back(std::move(read));
        }

        return run;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only: lets a set's or a load's frame (ReadAhead::PicturesAsked) be asked for again once its read is done or
    /// left out: read, it is found among the Pictures; not read (failed, the game's thread has it, the pack set), it may be
    /// asked for again.
    /// </summary>
    void Unasked(ReadAhead& ahead, const AheadRead& read)
    {
        // Port-only: the fill's reads (MCHdArt::FillGpu) aren't marked asked: another ask of the frame reads it sooner.
        if (read.From->Kind != AheadKind::Next && read.From->Kind != AheadKind::Gpu)
        {
            ahead.PicturesAsked.erase(KeyOf(read));
        }
    }

    /// <summary>
    /// Port-only (MCHdArt::FillGpu): stops the fill readers' waits for room, if any wait: the fill dropped, the read-ahead
    /// forgotten, or work for the readers that isn't the fill's queued (an archive to open, an ask, a follow, an archive to
    /// hold, reads). Every reader may be waiting for room in the slots, which only the game's thread frees, while the
    /// game's thread waits for that work (an archive being opened, the load's reads). With ReadAhead::Lock held.
    /// </summary>
    void StopGpuRoomWaits(ReadAhead& ahead)
    {
        ahead.GpuRoomStop.request_stop();
        ahead.GpuRoomStop = std::stop_source();
    }

    /// <summary>
    /// Port-only (UpdateGpuFill, the briefing's fill): whether a reader opens the archive standing for
    /// <paramref name="path"/>'s folders now (any of them up to <paramref name="pack"/>, as ArchiveOf looks). Call with
    /// ReadAhead::Lock held.
    /// </summary>
    bool OpensFor(const ReadAhead& ahead, const std::filesystem::path& path, const std::filesystem::path& pack)
    {
        for (std::filesystem::path at = path; at.has_relative_path() && at != pack; at = at.parent_path())
        {
            if (ahead.Opening.contains(at))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>
    /// Takes read <paramref name="number"/> from those waiting, and from its archive's index (the archive's left in
    /// ReadAhead::ByOffset, empty, for <see cref="DropEmptyIndex"/>); its number stays in its kind's queue, skipped.
    /// None when it isn't waiting (read with a neighbour already). Call with ReadAhead::Lock held.
    /// </summary>
    std::optional<WaitingRead> TakeWaiting(ReadAhead& ahead, uint64_t number)
    {
        const auto found = ahead.Waiting.find(number);

        if (found == ahead.Waiting.end())
        {
            return std::nullopt;
        }

        WaitingRead waiting = std::move(found->second);
        ahead.Waiting.erase(found);
        ahead.ByOffset.at(waiting.Read.From->Archive).erase(waiting.Place);
        --ahead.WaitingOfKind[std::to_underlying(waiting.Kind)];
        return waiting;
    }

    /// <summary>Drops <paramref name="archive"/>'s index from ReadAhead::ByOffset once none of its reads wait.</summary>
    void DropEmptyIndex(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive)
    {
        if (const auto found = ahead.ByOffset.find(archive); found != ahead.ByOffset.end() && found->second.empty())
        {
            ahead.ByOffset.erase(found);
        }
    }

    /// <summary>Port-only: whether the hold (MCHdArt::StartHold) holds and has archives still to read, and room for them.</summary>
    bool HoldPending(const ReadAhead& ahead)
    {
        return ahead.Holding.On && !ahead.Holding.Full && !ahead.Holding.Archives.empty();
    }

    /// <summary>
    /// Port-only, for the tests (MCHdArt::HoldTakenRuns): holds the run a reader took until they're let go. Call with
    /// ReadAhead::Lock held (<paramref name="lock"/>), which the wait lets go of.
    /// </summary>
    void WaitWhileRunsHeld(ReadAhead& ahead, std::unique_lock<std::mutex>& lock)
    {
        if (!ahead.RunsHeld)
        {
            return;
        }

        ++ahead.RunsHolding;
        ahead.Changed.notify_all();
        ahead.Changed.wait(lock, [&ahead] { return !ahead.RunsHeld; });
        --ahead.RunsHolding;
    }
}

namespace
{
    void QueueReads(ReadAhead& ahead, AheadKind kind, std::vector<AheadRead>&& reads);

    /// <summary>
    /// Reads <paramref name="run"/> (TakeRun's) through a handle of a reader's own, in one read of the archive, without
    /// ReadAhead::Lock (<paramref name="lock"/>), and keeps the frames read for the game's thread (Ready for the frames
    /// drawn next; Pictures for the sets and what a load waits for, bounded where they're asked for) unless the pack was
    /// set meanwhile. A version 2 archive's stream is unpacked once for all the run's entries in it, and one kept unpacked
    /// from an earlier read, or held as stored (MCHdArt::StartHold) and unpacked from memory, is read again only when
    /// another of the run's streams is neither (none read: no read at all). The reads asked for while the span is read
    /// whose entries lie in it (JoinRead) are served from the same bytes. A frame whose read fails is left to the game's
    /// thread, which reads it again and logs why. Port-only (MCHdArt::FillGpu): a frame of the mission's fill goes into
    /// the upload slots (StageForGpu), in <paramref name="lease"/> (a run of the fill's) or more room the slots have
    /// free, never waiting; once they're full, the run's frames of the fill go back to its queue unread.
    /// </summary>
    void ReadRun(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, const std::vector<AheadRead>& run,
                 std::shared_ptr<MCUploadSlots::MCLease> lease = nullptr)
    {
        const uint64_t generation = ahead.Generation;
        const uint64_t leaves = ahead.GpuLeaves;
        const std::shared_ptr<MCUploadSlots> slots = ahead.Slots;
        const bool bc7 = ahead.Bc7;
        const std::shared_ptr<MCHdArchive> archive = run.front().From->Archive;
        const MCFastFile& file = *archive->File;
        const auto [start, end] = RunSpan(run);
        // An entry that can't join a run is read as the game's thread reads it, which says what is wrong with it.
        const bool alone = run.size() == 1 && !JoinsRun(EntryOf(run.front()));
        // The run's streams unpacked, by where they lie (a version 2 stream's entries share its place): those kept from
        // an earlier read; the rest unpacked from the bytes read, once each.
        std::vector<std::pair<int32_t, std::shared_ptr<const std::vector<uint8_t>>>> streams;
        // Port-only: the bytes of the run found held, by where they lie, which its frames come from though the hold gives
        // them back meanwhile.
        std::vector<std::pair<int32_t, MCFastFile::Held>> held;
        const auto isHeld = [&file, &held](const AheadRead& read)
        {
            std::optional<MCFastFile::Held> found = file.HeldOf(read.Entry.Index);

            if (found.has_value())
            {
                held.emplace_back(EntryOf(read).Offset, std::move(*found));
            }

            return found.has_value();
        };

        bool toRead = true;

        if (!alone && file.IsVersion2())
        {
            toRead = false;

            for (const AheadRead& read : run)
            {
                const int32_t at = EntryOf(read).Offset;

                if (std::ranges::find(streams, at, &decltype(streams)::value_type::first) == streams.end())
                {
                    std::shared_ptr<const std::vector<uint8_t>> kept = file.KeptStreamOf(read.Entry.Index);
                    toRead = (kept == nullptr && !isHeld(read)) || toRead;
                    streams.emplace_back(at, std::move(kept));
                }
            }
        }

        // Port-only: a version 1 run whose entries are all held (MCHdArt::StartHold) needs no read either.
        else if (!alone)
        {
            toRead = !std::ranges::all_of(run, isHeld);
        }

        // The span read, for the reads asked for meanwhile to join (JoinRead) until its last is served.
        std::optional<std::list<SpanRead>::iterator> span;

        if (!alone && toRead)
        {
            span = ahead.SpansRead.insert(ahead.SpansRead.end(), SpanRead{archive, start, end, generation, leaves, {}});
        }

        WaitWhileRunsHeld(ahead, lock);
        std::optional<ReaderHandle> handle;

        if (toRead)
        {
            handle = BorrowHandle(ahead, lock, archive);
        }

        // Borrowing may have let go of the lock: the pack may have been set meanwhile.
        const bool current = (handle.has_value() || !toRead) && ahead.Generation == generation;
        ahead.ArchiveReads += current && toRead ? 1 : 0;
        lock.unlock();
        const int64_t begun = TraceTime();
        int64_t readBy = begun;
        std::vector<std::shared_ptr<MCHdArt::Frame>> frames(run.size());
        // Port-only (MCHdArt::FillGpu): the fill's frames' pictures put in the slots, in the run's lease while they fit;
        // those that find the slots full, left for a later run (requeue), and none after them unpacked.
        std::vector<std::optional<MCHdArt::StagedPicture>> staged(run.size());
        std::vector<AheadRead> requeue;
        bool slotsFull = false;
        size_t roomNeed = 0;
        const auto fills = [&slots](const AheadRead& read)
        { return slots != nullptr && read.From->Kind == AheadKind::Gpu; };
        // The frame's picture in the slots, for a read of the fill's (none for another's, or one whose read failed). One the
        // fill can't take is dropped: read again later (requeue) when the slots are full, else for good.
        const auto stage = [&](const AheadRead& read, std::shared_ptr<MCHdArt::Frame>& frame)
        {
            std::optional<MCHdArt::StagedPicture> staged;

            if (!fills(read) || (frame == nullptr && !slotsFull))
            {
                return staged;
            }

            std::expected<MCHdArt::StagedPicture, StageMissed> picture =
                slotsFull ? std::unexpected(StageMissed{StageMiss::Full}) : StageForGpu(*slots, lease, *frame, bc7);

            if (picture.has_value())
            {
                staged = std::move(*picture);
                return staged;
            }

            frame.reset();

            if (picture.error().Why == StageMiss::Full)
            {
                slotsFull = true;
                roomNeed = std::max(roomNeed, picture.error().Need);
                requeue.push_back(read);
            }

            return staged;
        };

        std::vector<uint8_t> bytes;
        bool readWhole = current;
        // The reads handed over (publish): those before it.
        size_t handed = 0;

        // Hands the game's thread a read's frame: kept for it, or left to it when its read failed or the pack was set
        // meanwhile. With ReadAhead::Lock held. Port-only: one of the fill's put in the slots (<picture>) waits for the
        // game's thread to take it up (MCHdArt::TakeStagedPictures).
        const auto handOver = [&](const AheadRead& read, std::shared_ptr<MCHdArt::Frame>&& frame,
                                  std::optional<MCHdArt::StagedPicture>&& picture)
        {
            const FrameKey key = KeyOf(read);
            ahead.Reading.erase(key);
            ahead.GpuReading.erase(key);

            // Port-only: a picture put in slots the renderer has let go of since (made again: another pool), or of a fill
            // left since, is dropped, its frame with it (its colours are in the picture alone); the game's thread reads it
            // again when drawn.
            if (picture.has_value() && (ahead.Slots != slots || ahead.GpuLeaves != leaves))
            {
                picture.reset();
                frame.reset();
            }

            if (frame != nullptr && ahead.Generation == generation)
            {
                ahead.NeighbourReads += read.From->Itself ? 1 : 0;

                if (picture.has_value())
                {
                    ahead.Staged.insert_or_assign(key, StagedRead{std::move(frame), std::move(*picture)});
                    ahead.StagedOrder.push_back(key);
                    ++ahead.GpuStaged;
                }
                else if (read.From->Kind == AheadKind::Next)
                {
                    Hold(ahead, key, std::move(frame));
                }
                else
                {
                    const size_t bytes = frame->Bytes();

                    if (ahead.Pictures.emplace(key, std::move(frame)).second)
                    {
                        ahead.PictureBytes += bytes;
                    }
                }
            }

            Unasked(ahead, read);
        };

        // The run's frames up to at (not including it), handed over. With ReadAhead::Lock held.
        const auto publish = [&](size_t at)
        {
            for (; handed < at; ++handed)
            {
                handOver(run[handed], std::move(frames[handed]), std::move(staged[handed]));
            }
        };

        // An entry in the span as a frame: cut from its stream, unpacked once (version 2) from the bytes read or, held
        // (MCHdArt::StartHold), from memory, or from its own bytes; null when it doesn't decode (the game's thread reads it
        // again and logs why). Without ReadAhead::Lock.
        const auto decode = [&](const AheadRead& read) -> std::shared_ptr<MCHdArt::Frame>
        {
            const AheadEntry& asked = read.Entry;
            const MCFileEntry& entry = EntryOf(read);
            const auto kept = std::ranges::find(streams, entry.Offset, &decltype(streams)::value_type::first);
            std::shared_ptr<const std::vector<uint8_t>> stream = kept != streams.end() ? kept->second : nullptr;

            if (stream == nullptr)
            {
                const auto found = std::ranges::find(held, entry.Offset, &decltype(held)::value_type::first);
                const std::optional<MCFastFile::Held> now =
                    found != held.end() ? std::optional(found->second) : file.HeldOf(asked.Index);
                std::span<const uint8_t> stored;

                if (now.has_value())
                {
                    stored = now->Stored;
                }
                else if (bytes.size() == end - start)
                {
                    const auto from = bytes.begin() + (static_cast<ptrdiff_t>(entry.Offset) - start);
                    stored = std::span<const uint8_t>(from, from + entry.Size);
                }
                else
                {
                    return nullptr;
                }

                auto unpacked = file.StreamOf(asked.Index, stored);

                if (!unpacked.has_value())
                {
                    return nullptr;
                }

                stream = std::move(*unpacked);

                if (kept != streams.end())
                {
                    kept->second = stream;
                }
                else if (file.IsVersion2())
                {
                    streams.emplace_back(entry.Offset, stream);
                }
            }

            auto decoded = MCHdArt::DecodeHdf(file.EntryIn(asked.Index, *stream), asked.Width, asked.Height);
            return decoded.has_value() ? Finished(std::move(*decoded), read.From->BakedShadows, 0) : nullptr;
        };

        if (current && alone)
        {
            const AheadEntry& entry = run.front().Entry;

            if (auto read = ReadEntry(archive, entry.Index, entry.Entry, entry.Width, entry.Height,
                                      MCOptionalRef<MCDiskFile>(handle->File));
                read.has_value())
            {
                frames.front() = Finished(std::move(*read), run.front().From->BakedShadows, 0);
                staged.front() = stage(run.front(), frames.front());
            }
        }
        else if (current)
        {
            if (toRead)
            {
                bytes.resize(end - start);
                readWhole = handle->File.ReadAt(start, bytes) == bytes.size();
                readBy = TraceTime();
            }

            for (size_t at = 0; readWhole && at < run.size(); ++at)
            {
                frames[at] = slotsFull && fills(run[at]) ? nullptr : decode(run[at]);
                staged[at] = stage(run[at], frames[at]);

                // Each handed over as it's unpacked, so a draw waiting for one (TakeAhead) waits for it alone, not the run;
                // the rest dropped once the pack is set.
                lock.lock();
                publish(at + 1);
                ahead.Changed.notify_all();
                const bool forgotten = ahead.Generation != generation;
                lock.unlock();

                if (forgotten)
                {
                    break;
                }
            }
        }

        lock.lock();
        publish(run.size());
        size_t joined = 0;

        // The reads asked for while the span was read (JoinRead), served from its bytes in turn until none is left; then
        // the span is no longer read, so none joins it after.
        while (span.has_value())
        {
            std::vector<std::pair<AheadKind, AheadRead>> late = std::move((*span)->Joined);
            (*span)->Joined.clear();

            if (late.empty())
            {
                ahead.SpansRead.erase(*span);
                span.reset();
                break;
            }

            joined += late.size();

            for (auto& [kind, read] : late)
            {
                const bool usable = current && readWhole && ahead.Generation == generation;
                lock.unlock();
                std::shared_ptr<MCHdArt::Frame> frame = usable && !(slotsFull && fills(read)) ? decode(read) : nullptr;
                std::optional<MCHdArt::StagedPicture> picture = stage(read, frame);
                lock.lock();
                handOver(read, std::move(frame), std::move(picture));
                --ahead.JoinedOfKind[std::to_underlying(kind)];
                ahead.Changed.notify_all();
            }
        }

        if (current)
        {
            TraceRun(run, joined, begun, toRead ? std::optional<int64_t>(alone ? TraceTime() : readBy) : std::nullopt);
        }

        // Port-only (MCHdArt::FillGpu): the fill's frames the full slots left, read again in a later run of its.
        if (!requeue.empty() && ahead.Generation == generation && ahead.Slots == slots && ahead.GpuLeaves == leaves)
        {
            // The next reader's room takes the largest of them (it waits for that much rather than miss it again).
            ahead.GpuRoomNeed = std::max(ahead.GpuRoomNeed, roomNeed);
            QueueReads(ahead, AheadKind::Gpu, std::move(requeue));
        }

        // Port-only (SPEC-memory.md): what was read is kept as stored, so it's read from the disk once.
        if (toRead && current && !alone && readWhole && ahead.Generation == generation)
        {
            const auto [first, last] =
                std::ranges::minmax_element(run, {}, [](const AheadRead& read) { return EntryOf(read).Offset; });
            KeepRead(ahead, archive, first->Entry.Index, last->Entry.Index, std::move(bytes));
        }

        // A handle is borrowed only for a read.
        if (toRead)
        {
            GiveBack(ahead, lock, std::move(handle), readWhole, generation);
        }
    }

    /// <summary>
    /// Port-only (MCHdArt::OpenArchivesAhead): opens <paramref name="open"/>'s archive, without ReadAhead::Lock
    /// (<paramref name="lock"/>): looks in its folders in turn until one has an archive (or one can't be read), and hands
    /// the game's thread what each held (Opened) unless the pack was set meanwhile.
    /// </summary>
    void OpenAhead(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, ArchiveOpen open)
    {
        lock.unlock();
        std::vector<std::pair<std::filesystem::path, std::expected<std::shared_ptr<MCHdArchive>, std::string>>> opened;

        for (const std::filesystem::path& folder : open.Folders)
        {
            std::expected<std::shared_ptr<MCHdArchive>, std::string> archive = OpenArchive(folder, open.Dictionaries);
            const bool ends = !archive.has_value() || *archive != nullptr;

            // Its file among those kept open from now (MaxOpenArchiveFiles), not only once the game takes it: a
            // mission's types ask for more archives than it draws.
            if (archive.has_value() && *archive != nullptr)
            {
                std::scoped_lock files(TheState().ArchiveFiles);
                KeepOpen((*archive)->File);
            }

            opened.emplace_back(folder, std::move(archive));

            if (ends)
            {
                break;
            }
        }

        lock.lock();

        if (open.Generation == ahead.Generation)
        {
            for (auto& [folder, archive] : opened)
            {
                // Port-only: one opened while a mission's art is held is held too (MCHdArt::StartHold), when it was asked
                // for that hold (a later mission's ask takes it over): one asked for a mission let go of since is the game's
                // thread's to take, never another's hold.
                const auto wanted = ahead.Opening.find(folder);
                const uint64_t holdGeneration =
                    wanted != ahead.Opening.end() ? wanted->second : ahead.Holding.Generation;

                if (archive.has_value() && holdGeneration == ahead.Holding.Generation)
                {
                    QueueHold(ahead, *archive);
                }

                ahead.Opened.insert_or_assign(folder, OpenedArchive{std::move(archive), holdGeneration});
            }
        }

        for (const std::filesystem::path& folder : open.Folders)
        {
            ahead.Opening.erase(folder);
        }
    }

    /// <summary>
    /// Port-only (SPEC-first-use.md: an urgent ask moves a frame up): the number of frame <paramref name="key"/>'s read,
    /// entry <paramref name="entry"/> of <paramref name="from"/>'s archive, when it waits as a kind less urgent than
    /// <paramref name="kind"/> (a first step's or a set's, asked for again as a gesture's start) and is still to read,
    /// found by its offset in the archive's index; none when it isn't waiting (read, being read, looked at) or waits as
    /// urgently or more. Call with ReadAhead::Lock held.
    /// </summary>
    std::optional<uint64_t> WaitingLessUrgent(const ReadAhead& ahead, const FrameKey& key, const Follow& from,
                                              const AheadEntry& entry, AheadKind kind)
    {
        if (!ahead.PicturesAsked.contains(key))
        {
            return std::nullopt;
        }

        const auto index = ahead.ByOffset.find(from.Archive);

        if (index == ahead.ByOffset.end())
        {
            return std::nullopt;
        }

        const auto [first, last] = index->second.equal_range(from.Archive->File->EntryAt(entry.Index).Offset);

        for (auto at = first; at != last; ++at)
        {
            const WaitingRead& waiting = ahead.Waiting.at(at->second);

            if (KeyOf(waiting.Read) == key && std::to_underlying(waiting.Kind) > std::to_underlying(kind) &&
                StillToRead(ahead, waiting.Read))
            {
                return at->second;
            }
        }

        return std::nullopt;
    }

    void ExpandAsks(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, AskBatch&& batch);

    /// <summary>
    /// A reader (SPEC-first-use.md; several read at once): takes the kind of read due next (NextKind), makes a first
    /// draw's follow reads of the frames drawn after it as it comes to one (MakeReads), and reads each run of reads
    /// (TakeRun, ReadRun), as the game's thread would for a shape of any size (taking one, it checks the size it asks
    /// for). At the game's thread's priority, or a step below it (MCHdArt::ReaderSettings::Below), as it starts.
    /// </summary>
    void ReadFramesAhead(std::stop_token stop)
    {
        ReadAhead& ahead = TheState().Ahead;
        std::unique_lock lock(ahead.Lock);
        MCSetCurrentThreadPriority(ahead.GamePriority, ahead.Settings.Below);
        std::optional<AheadKind> kind;

        while (ahead.Changed.wait(lock, stop,
                                  [&]
                                  {
                                      return (kind = NextKind(ahead)).has_value() ||
                                             (!ahead.Opens.empty() && !ahead.OpensHeld) || !ahead.Asks.empty() ||
                                             (ahead.IndexAsk.has_value() && !ahead.OpensHeld);
                                  }) &&
               !stop.stop_requested())
        {
            ++ahead.Working;

            // Port-only (the Astra review's a8-8): the fan campaign's HDs' index, which finding its folders waits on.
            if (ahead.IndexAsk.has_value() && !ahead.OpensHeld)
            {
                const CampaignIndexAsk ask = std::move(*ahead.IndexAsk);
                ahead.IndexAsk.reset();
                IndexCampaign(ahead, lock, ask);
            }
            else if (!ahead.Opens.empty() && !ahead.OpensHeld)
            {
                ArchiveOpen open = std::move(ahead.Opens.front());
                ahead.Opens.pop_front();
                OpenAhead(ahead, lock, std::move(open));
            }
            else if (!ahead.Asks.empty())
            {
                AskBatch batch = std::move(ahead.Asks.front());
                ahead.Asks.pop_front();
                ExpandAsks(ahead, lock, std::move(batch));
            }
            else if (*kind == AheadKind::Next && ahead.WaitingOfKind[std::to_underlying(AheadKind::Next)] == 0)
            {
                Follow follow = std::move(ahead.Follows.front());
                ahead.Follows.pop_front();
                MakeReads(ahead, std::move(follow));
            }
            else if (*kind == AheadKind::Hold)
            {
                ++ahead.InFlight[std::to_underlying(AheadKind::Hold)];
                HoldRun(ahead, lock);
                --ahead.InFlight[std::to_underlying(AheadKind::Hold)];
            }
            else if (*kind == AheadKind::Gpu)
            {
                // Port-only (MCHdArt::FillGpu): room in the slots first, waited for without the lock and before any read
                // is taken (the fill's backpressure), so a draw never waits on a read the full slots hold up.
                // Its wait ends when other work comes (StopGpuRoomWaits), or after FillRoomWaitMost, to look for it.
                ++ahead.InFlight[std::to_underlying(AheadKind::Gpu)];
                const std::shared_ptr<MCUploadSlots> slots = ahead.Slots;
                const size_t most = FillRoomBytes(*slots);
                const size_t bytes = std::min(std::max(std::min(FillLeaseBytes, most), ahead.GpuRoomNeed), most);
                ahead.GpuRoomNeed = 0;
                const std::stop_token dropped = ahead.GpuRoomStop.get_token();
                lock.unlock();
                std::optional<MCUploadSlots::MCLease> room;

                {
                    std::stop_source giveUp;
                    const std::stop_callback readerStopped(stop, [&giveUp] { giveUp.request_stop(); });
                    const std::stop_callback fillDropped(dropped, [&giveUp] { giveUp.request_stop(); });
                    room = slots->Take(MCUploadSlots::MCKind::Fill, bytes, giveUp.get_token(),
                                       MCUploadSlots::MCWait::Free, FillRoomWaitMost);
                }

                lock.lock();

                if (room.has_value() && !stop.stop_requested() && !dropped.stop_requested() && ahead.Slots == slots)
                {
                    if (std::vector<AheadRead> run = TakeRun(ahead, AheadKind::Gpu); !run.empty())
                    {
                        ReadRun(ahead, lock, run, std::make_shared<MCUploadSlots::MCLease>(std::move(*room)));
                    }
                }

                --ahead.InFlight[std::to_underlying(AheadKind::Gpu)];
            }
            else if (std::vector<AheadRead> run = TakeRun(ahead, *kind); !run.empty())
            {
                ++ahead.InFlight[std::to_underlying(*kind)];
                ReadRun(ahead, lock, run);
                --ahead.InFlight[std::to_underlying(*kind)];
            }

            --ahead.Working;
            ahead.Changed.notify_all();
        }
    }

    /// <summary>
    /// Asks the readers to stop and hands them over, to be joined without ReadAhead::Lock (they take it to end): each ends
    /// once the read or open in its hands is done. Call with ReadAhead::Lock held.
    /// </summary>
    std::vector<std::jthread> TakeReaders(ReadAhead& ahead)
    {
        std::vector<std::jthread> stopping = std::exchange(ahead.Readers, {});

        for (std::jthread& reader : stopping)
        {
            reader.request_stop();
        }

        ahead.Changed.notify_all();
        return stopping;
    }

    /// <summary>
    /// Port-only: hands the readers <paramref name="reads"/> as reads of <paramref name="kind"/>, each archive's in its
    /// offset order, so that its neighbouring entries are read in one read (TakeRun), starting the readers the first
    /// time. Call with ReadAhead::Lock held.
    /// </summary>
    void QueueReads(ReadAhead& ahead, AheadKind kind, std::vector<AheadRead>&& reads)
    {
        const auto offset = [](const AheadRead& read)
        { return read.From->Archive->File->EntryAt(read.Entry.Index).Offset; };
        std::ranges::stable_sort(reads,
                                 [&offset](const AheadRead& a, const AheadRead& b)
                                 {
                                     const MCHdArchive* const first = a.From->Archive.get();
                                     const MCHdArchive* const second = b.From->Archive.get();
                                     return first != second ? std::less<>{}(first, second) : offset(a) < offset(b);
                                 });

        for (AheadRead& read : reads)
        {
            AddWaiting(ahead, kind, std::move(read));
        }

        if (kind != AheadKind::Gpu)
        {
            StopGpuRoomWaits(ahead);
        }

        StartReaders(ahead);
        ahead.Changed.notify_all();
    }

    /// <summary>
    /// Port-only: hands the readers <paramref name="follow"/>'s given entries (Follow::Entries) as reads of its kind
    /// (QueueReads). Call with ReadAhead::Lock held.
    /// </summary>
    void QueueEntries(ReadAhead& ahead, Follow&& follow)
    {
        std::vector<AheadEntry> entries = std::move(follow.Entries);
        follow.Entries.clear();
        const AheadKind kind = follow.Kind;
        const auto from = std::make_shared<const Follow>(std::move(follow));
        std::vector<AheadRead> reads;
        reads.reserve(entries.size());

        for (AheadEntry& entry : entries)
        {
            reads.push_back(AheadRead{from, std::move(entry)});
        }

        QueueReads(ahead, kind, std::move(reads));
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Whether the read-ahead has frame <paramref name="key"/> already: looked at by the game's thread, read ahead, read
    /// now or asked for (under ReadAhead::Lock).
    /// </summary>
    bool AheadHas(const ReadAhead& ahead, const FrameKey& key)
    {
        return ahead.Known.contains(key) || ahead.Ready.contains(key) || ahead.Pictures.contains(key) ||
               ahead.PicturesAsked.contains(key) || ahead.Reading.contains(key) || ahead.Staged.contains(key);
    }

    /// <summary>
    /// Starts the readers (as many as ReadAhead::Settings says) the first time there is something to read, taking the
    /// game's thread's priority for them (this is it); none once stopped for good (MCHdArt::StopReaders). Call with
    /// ReadAhead::Lock held.
    /// </summary>
    void StartReaders(ReadAhead& ahead)
    {
        if (!ahead.Readers.empty() || ahead.Stopped)
        {
            return;
        }

        ahead.GamePriority = MCCurrentThreadPriority();

        for (size_t reader = 0; reader < ahead.Settings.Readers; ++reader)
        {
            ahead.Readers.emplace_back(ReadFramesAhead);
        }
    }
}

namespace
{
    /// <summary>
    /// Port-only: makes <paramref name="batch"/>'s frames (AskAhead's) reads of its kind (QueueReads: each archive's in
    /// its order): each frame with its in-betweens up to the first its archive lacks, and a legs packet's turn middles
    /// with theirs, those not kept, read, looked at or asked for already, in order, while they take at most the batch's
    /// room (an entry's unpacked bytes are about its frame's). Looks in the archives without ReadAhead::Lock
    /// (<paramref name="lock"/>; an archive's directory never changes once read), then takes it AskChunk frames at a
    /// time. Those left out for want of room are asked for again once there's room (ReadAhead::LeftOutFolders). Port-only:
    /// with the moves' read-ahead on, a frame asked for already and still waiting as a less urgent kind
    /// (WaitingLessUrgent) is asked as the batch's, its wait as the other's dropped.
    /// </summary>
    void ExpandAsks(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, AskBatch&& batch)
    {
        const uint64_t leaves = ahead.GpuLeaves;
        lock.unlock();

        struct Found
        {
            uint32_t From = 0;
            AheadEntry Entry;
            size_t Bytes = 0;
        };

        std::vector<Found> found;
        const auto look = [&](const AheadAsk& ask, uint64_t name)
        {
            const Follow& from = *batch.Follows[ask.From];
            std::string entry =
                from.Prefix + (ask.Hashed ? HashName(name) : NumberedName(name)) + std::string(HdfExtension);
            const std::optional<int32_t> index = from.Archive->File->Find(entry);

            if (!index.has_value())
            {
                return false;
            }

            const auto bytes = static_cast<size_t>(std::max<int64_t>(from.Archive->File->EntryAt(*index).RealSize, 0));
            found.push_back(Found{ask.From, AheadEntry{name, *index, std::move(entry), ask.Width, ask.Height}, bytes});
            return true;
        };

        for (const AheadAsk& ask : batch.Asks)
        {
            if (!ask.Steps)
            {
                if ((ask.Width > 0 && ask.Height > 0) || (ask.Width == 0 && ask.Height == 0))
                {
                    look(ask, ask.Name);
                }

                continue;
            }

            ForEachStep(static_cast<int32_t>(ask.Name & FrameNumberMask), ask.TurnMiddles,
                        [&](uint64_t name) { return look(ask, name); });
        }

        std::unordered_set<FrameKey, FrameKeyHash> named;
        size_t asked = 0;
        bool full = false;
        size_t fullAt = 0;
        // Port-only: the fill's, the least urgent, move nothing; with the moves' read-ahead off, nothing moves.
        const bool movesUp = ahead.MovesAhead && batch.Kind != AheadKind::Gpu;

        for (size_t start = 0;;)
        {
            lock.lock();

            // The pack set meanwhile: what was looked up is the old one's. Port-only: the fill left meanwhile, its asks
            // dropped.
            if (ahead.Generation != batch.Generation || (batch.Kind == AheadKind::Gpu && ahead.GpuLeaves != leaves))
            {
                break;
            }

            std::vector<AheadRead> reads;
            const size_t end = std::min(found.size(), start + AskChunk);

            for (size_t at = start; at < end && !full; ++at)
            {
                Found& next = found[at];
                const std::shared_ptr<const Follow>& from = batch.Follows[next.From];
                const FrameKey key{from->Key.Folder, next.Entry.Name};

                if (!named.insert(key).second)
                {
                    continue;
                }

                const std::optional<uint64_t> lessUrgent =
                    movesUp ? WaitingLessUrgent(ahead, key, *from, next.Entry, batch.Kind) : std::nullopt;

                if (!lessUrgent.has_value() && AheadHas(ahead, key))
                {
                    continue;
                }

                if (asked + next.Bytes > batch.Room)
                {
                    full = true;
                    fullAt = at;
                    break;
                }

                asked += next.Bytes;

                // Port-only: asked for already as less urgent and waiting still: that wait dropped, asked as the batch's.
                if (lessUrgent.has_value())
                {
                    TakeWaiting(ahead, *lessUrgent);
                }

                // Port-only (MCHdArt::FillGpu): the fill's, the lowest of all, leave the frame to be asked for sooner.
                if (batch.Kind != AheadKind::Gpu)
                {
                    ahead.PicturesAsked.insert(key);
                }

                reads.push_back(AheadRead{from, std::move(next.Entry)});
            }

            if (!reads.empty())
            {
                ahead.GpuReads += batch.Kind == AheadKind::Gpu ? reads.size() : 0;
                QueueReads(ahead, batch.Kind, std::move(reads));
            }

            start = end;

            if (full || start >= found.size())
            {
                break;
            }

            lock.unlock();
        }

        // The folders of those left out, asked for again once there's room (MCHdArt::NextFrame); none of a pack forgotten
        // meanwhile.
        if (full && ahead.Generation == batch.Generation)
        {
            for (size_t at = fullAt; at < found.size(); ++at)
            {
                ahead.LeftOutFolders.insert(batch.Follows[found[at].From]->Key.Folder);
            }
        }

        ahead.LoadAsks -= batch.Kind == AheadKind::Load ? 1 : 0;
        ahead.GpuAsks -= batch.Kind == AheadKind::Gpu ? 1 : 0;
        ahead.Changed.notify_all();
    }

    /// <summary>
    /// Port-only: whether neighbour folder <paramref name="neighbour"/>'s frames are in the archive holding
    /// <paramref name="drawn"/>'s, which stands for both folders' parent (as a mech part's archive holds every packet of
    /// the mech's): then it is taken as the neighbour's, its entries' names starting with the neighbour's own folder, and
    /// no file is looked at.
    /// </summary>
    bool SharesArchive(const FrameFolder& drawn, FrameFolder& neighbour)
    {
        if (neighbour.Archived.has_value())
        {
            return neighbour.Loose == std::optional(false) && neighbour.Archived->Archive != nullptr;
        }

        if (drawn.Loose != std::optional(false) || !drawn.Archived.has_value() || drawn.Archived->Archive == nullptr ||
            drawn.Path.parent_path() != neighbour.Path.parent_path())
        {
            return false;
        }

        const std::string own = MCFileSystem::ToUtf8(drawn.Path.filename()) + ArchiveSeparator;
        const std::string& prefix = drawn.Archived->Prefix;

        // Not when the archive stands for the drawn folder itself (no prefix).
        if (!prefix.ends_with(own) ||
            (prefix.size() > own.size() && prefix[prefix.size() - own.size() - 1] != ArchiveSeparator))
        {
            return false;
        }

        neighbour.Loose = false;
        neighbour.Archived = FrameFolder::InArchive{
            drawn.Archived->Archive, prefix.substr(0, prefix.size() - own.size()) +
                                         MCFileSystem::ToUtf8(neighbour.Path.filename()) + ArchiveSeparator};
        return true;
    }

    /// <summary>Port-only (lib/MCFirstUse.h): frame <paramref name="key"/>'s name, its folder's path in the pack's.</summary>
    std::string KeyName(const FrameKey& key)
    {
        const FrameFolder& folder = TheState().Folders.at(key.Folder);
        const std::string name = folder.Names == Naming::Hash ? HashName(key.Name) : NumberedName(key.Name);
        return std::format("{}/{}", MCFileSystem::ToUtf8(folder.Path.lexically_relative(folder.Root)), name);
    }

    /// <summary>
    /// The frame <paramref name="key"/> if the reading thread read it ahead (waiting while it reads it), taken from it;
    /// null when it didn't, and then it never will: the game's thread looks at it now.
    /// </summary>
    std::shared_ptr<MCHdArt::Frame> TakeAhead(const FrameKey& key)
    {
        ReadAhead& ahead = TheState().Ahead;
        std::unique_lock lock(ahead.Lock);

        // Port-only (lib/MCFirstUse.h): a frame the game's thread waits on a reader for in play is late.
        if (ahead.Reading.contains(key))
        {
            const MCFirstUseScope use(
                MCFirstUseKind::Wait, [&] { return std::format("a frame being read: {}", KeyName(key)); }, 0);
            ahead.Changed.wait(lock, [&] { return !ahead.Reading.contains(key); });
        }

        ahead.Known.insert(key);

        // Port-only: a picture read ahead, not kept yet (MCHdArt::KeepReadAhead).
        if (const auto picture = ahead.Pictures.find(key); picture != ahead.Pictures.end())
        {
            std::shared_ptr<MCHdArt::Frame> frame = std::move(picture->second);
            ahead.Pictures.erase(picture);
            ahead.PictureBytes -= frame->Bytes();
            return frame;
        }

        // Port-only (MCHdArt::FillGpu): one the fill put in the upload slots, its colours there: the renderer copies its
        // picture up as the draw asks for it (MCHdArt::TakeStagedPicture), never capped.
        if (const auto staged = ahead.Staged.find(key); staged != ahead.Staged.end())
        {
            std::shared_ptr<MCHdArt::Frame> frame = std::move(staged->second.Frame);
            TheState().TakenStaged = std::move(staged->second.Picture);
            ahead.Staged.erase(staged);
            return frame;
        }

        const auto found = ahead.Ready.find(key);

        if (found == ahead.Ready.end())
        {
            return nullptr;
        }

        std::shared_ptr<MCHdArt::Frame> frame = std::move(found->second.Frame);
        ahead.Bytes -= frame->Bytes();
        ahead.Order.erase(found->second.InOrder);
        ahead.Ready.erase(found);
        return frame;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Hands the reading thread <paramref name="key"/>, a frame just drawn the first time, to read the frames drawn after
    /// it (starting the thread the first time), or (<paramref name="itself"/>) a neighbour's frame, to read it: only a
    /// numbered folder's frame in an archive (not loose files, which are a generator's, not a player's), and of a shape
    /// table of <paramref name="frames"/> frames.
    /// </summary>
    void FollowAhead(const FrameKey& key, int32_t frames, bool itself)
    {
        State& state = TheState();
        const FrameFolder& folder = state.Folders.at(key.Folder);

        if (frames <= 0 || (key.Name & FrameNumberMask) >= static_cast<uint64_t>(frames) ||
            folder.Names != Naming::Number || folder.Loose != std::optional(false) || !folder.Archived.has_value() ||
            folder.Archived->Archive == nullptr)
        {
            return;
        }

        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);

        // Past the most, the oldest is left out: the game has drawn on since.
        if (ahead.Follows.size() >= MaxFollows)
        {
            ahead.Follows.pop_front();
        }

        ahead.Follows.push_back(
            Follow{key, frames, folder.Archived->Archive, folder.Archived->Prefix, folder.BakedShadows, {}, itself});
        StopGpuRoomWaits(ahead);
        StartReaders(ahead);
        ahead.Changed.notify_all();
    }

    /// <summary>
    /// Port-only: hands the reading thread the same frame as <paramref name="key"/> (just drawn the first time, of a shape
    /// table of <paramref name="frames"/> frames) in each of its folder's neighbours in a turn (MCHdArt::SetNeighbours)
    /// whose frames its archive holds.
    /// </summary>
    void FollowNeighbours(const FrameKey& key, int32_t frames)
    {
        State& state = TheState();
        const auto found = state.Neighbours.find(key.Folder);

        if (found == state.Neighbours.end())
        {
            return;
        }

        for (const uint32_t neighbour : found->second)
        {
            if (SharesArchive(state.Folders.at(key.Folder), state.Folders.at(neighbour)))
            {
                FollowAhead(FrameKey{neighbour, key.Name & FrameNumberMask}, frames, true);
            }
        }
    }

    /// <summary>
    /// Forgets the frames read ahead and those to read, and drops any read begun (the pack is set); returns once the
    /// readers' handles on the old pack's archives are closed and their reads have ended.
    /// </summary>
    void ForgetAhead()
    {
        ReadAhead& ahead = TheState().Ahead;
        std::unique_lock lock(ahead.Lock);
        ahead.Follows.clear();
        ForgetWaiting(ahead);
        // Port-only (MCHdArt::FillGpu): a fill reader waiting for room in the slots, which this thread may hold until its
        // frame ends, stops waiting: the readers are waited for below.
        ahead.GpuRoomNeed = 0;
        StopGpuRoomWaits(ahead);

        // The frames being read stay counted as read (Reading) until their reads end, dropped then: the game's thread
        // waits for one it asks for rather than read it beside them.
        ahead.Known.clear();
        ahead.Ready.clear();
        ahead.Order.clear();
        ahead.Bytes = 0;
        ahead.LostFolders.clear();
        ahead.LeftOutFolders.clear();
        ahead.Pictures.clear();
        ahead.PictureBytes = 0;
        ahead.PicturesAsked.clear();
        ahead.Staged.clear();
        ahead.StagedOrder.clear();
        TheState().DrawnStaged.clear();

        // The archives to open; those being opened stay waited on (Opening) until their opens end, dropped then.
        for (const ArchiveOpen& open : ahead.Opens)
        {
            for (const std::filesystem::path& folder : open.Folders)
            {
                ahead.Opening.erase(folder);
            }
        }

        ahead.Opens.clear();
        ahead.Opened.clear();
        // Port-only (the Astra review's a8-8): an index being built is dropped as its reader relocks (its generation's).
        ahead.IndexAsk.reset();
        ahead.Indexed.reset();

        // The frames asked for and not made reads yet; a batch a reader makes reads of is dropped as it relocks.
        for (const AskBatch& batch : ahead.Asks)
        {
            ahead.LoadAsks -= batch.Kind == AheadKind::Load ? 1 : 0;
            ahead.GpuAsks -= batch.Kind == AheadKind::Gpu ? 1 : 0;
        }

        ahead.Asks.clear();
        // Port-only: the hold's archives are the old pack's (MCHdArt::StartHold); held under the lock, so none is added.
        StopHolding(ahead);
        MCFastFile::LetGoHeld();
        ++ahead.Generation;
        ++TheState().Forgets;
        ahead.Changed.notify_all();
        // The readers' handles on the old pack's archives: those kept closed now, those reading as their reads end; and
        // their reads ended, each holding its archive (a run's frames are handed over as they're unpacked).
        std::list<ReaderHandle> idle;
        idle.splice(idle.end(), ahead.Idle);
        CloseHandles(lock, std::move(idle));
        ahead.Changed.wait(lock, [&ahead] { return ahead.Borrowed == 0 && ahead.Working == 0; });
    }

    /// <summary>
    /// The frame <paramref name="key"/> as ReadFrame reads it, numbered <paramref name="id"/>: the reading thread's when
    /// it read it ahead and it fits the shape of <paramref name="width"/> x <paramref name="height"/> asked for (0 x 0:
    /// any, as MCHdArt::DecodeHdf takes them), else read now.
    /// </summary>
    std::expected<std::shared_ptr<MCHdArt::Frame>, std::string> ReadOrTake(const FrameKey& key, int32_t width,
                                                                           int32_t height, uint64_t id)
    {
        State& state = TheState();
        state.TakenStaged.reset();

        if (std::shared_ptr<MCHdArt::Frame> ahead = TakeAhead(key);
            ahead != nullptr &&
            ((width == 0 && height == 0) || (ahead->OriginalWidth() == width && ahead->OriginalHeight() == height)))
        {
            ahead->Id = id;
            ++state.TakenAhead;

            // Port-only (MCHdArt::FillGpu): its picture in the slots, for the renderer to take as it draws it.
            if (state.TakenStaged.has_value())
            {
                state.TakenStaged->Record = ahead;
                state.DrawnStaged.insert_or_assign(id, std::pair(std::move(*state.TakenStaged), state.Frame));
                state.TakenStaged.reset();
            }

            return ahead;
        }

        state.TakenStaged.reset();
        return ReadFrame(key, width, height, id);
    }
}

namespace
{
    /// <summary>
    /// The readers asked to open the archives standing for the pack's <paramref name="folders"/> and read their
    /// directories, ahead of everything else they read (MCHdArt::OpenArchivesAhead, MCHdArt::OpenPictureArchivesAhead).
    /// </summary>
    void AskArchiveOpens(std::span<const std::filesystem::path> folders)
    {
        if (folders.empty())
        {
            return;
        }

        State& state = TheState();
        // Read before the readers' lock: the first time, it reads the file.
        const std::shared_ptr<const MCZstd::Dictionaries> dictionaries = PackDictionaries();
        // Port-only (SPEC-campaigns.md's "HD"): each folder where its frames are found (FolderAt), before the lock (an
        // archive opened finding it is held, under the lock): a fan campaign's HD's, or none for its unmade art.
        std::vector<std::pair<std::filesystem::path, std::filesystem::path>> walks;
        walks.reserve(folders.size());
        // Port-only (the Astra review's a8-8): while the fan campaign's HDs are being indexed, its numbered folders wait
        // for their index (AskIndexWaiting), found then without the disk; the game's thread opened archives finding them.
        const bool indexing = CampaignHasHd(state) && CampaignIndexOf(state, false) == nullptr;

        for (const std::filesystem::path& folder : folders)
        {
            // A picture's folder is looked for in each pack in turn (PictureFolderOf), so each one's archive is asked.
            if (!folder.empty() && std::ranges::contains(PictureFolders, MCFileSystem::ToUtf8(*folder.begin())))
            {
                for (const std::filesystem::path& pack : PicturePacks(state))
                {
                    walks.emplace_back(pack / folder, pack);
                }
            }
            else if (indexing)
            {
                state.IndexWaitingOpens.push_back(folder);
            }
            else if (const auto [path, root, unmade] = ResolvedFolder(state, folder); !unmade)
            {
                walks.emplace_back(path, root);
            }
        }

        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        bool asked = false;

        for (const auto& [start, root] : walks)
        {
            // The folders ArchiveOf looks in, nearest first, up to one whose archive is found or asked for already.
            ArchiveOpen open{{}, ahead.Generation, dictionaries};

            for (std::filesystem::path at = start; at.has_relative_path() && at != root; at = at.parent_path())
            {
                if (const auto known = state.Archives.find(KeyOfPath(at)); known != state.Archives.end())
                {
                    if (known->second != nullptr)
                    {
                        // Port-only (MCHdArt::StartLoadFill): one open from before is this mission's too, held with it.
                        QueueHold(ahead, known->second);
                        break;
                    }

                    continue;
                }

                // Port-only: one opened for the game's thread to take is held too; one being opened is as it opens.
                // Either is this hold's from now (a briefing left for another mission's asks for some of the first's).
                // A folder found to have no archive of its own is passed for those above it, as the game's thread's
                // walk passes it.
                if (const auto opened = ahead.Opened.find(at); opened != ahead.Opened.end())
                {
                    opened->second.HoldGeneration = ahead.Holding.Generation;

                    if (opened->second.Archive.has_value() && *opened->second.Archive == nullptr)
                    {
                        continue;
                    }

                    if (opened->second.Archive.has_value())
                    {
                        QueueHold(ahead, *opened->second.Archive);
                    }

                    break;
                }

                if (const auto opening = ahead.Opening.find(at); opening != ahead.Opening.end())
                {
                    opening->second = ahead.Holding.Generation;
                    break;
                }

                open.Folders.push_back(at);
            }

            if (!open.Folders.empty())
            {
                for (const std::filesystem::path& at : open.Folders)
                {
                    ahead.Opening.insert_or_assign(at, ahead.Holding.Generation);
                }

                ahead.Opens.push_back(std::move(open));
                asked = true;
            }
        }

        if (asked)
        {
            StopGpuRoomWaits(ahead);
            StartReaders(ahead);
            ahead.Changed.notify_all();
        }
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (the Astra review's a8-8): the folders whose archives were asked ahead while the fan campaign's HDs were
    /// being indexed (AskArchiveOpens) asked now, once their index is in; with <paramref name="wait"/>, waited for (one
    /// who waits for what was asked). Never with ReadAhead::Lock held.
    /// </summary>
    void AskIndexWaiting(State& state, bool wait)
    {
        if (!state.IndexWaitingOpens.empty() && CampaignIndexOf(state, wait) != nullptr)
        {
            const std::vector<std::filesystem::path> folders = std::exchange(state.IndexWaitingOpens, {});
            AskArchiveOpens(folders);
        }
    }
}

void MCHdArt::OpenArchivesAhead(std::span<const std::filesystem::path> folders)
{
    if (!BattlefieldDrawn() || folders.empty())
    {
        return;
    }

    // Port-only (MCHdArt::LoadFolders): the folders of the types a load makes, among those it hands the hold; a hashed
    // one (a shape table's) as its parent, whose archive any of them opens.
    for (const std::filesystem::path& folder : folders)
    {
        NoteLoadFolder(IsHashName(folder.filename().generic_string()) ? folder.parent_path() : folder);
    }

    AskArchiveOpens(folders);
}

void MCHdArt::OpenPictureArchivesAhead()
{
    if (!Active())
    {
        return;
    }

    // Those open, or found to have none, left out: an open one asked for again would be handed a mission's hold.
    const State& state = TheState();
    const std::filesystem::path pack = PackFolder();
    std::vector<std::filesystem::path> folders;

    for (const std::string_view folder : PictureFolders)
    {
        if (!state.Archives.contains(KeyOfPath(pack / folder)))
        {
            folders.emplace_back(folder);
        }
    }

    AskArchiveOpens(folders);
}

namespace MCHdArtParts
{
    /// <summary>
    /// Has the readers read <paramref name="asks"/> ahead as reads of <paramref name="kind"/>, at most
    /// <paramref name="room"/> bytes of them: a reader makes them reads (ExpandAsks: each frame with its steps, those
    /// not kept, read, looked at or asked for already, in order), so the game's thread only finds each folder's archive
    /// (once: ArchiveOf, which may take it from the readers, so before their lock). Only archives' frames, as the frames
    /// followed: loose files are a generator's, not a player's.
    /// </summary>
    void AskAhead(std::span<const FrameAsk> asks, AheadKind kind, size_t room)
    {
        State& state = TheState();
        AskBatch batch;
        batch.Kind = kind;
        batch.Room = room;
        batch.Asks.reserve(asks.size());

        // Each folder's follow in the batch, and whether its frames are named by a hash; none outside an archive.
        struct InBatch
        {
            std::optional<uint32_t> From;
            bool Hashed = false;
        };

        std::unordered_map<uint32_t, InBatch> folders;

        for (const FrameAsk& ask : asks)
        {
            const auto [at, fresh] = folders.try_emplace(ask.Folder);

            if (fresh)
            {
                FrameFolder& folder = state.Folders.at(ask.Folder);
                folder.Loose = folder.Loose.has_value() ? folder.Loose : IsDirectory(folder.Path);
                at->second.Hashed = folder.Names == Naming::Hash;

                if (const FrameFolder::InArchive* const archived = *folder.Loose ? nullptr : &ArchiveOf(folder);
                    archived != nullptr && archived->Archive != nullptr)
                {
                    Follow follow{FrameKey{ask.Folder, 0}, 0, archived->Archive, archived->Prefix,
                                  folder.BakedShadows,     {}};
                    follow.Kind = kind;
                    at->second.From = static_cast<uint32_t>(batch.Follows.size());
                    batch.Follows.push_back(std::make_shared<const Follow>(std::move(follow)));
                }
            }

            if (at->second.From.has_value())
            {
                batch.Asks.push_back(AheadAsk{*at->second.From, ask.Name, ask.Width, ask.Height, ask.Steps,
                                              ask.TurnMiddles, at->second.Hashed});
            }
        }

        if (batch.Asks.empty())
        {
            return;
        }

        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        batch.Generation = ahead.Generation;
        ahead.LoadAsks += kind == AheadKind::Load ? 1 : 0;
        ahead.GpuAsks += kind == AheadKind::Gpu ? 1 : 0;
        ahead.Asks.push_back(std::move(batch));

        if (kind != AheadKind::Gpu)
        {
            StopGpuRoomWaits(ahead);
        }

        StartReaders(ahead);
        ahead.Changed.notify_all();
    }

    /// <summary>The bytes the cache has room for past those it holds, with <paramref name="budget"/> its budget.</summary>
    size_t RoomIn(size_t budget)
    {
        const size_t held = TheState().Bytes;
        return budget > held ? budget - held : 0;
    }

    /// <summary>The kind of reads asked for as <paramref name="as"/>.</summary>
    AheadKind KindOf(MCHdArt::ReadAs as)
    {
        switch (as)
        {
            case MCHdArt::ReadAs::Load:
                return AheadKind::Load;
            case MCHdArt::ReadAs::Soon:
                return AheadKind::Soon;
            case MCHdArt::ReadAs::Set:
                return AheadKind::Set;
            case MCHdArt::ReadAs::Starts:
                return AheadKind::Starts;
            case MCHdArt::ReadAs::Opening:
                return AheadKind::FirstSteps;
        }

        return AheadKind::Set;
    }

    /// <summary>
    /// The cache's budget the reads asked for as <paramref name="as"/> may fill: all of it for a load's, else the sets'
    /// share (they're kept as drawn ones are, and mustn't push those out).
    /// </summary>
    size_t RoomFor(MCHdArt::ReadAs as)
    {
        return as == MCHdArt::ReadAs::Load ? MCHdArt::CacheBudget() : MCHdArt::CacheBudget() / SetsAheadBudgetShare;
    }

    /// <summary>The asks for <paramref name="packets"/>' frames, each with its in-betweens (MCHdArt::ReadPacketsAhead).</summary>
    std::vector<FrameAsk> PacketAsks(std::span<const MCHdArt::PacketAhead> packets)
    {
        std::vector<FrameAsk> asks;

        for (const MCHdArt::PacketAhead& packet : packets)
        {
            const uint32_t index = FolderIndex(MCHdArt::PackFolder() / packet.Folder, Naming::Number);
            const int32_t count =
                packet.Frames.has_value() ? *packet.Frames : ArchivedFrames(TheState().Folders.at(index));

            for (int32_t frame = packet.First; frame < packet.First + count; ++frame)
            {
                asks.push_back(FrameAsk{index, NumberedKey(frame, 0), 0, 0, true, packet.TurnMiddles});
            }
        }

        return asks;
    }
}

void MCHdArt::ReadPacketsAhead(std::span<const PacketAhead> packets, ReadAs as)
{
    if (!NumberedFolders() || packets.empty())
    {
        return;
    }

    State& state = TheState();
    // Port-only (the opening view, MCOpeningViewAsks): what's drawn now and what starts next are the load's, their
    // folders noted; a unit's first steps are read after them, the load not waiting for them, and in play are a set's.
    const bool drawnSoon = as == ReadAs::Soon || as == ReadAs::Starts;
    const ReadAs asked = state.OpeningView && drawnSoon                ? ReadAs::Load
                         : !state.OpeningView && as == ReadAs::Opening ? ReadAs::Set
                                                                       : as;

    if (state.OpeningView && asked == ReadAs::Load)
    {
        for (const PacketAhead& packet : packets)
        {
            state.OpeningFolders.insert(FolderIndex(PackFolder() / packet.Folder, Naming::Number));
        }
    }

    AskAhead(PacketAsks(packets), KindOf(asked), RoomIn(RoomFor(asked)));
}

void MCHdArt::ReadPacketAhead(const std::filesystem::path& folder, std::optional<int32_t> frames)
{
    const std::array<PacketAhead, 1> packet{{{folder, frames, false}}};
    // Port-only (the opening view, MCOpeningViewAsks): an object's packet the first frames draw is the load's.
    ReadPacketsAhead(packet, TheState().OpeningView ? ReadAs::Load : ReadAs::Set);
}

size_t MCHdArt::ArchivesOpenedAhead()
{
    return TheState().OpenedAhead;
}

uint64_t MCHdArt::AheadGeneration()
{
    return TheState().Forgets;
}

bool MCHdArt::MCAskedPackets::Ask(uint64_t packet, ReadAs as)
{
    const State& state = TheState();
    const auto [found, added] = _Asked.try_emplace(packet);
    MCAsked& asked = found->second;

    if (added || asked.Generation != state.Forgets)
    {
        asked = MCAsked{.Generation = state.Forgets, .Frame = state.Frame, .As = as};
        return true;
    }

    // Port-only (SPEC-first-use.md: an urgent ask moves a frame up): with the moves' read-ahead on, asked more urgently
    // than before (a first step's packet as its move starts), so its frames still waiting move up (ExpandAsks).
    if (MovesAheadOn() && std::to_underlying(KindOf(as)) < std::to_underlying(KindOf(asked.As)))
    {
        asked.As = as;
        asked.Frame = state.Frame;
        return true;
    }

    // Port-only: its folder's frames lost since (FrameFolder::Lost), asked for alone, at most every AskAgainFrames.
    if (!asked.Folder.has_value() || *asked.Folder >= state.Folders.size() ||
        state.Folders[*asked.Folder].Lost == asked.Lost || state.Frame < asked.Frame + AskAgainFrames)
    {
        return false;
    }

    asked.Lost = state.Folders[*asked.Folder].Lost;
    asked.Frame = state.Frame;
    MCFrameLog::Count(FrameLogAskedAgain);
    return true;
}

void MCHdArt::MCAskedPackets::NoteFolder(uint64_t packet, const std::filesystem::path& folder)
{
    const auto found = _Asked.find(packet);

    if (!NumberedFolders() || found == _Asked.end())
    {
        return;
    }

    const uint32_t index = FolderIndex(PackFolder() / folder, Naming::Number);
    found->second.Folder = index;
    found->second.Lost = TheState().Folders.at(index).Lost;
}

size_t MCHdArt::FramesReadAhead()
{
    return TheState().TakenAhead;
}

size_t MCHdArt::NeighboursReadAhead()
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return ahead.NeighbourReads;
}

void MCHdArt::WaitForReadAhead()
{
    AskIndexWaiting(TheState(), true);
    ReadAhead& ahead = TheState().Ahead;
    std::unique_lock lock(ahead.Lock);
    // Port-only (MCHdArt::FillGpu): but the fill's, which go on as the frames drawn take its pictures up (its readers'
    // runs serve the others' reads joined to them, JoinRead).
    constexpr size_t gpu = std::to_underlying(AheadKind::Gpu);
    const auto fills = [](const AskBatch& batch) { return batch.Kind == AheadKind::Gpu; };
    ahead.Changed.wait(lock,
                       [&]
                       {
                           const size_t joined = std::reduce(ahead.JoinedOfKind.begin(), ahead.JoinedOfKind.end());
                           return ahead.Follows.empty() && ahead.Working == ahead.InFlight[gpu] &&
                                  joined == ahead.JoinedOfKind[gpu] &&
                                  ahead.Reading.size() == ahead.GpuReading.size() && ahead.Opens.empty() &&
                                  std::ranges::all_of(ahead.Asks, fills) &&
                                  ahead.Waiting.size() == ahead.WaitingOfKind[gpu];
                       });
}

void MCHdArt::WaitForGpuReads()
{
    ReadAhead& ahead = TheState().Ahead;
    std::unique_lock lock(ahead.Lock);
    constexpr size_t gpu = std::to_underlying(AheadKind::Gpu);
    ahead.Changed.wait_for(lock, GpuReadsWaitMost,
                           [&]
                           {
                               return ahead.GpuAsks == 0 &&
                                      (!ahead.Staged.empty() || (ahead.WaitingOfKind[gpu] == 0 &&
                                                                 ahead.InFlight[gpu] == 0 && ahead.GpuReading.empty()));
                           });
}

void MCHdArt::SetReaderSettings(const ReaderSettings& settings)
{
    ReadAhead& ahead = TheState().Ahead;
    std::vector<std::jthread> stopping;

    {
        std::scoped_lock lock(ahead.Lock);
        ahead.Settings = settings;
        ahead.Settings.Readers = std::clamp<size_t>(settings.Readers, 1, MCHdArt::MostReaders);
        ahead.MovesAhead = settings.MovesAhead;
        stopping = TakeReaders(ahead);
    }

    // Each ends once the read or open in its hands is done; what's left to read or open waits for the new ones.
    stopping.clear();
    std::scoped_lock lock(ahead.Lock);

    if (!ahead.Follows.empty() || !ahead.Opens.empty() || !ahead.Asks.empty() || !ahead.Waiting.empty() ||
        ahead.IndexAsk.has_value() || HoldPending(ahead))
    {
        StartReaders(ahead);
        ahead.Changed.notify_all();
    }
}

void MCHdArt::WaitForLoadReads()
{
    AskIndexWaiting(TheState(), true);
    ReadAhead& ahead = TheState().Ahead;
    std::unique_lock lock(ahead.Lock);
    constexpr auto load = std::to_underlying(AheadKind::Load);
    ahead.Changed.wait(lock,
                       [&ahead]
                       {
                           return ahead.WaitingOfKind[load] == 0 && ahead.InFlight[load] == 0 &&
                                  ahead.JoinedOfKind[load] == 0 && ahead.Opens.empty() && ahead.Opening.empty() &&
                                  ahead.LoadAsks == 0;
                       });
}

void MCHdArt::HoldReads(bool hold)
{
    ReadAhead& ahead = TheState().Ahead;
    std::unique_lock lock(ahead.Lock);

    if (!hold)
    {
        // What was asked for made reads first, so the readers find them all waiting.
        ahead.Changed.wait(lock, [&ahead] { return ahead.Asks.empty() && ahead.Opens.empty() && ahead.Working == 0; });
    }

    ahead.Held = hold;
    ahead.Changed.notify_all();
}

void MCHdArt::HoldOpens(bool hold)
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    ahead.OpensHeld = hold;
    ahead.Changed.notify_all();
}

void MCHdArt::HoldTakenRuns(bool hold)
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    ahead.RunsHeld = hold;
    ahead.Changed.notify_all();
}

void MCHdArt::WaitForHeldRun()
{
    ReadAhead& ahead = TheState().Ahead;
    std::unique_lock lock(ahead.Lock);
    ahead.Changed.wait(lock,
                       [&ahead]
                       {
                           return ahead.RunsHolding > 0 && ahead.Asks.empty() && ahead.Opens.empty() &&
                                  ahead.Working == ahead.RunsHolding;
                       });
}

bool MCHdArt::MovesAheadOn()
{
    return TheState().Ahead.MovesAhead;
}

MCHdArt::ReaderSettings MCHdArt::GetReaderSettings()
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return ahead.Settings;
}

void MCHdArt::StopReaders()
{
    ReadAhead& ahead = TheState().Ahead;
    std::vector<std::jthread> stopping;

    {
        std::scoped_lock lock(ahead.Lock);
        ahead.Stopped = true;
        stopping = TakeReaders(ahead);
    }

    // Each ends once the read or open in its hands is done; port-only, as do the maps' own pictures' reads.
    stopping.clear();
    TheState().MapPicturesReading.clear();
}

size_t MCHdArt::ReaderReads()
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return ahead.ArchiveReads;
}
