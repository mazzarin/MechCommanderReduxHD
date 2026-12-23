#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFastFile.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCOptionalRef.h"
#include "lib/MCZstd.h"
#include "platform/MCAddressKey.h"
#include "platform/MCAllocator.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCMemoryLedger.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCSharpLines.h"
#include "platform/MCThreadPriority.h"
#include "platform/MCUploadSlots.h"
#include "sprite/MCHoldLists.h"
#include "sprite/MCShape.h"
#include "sprite/MCSpriteMath.h"
#include "terrain/MCGroundNames.h"
#include "vfx/MCVfxClip.h"
#include "vfx/MCVfxFunctions.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// HD art as it's drawn (sprite/MCHdArt.h): the shape tables tied to the pack's folders, the frame each draw looks up
// (shapes', the ground's, overlays'), the shapes drawn as line art or with smooth edges, the frames kept, their colours
// and indices, what's let go of, and each frame's housekeeping (NextFrame). What every draw calls stays in this one
// file, where the compiler can inline it: the Mac's build has no link-time optimisation. The other jobs are in the
// MCHdArt*.cpp beside it (sprite/MCHdArtParts.h).

using namespace MCHdArtParts;

int GHdArt = 0;
int GSmoothFont = 0;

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
    /// <summary>
    /// Port-only (SPEC-memory.md's indices): the frames a frame's record keeps its indices after the GPU took its
    /// picture, so that code on the CPU reading them in the same frame (the weather's measure of a unit just drawn, HD
    /// lighting's glow of an effect) finds them, and its folder keeps its frames' from then on.
    /// </summary>
    constexpr uint64_t IndicesKeptFrames = 2;
    /// <summary>The most reads of the frames drawn next waiting (the oldest left out past it: the game has drawn on).</summary>
    constexpr size_t MaxNextReads = 4096;
    /// <summary>The readers' handles kept open for their next reads, for each reader (MCHdArt::SetReaderSettings).</summary>
    constexpr size_t IdleHandlesPerReader = 2;
    /// <summary>
    /// Port-only: the sets (a screen's pictures, MCHdArt::ReadPicturesAhead; a mech's packets near the view,
    /// MCHdArt::ReadPacketAhead) are read ahead while they and the frames kept would take at most the cache's budget over
    /// this: those read ahead are kept as drawn ones are, and mustn't push those out.
    /// </summary>
    constexpr size_t SetsAheadBudgetShare = 2;
    /// <summary>A shape table's header up to its frame count (VfxShapeCount reads it at byte 4).</summary>
    constexpr size_t ShapeCountEnd = 8;
    /// <summary>The frame log's part for a frame's first use (read then, or taken from the reading thread), and its count.</summary>
    constexpr std::string_view FrameLogRead = "hd.read";
    constexpr std::string_view FrameLogReads = "HD frames first used";
    /// <summary>Port-only: the frame log's count of the readers' reads of the archives (MCHdArt::ReaderReads).</summary>
    constexpr std::string_view FrameLogReaderReads = "HD reads by the readers";

    /// <summary>Shapes attached between sweeps of those that are gone.</summary>
    constexpr size_t SweepInterval = 256;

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

    /// <summary>The pack sequence the shape table starting at <paramref name="table"/> is tied to, if its owner lives.</summary>
    MCOptionalRef<const Sequence> AttachedSequence(std::span<const uint8_t> table)
    {
        const State& state = TheState();
        const auto found = state.Sequences.find(MCAddressKey::OfData(table));
        return found == state.Sequences.end() || found->second.Owner.expired()
                   ? std::nullopt
                   : MCOptionalRef<const Sequence>(found->second);
    }
}

namespace MCHdArtParts
{
    State& TheState()
    {
        static State state;
        return state;
    }
}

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
    /// <summary>A frame's figures in the ledger: the bytes it keeps, and what they take.</summary>
    MCMemoryLedger::MCFigures FiguresOf(const MCHdArt::Frame& frame)
    {
        return {.Payload = static_cast<int64_t>(frame.Bytes()),
                .Allocated = static_cast<int64_t>(frame.AllocatedBytes())};
    }

    /// <summary>
    /// Drops the kept frame <paramref name="key"/> (<paramref name="cached"/>); its entry stays, to be read again (or read
    /// ahead again) with its Id.
    /// </summary>
    /// <summary>Port-only: <paramref name="cached"/>'s colours let go of, out of the cache's bytes.</summary>
    void LetGoColors(State& state, Cached& cached)
    {
        const size_t allocated = MCAllocatedBytes(cached.Colors.data());
        state.Bytes -= cached.Colors.size();
        state.ColorBytes -= cached.Colors.size();
        state.AllocatedBytes -= allocated;
        state.ColorAllocatedBytes -= allocated;
        std::vector<uint8_t>().swap(cached.Colors);
    }

    /// <summary>Port-only: <paramref name="colors"/> held as <paramref name="cached"/>'s, in the cache's bytes.</summary>
    void HoldColors(State& state, Cached& cached, std::vector<uint8_t>&& colors)
    {
        LetGoColors(state, cached);
        cached.Colors = std::move(colors);
        const size_t allocated = MCAllocatedBytes(cached.Colors.data());
        state.Bytes += cached.Colors.size();
        state.ColorBytes += cached.Colors.size();
        state.AllocatedBytes += allocated;
        state.ColorAllocatedBytes += allocated;
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's indices): <paramref name="cached"/>'s record in place of the one it holds, out of the
    /// cache's bytes and into them; the one it held counted as let go while something else holds it.
    /// </summary>
    void ReplaceRecord(State& state, Cached& cached, std::shared_ptr<const MCHdArt::Frame> record)
    {
        state.Bytes -= cached.Frame->Bytes();
        state.AllocatedBytes -= cached.Frame->AllocatedBytes();
        CountLetGo(state, cached.Frame);
        cached.Frame = std::move(record);
        state.Bytes += cached.Frame->Bytes();
        state.AllocatedBytes += cached.Frame->AllocatedBytes();
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's indices): a record as <paramref name="record"/> is, with <paramref name="indices"/>
    /// as its indices: its own never copied (a record has no colours: they're kept beside it).
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> RecordWith(const MCHdArt::Frame& record, std::vector<uint8_t> indices)
    {
        // Every field but the pixels: a field added to MCHdArt::Frame is copied here too.
        return std::make_shared<const MCHdArt::Frame>(MCHdArt::Frame{.Id = record.Id,
                                                                     .Width = record.Width,
                                                                     .Height = record.Height,
                                                                     .Scale = record.Scale,
                                                                     .Format = record.Format,
                                                                     .Indices = std::move(indices),
                                                                     .Blended = record.Blended,
                                                                     .PaintedShadow = record.PaintedShadow,
                                                                     .Marked = record.Marked,
                                                                     .Colorspace = record.Colorspace,
                                                                     .Movie = record.Movie});
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's indices): <paramref name="cached"/>'s record without its indices, which the GPU's
    /// picture holds.
    /// </summary>
    void LetGoIndices(State& state, Cached& cached)
    {
        if (!cached.Frame->Indices.empty())
        {
            ReplaceRecord(state, cached, RecordWith(*cached.Frame, {}));
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's indices): <paramref name="indices"/>, read again, back in <paramref name="cached"/>'s
    /// record; let go again as after an upload while the GPU has its picture.
    /// </summary>
    void IndicesBack(State& state, const FrameKey& key, Cached& cached, std::vector<uint8_t> indices)
    {
        ReplaceRecord(state, cached, RecordWith(*cached.Frame, std::move(indices)));

        if (cached.OnGpu)
        {
            state.Uploaded.emplace_back(key, state.Frame);
        }
    }

    void Drop(State& state, const FrameKey& key, Cached& cached)
    {
        cached.Undrawn = false;
        state.Order.erase(cached.InOrder);
        state.Bytes -= cached.Frame->Bytes();
        state.AllocatedBytes -= cached.Frame->AllocatedBytes();
        LetGoColors(state, cached);
        CountLetGo(state, cached.Frame);
        cached.Frame.reset();
        cached.Looked = false;
        cached.OnGpu = false;

        // Port-only: a unit's packet near the view may hold it (MCHdArt::MCAskedPackets).
        if (FrameFolder& folder = state.Folders.at(key.Folder); folder.Names == Naming::Number)
        {
            ++folder.Lost;
        }

        std::scoped_lock lock(state.Ahead.Lock);
        state.Ahead.Known.erase(key);
    }

    /// <summary>
    /// Drops the least recently used frames, but never the one used last (the frame just read) nor one whose picture the
    /// GPU holds, until the kept ones fit the budget set (MCHdArt::SetCacheBudget). Port-only (SPEC-memory.md's plan):
    /// with none set, until they fit the art's room whole (MCMemoryRoom::ArtRoom), a bound for a frame's reads; the
    /// frames' share of that room is kept to frame by frame (MCHdArt::NextFrame), MCMemoryRoom::TrimmedBytesPerFrame at
    /// a time and never a frame being drawn, so no read drops a pile at once. Nor one kept for the mission's end
    /// (Cached::ForMission): the loop passes them, so it ends at the last frame even when they alone overfill the budget.
    /// </summary>
    void Trim()
    {
        State& state = TheState();
        const size_t budget = state.Budget != 0 ? state.Budget : static_cast<size_t>(MCMemoryRoom::ArtRoom().Bytes);
        auto next = state.Order.begin();

        // Port-only: past a frame whose picture the GPU holds (its record stays while the picture does), letting go of
        // any colours read again for it (MCHdArt::ColorsOf), which the GPU has; past one kept for the mission's end.
        while (state.Bytes > budget && next != state.Order.end() && std::next(next) != state.Order.end())
        {
            const auto oldest = state.Frames.find(*next);

            if (oldest == state.Frames.end())
            {
                next = state.Order.erase(next);
            }
            else if (oldest->second.OnGpu)
            {
                LetGoColors(state, oldest->second);
                ++next;
            }
            else if (oldest->second.ForMission)
            {
                ++next;
            }
            else
            {
                ++next;
                Drop(state, oldest->first, oldest->second);
            }
        }
    }

    /// <summary>The frames in the shape table starting at <paramref name="table"/>; 0 when it isn't one.</summary>
    int32_t FramesIn(std::span<const uint8_t> table)
    {
        return table.size() >= ShapeCountEnd && VfxIsShapeTable(table) ? VfxShapeCount(table) : 0;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (the ledger): counts <paramref name="frame"/>, which the cache is letting go of, among the frames let go
    /// while something else holds it (its memory stays until that lets go too).
    /// </summary>
    void CountLetGo(State& state, const std::shared_ptr<const MCHdArt::Frame>& frame)
    {
        if (frame != nullptr && frame.use_count() > 1)
        {
            state.LetGo.push_back({.Frame = frame, .Figures = FiguresOf(*frame)});
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's frame record): <paramref name="frame"/>, just read, kept as <paramref name="key"/>'s,
    /// the most recently used: its record (the frame without its colours), and its colours beside it.
    /// </summary>
    void KeepRead(State& state, const FrameKey& key, Cached& cached, std::shared_ptr<MCHdArt::Frame> frame)
    {
        std::vector<uint8_t> colors = std::move(frame->Colors);
        frame->Colors = {};
        cached.Frame = std::move(frame);
        cached.InOrder = state.Order.insert(state.Order.end(), key);
        state.Bytes += cached.Frame->Bytes();
        state.AllocatedBytes += cached.Frame->AllocatedBytes();
        HoldColors(state, cached, std::move(colors));
    }

    /// <summary>Port-only: numbers <paramref name="cached"/>, <paramref name="key"/>'s, the first time it's read.</summary>
    void Number(State& state, const FrameKey& key, Cached& cached)
    {
        if (cached.Id == 0)
        {
            cached.Id = MCHdArt::NewFrameId();
            state.ById.emplace(cached.Id, key);
        }
    }
}

namespace
{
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

    /// <summary>Port-only: whether the hold (MCHdArt::StartHold) holds and has archives still to read.</summary>
    bool HoldPending(const ReadAhead& ahead)
    {
        return ahead.Holding.On && !ahead.Holding.Archives.empty();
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
                    toRead = toRead || (kept == nullptr && !file.HeldOf(read.Entry.Index).has_value());
                    streams.emplace_back(at, std::move(kept));
                }
            }
        }

        // Port-only: a version 1 run whose entries are all held (MCHdArt::StartHold) needs no read either.
        else if (!alone)
        {
            toRead = !std::ranges::all_of(run, [&file](const AheadRead& read)
                                          { return file.HeldOf(read.Entry.Index).has_value(); });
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
                const std::optional<MCFastFile::Held> held = file.HeldOf(asked.Index);
                std::span<const uint8_t> stored;

                if (held.has_value())
                {
                    stored = held->Stored;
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

            if (auto read = ReadEntry(*archive, entry.Index, entry.Entry, entry.Width, entry.Height,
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

        // A handle is borrowed only for a read.
        if (toRead)
        {
            GiveBack(ahead, lock, std::move(handle), readWhole, generation);
        }
    }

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
    /// before, while they lie in <paramref name="most"/> bytes (a larger one alone), and what lies between them; the
    /// archive leaves the queue with its last one. Call with ReadAhead::Lock held, the first archive's pieces named.
    /// </summary>
    HoldSpan TakeNamedRun(HoldQueue& holding, uint64_t most)
    {
        const HoldItem& item = holding.Archives.front();
        const MCFastFile& file = *item.Archive->File;
        size_t at = holding.NextStream;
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
        // Port-only (SPEC-memory.md's "From the briefing"): behind a briefing's screens, shorter runs.
        const uint64_t most = holding.Briefing ? MCHdArt::BriefingRunBytes : MCHdArt::HoldRunBytes;

        while (!holding.Archives.empty())
        {
            // Port-only (SPEC-memory.md's ground): an archive's pieces named (HoldItem::Pieces), read as its own are.
            if (!holding.Archives.front().Pieces.empty())
            {
                return TakeNamedRun(holding, most);
            }

            const std::shared_ptr<MCHdArchive> archive = holding.Archives.front().Archive;
            const MCFastFile& file = *archive->File;
            const uint32_t count = file.HoldPieceCount();
            const uint32_t first = NextHeldPiece(file, holding.NextStream);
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
                    if (!next.Kept || next.At > end + MCHdArt::ReaderRunGap || std::max(end, nextEnd) - start > most)
                    {
                        break;
                    }

                    end = std::max(end, nextEnd);
                }
            }

            // The archive leaves the queue with its last piece to keep, not at a later take, so the queue empties as
            // the hold's last run is read (NoteHeld then) whatever pieces it doesn't keep lie after.
            holding.NextStream = first < count ? NextHeldPiece(file, last) : count;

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

    /// <summary>A ledger holder's bytes as allocated (and retired, not yet freed).</summary>
    uint64_t AllocatedOf(MCMemoryLedger::MCHolder holder)
    {
        const MCMemoryLedger::MCFigures figures = MCMemoryLedger::Of(holder);
        return static_cast<uint64_t>(std::max<int64_t>(figures.Allocated + figures.Retired, 0));
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "Filled in this order"): the hold's share of the room: what the rest and the floor
    /// leave, less the pictures' working set (MCMemoryRoom::WorkingSetBytes) on shared memory, of which
    /// <paramref name="pictures"/> is counted (the hold reads into all of it, and gives back for what's drawn).
    /// </summary>
    uint64_t HoldShareOf(const ArtParts& parts, uint64_t pictures)
    {
        const uint64_t workingSet = parts.Room.Shared ? std::min(pictures, MCMemoryRoom::WorkingSetBytes) : 0;
        return Less(parts.Room.Bytes, parts.Rest + parts.Floor + workingSet);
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

        return HoldShareOf(ArtPartsNow(), MCMemoryRoom::WorkingSetBytes);
    }

    /// <summary>
    /// Port-only (HoldRun): the hold has met its room (<paramref name="room"/> bytes): it reads and queues no more this
    /// mission, what it holds kept, and says so in the frame log. Call with ReadAhead::Lock held.
    /// </summary>
    void FillHold(HoldQueue& holding, uint64_t room)
    {
        holding.Full = true;
        holding.Archives.clear();
        holding.NextStream = 0;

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
    /// pieces read or not, so it reaches them): none while a load has handed it nothing yet, all once it met its room or
    /// was let go of (it reads no more), or outside a load when it was handed none. Call with ReadAhead::Lock held.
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
        parts.Floor = AllocatedOf(MCHolder::HdFrames) + ColourFloorBytes;
        parts.Pictures = parts.Room.Shared ? AllocatedOf(MCHolder::GpuHdPictures) : 0;
        return parts;
    }
}

namespace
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

        // Port-only (SPEC-memory.md's fill, as much as fits): a run past the room ends the hold's reads this mission.
        const uint64_t runBytes = run->Stop - run->Start;

        if (const std::optional<uint64_t> room = HoldRoomOf(ahead.Settings);
            room.has_value() && MCFastFile::HeldBytes() + holding.InFlightBytes + runBytes > *room)
        {
            FillHold(holding, *room);
            return;
        }

        holding.InFlightBytes += runBytes;
        // The run belongs to the generations it was taken in: after a let-go, memory short's stop or a pack set, none kept.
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
        holding.QueuedBytes = 0;
        holding.ReadBytes = 0;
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
        holding.Mission.clear();
        holding.Briefing = false;
        ++holding.Generation;
        ahead.Changed.notify_all();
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

        if (holding.Full)
        {
            return;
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
    /// Port-only (MCHdArt::StartHold, MCHdArt::StartLoadFill): the hold begins a mission's when it's off, or when it met
    /// its room or gave some back (Full): what it was handed is handed again (an archive given back is read again), what
    /// it holds kept. One on and not full holds what it holds and takes what's handed next. Call with ReadAhead::Lock held.
    /// </summary>
    void BeginHolding(HoldQueue& holding)
    {
        if (holding.On && !holding.Full)
        {
            return;
        }

        holding.On = true;
        holding.Full = false;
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
                const auto waiting = std::ranges::find(holding.Archives, archive, &HoldItem::Archive);
                const bool first = waiting == holding.Archives.begin();
                const uint64_t toRead = waiting == holding.Archives.end() ? 0
                                        : first ? KeptBytes(file, holding.NextStream, file.HoldPieceCount())
                                                : archive->HoldBytes;
                holding.QueuedBytes = Less(holding.QueuedBytes, archive->HoldBytes);
                holding.ReadBytes = Less(holding.ReadBytes, Less(archive->HoldBytes, toRead));
                std::erase(holding.Taken, archive);

                if (waiting != holding.Archives.end())
                {
                    holding.NextStream = first ? 0 : holding.NextStream;
                    holding.Archives.erase(waiting);
                }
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
    /// Hands the reading thread <paramref name="key"/>, a frame just drawn the first time, to read the frames drawn after
    /// it (starting the thread the first time), or (<paramref name="itself"/>) a neighbour's frame, to read it: only a
    /// numbered folder's frame in an archive (not loose files, which are a generator's, not a player's), and of a shape
    /// table of <paramref name="frames"/> frames.
    /// </summary>
    void FollowAhead(const FrameKey& key, int32_t frames, bool itself = false)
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
}

namespace
{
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

    /// <summary>
    /// Port-only (SPEC-memory.md's one copy of a frame's colours): <paramref name="cached"/>'s colours read again, its
    /// record kept: the GPU let go of its picture, or never took it, since its colours went. As a first draw reads a
    /// frame, on this thread, and counted with the frame log's reads.
    /// </summary>
    void ReadColorsAgain(State& state, const FrameKey& key, Cached& cached)
    {
        const auto started = std::chrono::steady_clock::now();
        MCFrameLog::Count(FrameLogReads);
        auto read = [&]
        {
            const MCFrameLog::Scope part(FrameLogRead);
            return ReadOrTake(key, cached.Frame->OriginalWidth(), cached.Frame->OriginalHeight(), cached.Id);
        }();
        const std::chrono::nanoseconds spent = std::chrono::steady_clock::now() - started;
        state.ReadTime += spent;
        TraceUse(key, "colours", std::chrono::duration_cast<std::chrono::microseconds>(spent).count());

        if (!read)
        {
            LogOnce(state.Folders.at(key.Folder).Path, read.error());
        }
        else if (*read != nullptr)
        {
            HoldColors(state, cached, std::move((*read)->Colors));
            ++state.ColorsReadAgain;

            // Port-only (SPEC-memory.md's indices): the indices too, if its record let go of them.
            if (cached.Frame->Indices.empty() && !(*read)->Indices.empty())
            {
                IndicesBack(state, key, cached, std::move((*read)->Indices));
            }
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's indices): <paramref name="cached"/>'s indices read again, its record kept with them:
    /// it let go of them once the GPU had its picture, before code on the CPU read its folder's. As a first draw reads a
    /// frame, on this thread, and counted with the frame log's reads.
    /// </summary>
    void ReadIndicesAgain(State& state, const FrameKey& key, Cached& cached)
    {
        const auto started = std::chrono::steady_clock::now();
        MCFrameLog::Count(FrameLogReads);
        auto read = [&]
        {
            const MCFrameLog::Scope part(FrameLogRead);
            return ReadOrTake(key, cached.Frame->OriginalWidth(), cached.Frame->OriginalHeight(), cached.Id);
        }();
        const std::chrono::nanoseconds spent = std::chrono::steady_clock::now() - started;
        state.ReadTime += spent;
        TraceUse(key, "indices", std::chrono::duration_cast<std::chrono::microseconds>(spent).count());

        if (!read)
        {
            LogOnce(state.Folders.at(key.Folder).Path, read.error());
        }
        else if (*read != nullptr && !(*read)->Indices.empty())
        {
            IndicesBack(state, key, cached, std::move((*read)->Indices));
            ++state.IndicesReadAgain;
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's indices): the cache's record holding <paramref name="frame"/>'s indices, read again
    /// if it let go of them, for a caller to hold while it reads them; null when <paramref name="frame"/>'s own are
    /// its indices. Read (MCHdArt::MCIndicesUse) marks its folder's as read on the CPU.
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> IndexedRecord(const MCHdArt::Frame& frame, MCHdArt::MCIndicesUse use)
    {
        State& state = TheState();
        const auto numbered = state.ById.find(frame.Id);

        if (numbered == state.ById.end())
        {
            return nullptr;
        }

        const FrameKey key = numbered->second;

        if (use == MCHdArt::MCIndicesUse::Read)
        {
            state.Folders.at(key.Folder).IndicesRead = true;
        }

        const auto found = frame.Indices.empty() ? state.Frames.find(key) : state.Frames.end();

        if (found == state.Frames.end())
        {
            return nullptr;
        }

        Cached& cached = found->second;

        // Let go of whole since: read again, as a first draw reads it.
        if (cached.Frame == nullptr)
        {
            return Cache(key, frame.OriginalWidth(), frame.OriginalHeight());
        }

        if (cached.Frame->Indices.empty())
        {
            ReadIndicesAgain(state, key, cached);
        }

        return cached.Frame;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// The frame <paramref name="key"/>, from the cache or read the first time it is asked for (or taken from the reading
    /// thread). A numbered frame of a shape table of <paramref name="frames"/> frames (none: 0) has the frames drawn after
    /// it read ahead then.
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> Cache(const FrameKey& key, int32_t width, int32_t height, int32_t frames)
    {
        State& state = TheState();
        Cached& cached = state.Frames[key];
        cached.LastFrame = state.Frame;

        // Port-only: a frame kept as read ahead (MCHdArt::KeepReadAhead) is checked at its first draw, as one taken from
        // the reading thread is (ReadOrTake): one not of the size asked for is read again, as drawn, which refuses it;
        // one that is has the frames drawn after it read ahead, as a first draw that reads one does.
        if (cached.Frame != nullptr && cached.Undrawn)
        {
            cached.Undrawn = false;
            TraceUse(key, "kept", 0);

            if ((width != 0 || height != 0) &&
                (cached.Frame->OriginalWidth() != width || cached.Frame->OriginalHeight() != height))
            {
                Drop(state, key, cached);
            }
            else
            {
                FollowAhead(key, frames);
                FollowNeighbours(key, frames);
            }
        }

        if (cached.Frame != nullptr)
        {
            state.Order.splice(state.Order.end(), state.Order, cached.InOrder);
        }
        else if (!cached.Looked)
        {
            cached.Looked = true;
            Number(state, key, cached);
            const auto started = std::chrono::steady_clock::now();
            // Port-only: a frame's first use reads it here, as the frame draws, unless read ahead (the frame log's).
            MCFrameLog::Count(FrameLogReads);
            const size_t taken = state.TakenAhead;
            auto read = [&]
            {
                const MCFrameLog::Scope part(FrameLogRead);
                return ReadOrTake(key, width, height, cached.Id);
            }();
            const std::chrono::nanoseconds spent = std::chrono::steady_clock::now() - started;
            state.ReadTime += spent;
            TraceUse(key,
                     state.TakenAhead > taken               ? "taken"
                     : read.has_value() && *read == nullptr ? "lacked"
                                                            : "read",
                     std::chrono::duration_cast<std::chrono::microseconds>(spent).count());

            if (!read)
            {
                LogOnce(state.Folders.at(key.Folder).Path, read.error());
            }
            else if (*read != nullptr)
            {
                KeepRead(state, key, cached, std::move(*read));
                ++state.Read;
                std::shared_ptr<const MCHdArt::Frame> kept = cached.Frame;
                FollowAhead(key, frames);
                FollowNeighbours(key, frames);
                Trim();
                return kept;
            }
        }

        return cached.Frame;
    }
}

void MCHdArt::SetSmoothEdgeTables(std::span<const MCAddressKey> tables)
{
    TheState().SmoothTables = std::unordered_set<MCAddressKey>(tables.begin(), tables.end());
}

bool MCHdArt::SmoothEdges(std::span<const uint8_t> table)
{
    return GHdArt != 0 && TheState().SmoothTables.contains(MCAddressKey::OfData(table));
}

void MCHdArt::SetLineArtFrames(std::span<const LineArtFrame> frames, LineArtSet set)
{
    auto& kept = TheState().LineArtFrames;
    std::erase_if(kept, [set](const auto& entry) { return entry.second.first == set; });

    for (const LineArtFrame& frame : frames)
    {
        kept.insert_or_assign({frame.Table, frame.Frame}, std::pair{set, frame.Drawn});
    }
}

bool MCHdArt::LineArt(std::span<const uint8_t> table, int32_t frame)
{
    return GHdArt != 0 && TheState().LineArtFrames.contains({MCAddressKey::OfData(table), frame});
}

std::span<const MCSharpLines::MCDrawnLoop> MCHdArt::LineArtDrawn(std::span<const uint8_t> table, int32_t frame)
{
    const auto& kept = TheState().LineArtFrames;
    const auto found = kept.find({MCAddressKey::OfData(table), frame});
    return found == kept.end() ? std::span<const MCSharpLines::MCDrawnLoop>{} : found->second.second;
}

namespace
{
    /// <summary>
    /// Reads the pack's pack.cfg once: a pack without one is used whole; one of a later format, or that can't be read,
    /// not at all.
    /// </summary>
    void ReadPackFile()
    {
        State& state = TheState();

        if (state.PackFileLooked)
        {
            return;
        }

        state.PackFileLooked = true;
        const std::filesystem::path path = MCHdArt::PackFolder() / PackFile;
        std::error_code error;

        if (!std::filesystem::is_regular_file(path, error))
        {
            return;
        }

        MCFitIniFile file;

        if (file.Open(MCFileSystem::ToUtf8(path)) != 0 || file.SeekBlock(PackBlock) != 0)
        {
            state.PackFormatReadable = false;
            LogOnce(path, std::format("{} has no {} block", PackFile, PackBlock));
            return;
        }

        const MCFitResult<int32_t> format = file.Read<int32_t>(PackFormatKey);

        if (!format.has_value() || *format < 1 || *format > PackFormat)
        {
            state.PackFormatReadable = false;
            LogOnce(path, "the pack is for a later MechCommander Redux; it is left out");
            return;
        }

        state.PackFormatRead = *format;

        if (MCFitResult<std::string> sprites = file.Read<std::string>(PackSpritesKey); sprites.has_value())
        {
            state.PackSprites = std::move(*sprites);
            state.SpritesMatch.reset();
        }
    }
}

namespace MCHdArtParts
{
    /// <summary>Whether the pack folder exists and its pack.cfg (if it has one) is of a format this code reads.</summary>
    bool PackReadable()
    {
        State& state = TheState();

        if (!state.FolderExists.has_value())
        {
            std::error_code error;
            state.FolderExists = std::filesystem::is_directory(MCHdArt::PackFolder(), error);
        }

        if (!*state.FolderExists)
        {
            return false;
        }

        ReadPackFile();
        return state.PackFormatReadable;
    }
}

bool MCHdArt::Active()
{
    return GHdArt != 0 && PackReadable();
}

namespace
{
    /// <summary>
    /// Ties shape table <paramref name="table"/>, kept by <paramref name="owner"/>, to the pack's folder
    /// <paramref name="folder"/> (relative to the pack) when the pack has it and its numbered folders are drawn
    /// (MCHdArt::NumberedFolders: HD art is on, and the pack was made from this game's sprite files).
    /// </summary>
    void AttachTo(std::span<const uint8_t> table, const std::shared_ptr<const void>& owner,
                  const std::filesystem::path& folder, bool keepsEdges = false, bool stripped = false)
    {
        if (owner == nullptr || table.empty() || !MCHdArt::NumberedFolders())
        {
            return;
        }

        State& state = TheState();
        // Port-only: as a fan campaign finds it (FolderAt): its HD's, none for unmade art, or the pack's.
        const uint32_t index = FolderIndex(MCHdArt::PackFolder() / folder, Naming::Number);

        if (const FrameFolder& found = state.Folders.at(index);
            found.Unmade || (!found.Indexed && !HasFolder(found.Path, found.Root)))
        {
            return;
        }

        // The cache drops shapes; their entries go now and then (a lookup checks that the owner still lives).
        if (++state.Attached % SweepInterval == 0)
        {
            std::erase_if(state.Sequences, [](const auto& entry) { return entry.second.Owner.expired(); });
        }

        state.Sequences[MCAddressKey::OfData(table)] = Sequence{owner, index, keepsEdges, stripped};
        ++state.Changes;
    }

    /// <summary>
    /// Port-only: notes <paramref name="shape"/>'s neighbours in a turn (its HdNeighbours) for its folder, once it is
    /// attached (MCHdArt::SetNeighbours).
    /// </summary>
    void NoteNeighbours(const MCShape& shape)
    {
        if (shape.HdNeighbours.empty())
        {
            return;
        }

        const MCOptionalRef<const Sequence> sequence = AttachedSequence(shape.FrameList());

        if (!sequence)
        {
            return;
        }

        const uint32_t folder = sequence->get().Folder;
        std::vector<uint32_t> neighbours;
        neighbours.reserve(shape.HdNeighbours.size());

        for (const std::filesystem::path& neighbour : shape.HdNeighbours)
        {
            neighbours.push_back(FolderIndex(MCHdArt::PackFolder() / neighbour, Naming::Number));
        }

        TheState().Neighbours[folder] = std::move(neighbours);
    }
}

void MCHdArt::NoteShapeLoaded(std::span<const uint8_t> bytes)
{
    // The renderer names a table by its bytes from where its draws point to the end of its block: the file's start,
    // or its table's past a shape file's version header.
    State& state = TheState();

    for (const uint64_t hash :
         {ShapeTableHash(bytes), ShapeTableHash(bytes.subspan(std::min(MCShape::TableStart(bytes), bytes.size())))})
    {
        state.LoadedShapeHashes.insert(hash);
        state.ShapeHashesToRead.push_back(hash);
    }
}

void MCHdArt::ReadLoadedShapesAhead()
{
    State& state = TheState();
    std::vector<uint64_t> hashes = std::exchange(state.ShapeHashesToRead, {});

    if (!BattlefieldDrawn())
    {
        return;
    }

    // A table read twice (a type's, again for the next mission) is asked once; a hash the pack has no folder for (the
    // other of each table's two) asks nothing.
    std::unordered_set<uint64_t> asked;
    std::vector<PacketAhead> tables;

    for (const uint64_t hash : hashes)
    {
        if (asked.insert(hash).second)
        {
            tables.push_back(PacketAhead{ShapeTableFolder(hash), std::nullopt, false});
        }
    }

    ReadPacketsAhead(tables, ReadAs::Load);
}

bool MCHdArt::Stripped(std::span<const uint8_t> table)
{
    const MCOptionalRef<const Sequence> sequence = AttachedSequence(table);
    return sequence.has_value() && sequence->get().Stripped;
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::StrippedFrame(std::span<const uint8_t> table, int32_t frame)
{
    if (!Stripped(table) || !MCVfxHasShape(table, frame))
    {
        return nullptr;
    }

    const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);
    std::shared_ptr<const Frame> hd =
        Find(table, frame, static_cast<int32_t>(bounds.Width), static_cast<int32_t>(bounds.Height));
    return hd != nullptr && hd->Marked ? hd : nullptr;
}

void MCHdArt::VisitShape(std::span<const uint8_t> table, int32_t frame,
                         const std::function<void(int32_t x, int32_t y, uint8_t color)>& pixel)
{
    if (!Stripped(table))
    {
        VfxShapeVisit(table, frame, pixel);
        return;
    }

    const std::shared_ptr<const Frame> hd = StrippedFrame(table, frame);

    if (hd == nullptr)
    {
        return;
    }

    const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);
    const auto width = static_cast<int32_t>(bounds.Width);
    const auto height = static_cast<int32_t>(bounds.Height);
    const auto minX = static_cast<int32_t>(bounds.MinX);
    const auto minY = static_cast<int32_t>(bounds.MinY);
    // Port-only (SPEC-memory.md's indices): its folder's frames keep their indices from now on; the record held while
    // the visits run, whatever they read.
    const std::shared_ptr<const Frame> record = IndexedRecord(*hd, MCIndicesUse::Read);
    const std::span<const uint8_t> indices = record != nullptr ? record->Indices : hd->Indices;

    for (int32_t y = 0; y < height; ++y)
    {
        for (int32_t x = 0; x < width; ++x)
        {
            const size_t at =
                (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * IndexBytes;

            if (at + 1 < indices.size() && OriginalDrawsMark(indices[at + 1]))
            {
                pixel(minX + x, minY + y, indices[at]);
            }
        }
    }
}

void MCHdArt::Detach(std::span<const uint8_t> table)
{
    State& state = TheState();
    state.Sequences.erase(MCAddressKey::OfData(table));
    ++state.Changes;
}

void MCHdArt::Attach(const std::shared_ptr<MCShape>& shape, const MechShapeKey& key)
{
    if (shape != nullptr && BattlefieldDrawn())
    {
        AttachTo(shape->FrameList(), shape, FolderOf(key), false, shape->Stripped);
    }
}

void MCHdArt::Attach(const std::shared_ptr<MCShape>& shape, const ObjectShapeKey& key)
{
    if (shape != nullptr && BattlefieldDrawn())
    {
        AttachTo(shape->FrameList(), shape, FolderOf(key), false, shape->Stripped);
    }
}

void MCHdArt::Prepare(const MechShapeKey& key)
{
    // The archive standing for the folder opened by the readers, before Attach looks in it.
    const std::array<std::filesystem::path, 1> folder{FolderOf(key)};
    OpenArchivesAhead(folder);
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

void MCHdArt::AttachFolder(const std::shared_ptr<MCShape>& shape)
{
    if (shape != nullptr && !shape->HdFolder.empty() && BattlefieldDrawn())
    {
        AttachTo(shape->FrameList(), shape, shape->HdFolder, false, shape->Stripped);
        NoteNeighbours(*shape);
    }
}

void MCHdArt::SetNeighbours(const std::shared_ptr<MCShape>& shape, std::vector<std::filesystem::path> folders)
{
    if (shape != nullptr)
    {
        shape->HdNeighbours = std::move(folders);
        NoteNeighbours(*shape);
    }
}

void MCHdArt::Attach(std::span<const uint8_t> table, const std::shared_ptr<const void>& owner,
                     const CraterShapeKey& key)
{
    AttachTo(table, owner, FolderOf(key));
}

void MCHdArt::Attach(std::span<const uint8_t> table, const std::shared_ptr<const void>& owner, const IconShapeKey& key)
{
    // The interface's pixel art keeps the crisp edges its frames were made with.
    AttachTo(table, owner, FolderOf(key), true);
}

namespace
{
    /// <summary>Port-only (unit-cost): the slot a draw's frame is remembered in (State::Drawn).</summary>
    Remembered& DrawnSlot(State& state, uint64_t table, uint64_t name)
    {
        constexpr uint64_t Spread = 0x9e3779b97f4a7c15ull;
        constexpr uint64_t Mix = 0xbf58476d1ce4e5b9ull;
        return state.Drawn[static_cast<size_t>(((table ^ (name * Spread)) * Mix) >> (64 - RememberedBits))];
    }

    /// <summary>
    /// Port-only (unit-cost): the frame <paramref name="drawn"/> remembers for this table and number, touched as Cache
    /// touches a kept frame drawn before (asked for in this frame, last in the order); null when the slot holds another,
    /// a change ended it, or its record's frame isn't kept and drawn (then the whole look, as before).
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> Recall(State& state, const Remembered& drawn, uint64_t table, uint64_t name,
                                                 bool byHash)
    {
        if (drawn.Changes != state.Changes || drawn.Table != table || drawn.Name != name || drawn.ByHash != byHash ||
            !drawn.Entry.has_value() || (drawn.Found.has_value() && drawn.Found->get().Owner.expired()))
        {
            return nullptr;
        }

        Cached& cached = drawn.Entry->get();

        if (cached.Frame == nullptr || cached.Undrawn)
        {
            return nullptr;
        }

        cached.LastFrame = state.Frame;
        state.Order.splice(state.Order.end(), state.Order, cached.InOrder);
        return cached.Frame;
    }

    /// <summary>
    /// Port-only (unit-cost): remembers <paramref name="key"/>'s record for this table and number, as found when the
    /// changes counted were <paramref name="changes"/> (a change since leaves it unmatched).
    /// </summary>
    void Remember(State& state, Remembered& drawn, uint64_t table, uint64_t name, bool byHash, uint64_t changes,
                  MCOptionalRef<const Sequence> found, const FrameKey& key)
    {
        const auto entry = state.Frames.find(key);
        drawn = entry == state.Frames.end() ? Remembered{}
                                            : Remembered{.Table = table,
                                                         .Name = name,
                                                         .ByHash = byHash,
                                                         .Changes = changes,
                                                         .Found = found,
                                                         .Entry = entry->second};
    }

    /// <summary>
    /// Port-only (unit-cost): MCHdArt::FindAttached's look, which lets go of a table whose owner has gone when
    /// <paramref name="letGoDead"/> (MCHdArt::Find's way).
    /// </summary>
    std::optional<std::shared_ptr<const MCHdArt::Frame>> LookAttached(std::span<const uint8_t> table, int32_t frame,
                                                                      int32_t width, int32_t height, int32_t step,
                                                                      bool letGoDead)
    {
        State& state = TheState();
        const auto address = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(table.data()));
        const uint64_t name = NumberedKey(frame, step);
        Remembered& drawn = DrawnSlot(state, address, name);

        // Port-only (unit-cost): a frame drawn before from this table, while its owner lives.
        if (std::shared_ptr<const MCHdArt::Frame> recalled = Recall(state, drawn, address, name, false);
            recalled != nullptr)
        {
            return recalled;
        }

        const auto found = state.Sequences.find(MCAddressKey::OfData(table));

        if (found == state.Sequences.end())
        {
            return std::nullopt;
        }

        // The bytes at the address may be another shape's now (its owner gone). Find lets go of it, as it did; HdShape's
        // look leaves it for Attach's sweep, as AttachedFolder's did, since KeepsFrameEdges still reads it.
        if (found->second.Owner.expired())
        {
            if (letGoDead)
            {
                state.Sequences.erase(found);
                ++state.Changes;
            }

            return std::nullopt;
        }

        const uint64_t changes = state.Changes;
        const Sequence& sequence = found->second;
        const FrameKey key{sequence.Folder, name};
        std::shared_ptr<const MCHdArt::Frame> cached = Cache(key, width, height, FramesIn(table));
        Remember(state, drawn, address, name, false, changes, sequence, key);
        return cached;
    }
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::Find(std::span<const uint8_t> table, int32_t frame, int32_t width,
                                                    int32_t height, int32_t step)
{
    if (!Active())
    {
        return nullptr;
    }

    return LookAttached(table, frame, width, height, step, true).value_or(nullptr);
}

std::optional<std::shared_ptr<const MCHdArt::Frame>> MCHdArt::FindAttached(std::span<const uint8_t> table,
                                                                           int32_t frame, int32_t width, int32_t height,
                                                                           int32_t step)
{
    return LookAttached(table, frame, width, height, step, false);
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindInFolder(const std::filesystem::path& folder, int32_t frame,
                                                            int32_t width, int32_t height)
{
    if (!Active())
    {
        return nullptr;
    }

    return Cache(FrameKey{FolderIndex(PackFolder() / folder, Naming::Number), static_cast<uint64_t>(frame)}, width,
                 height);
}

bool MCHdArt::KeepsFrameEdges(std::span<const uint8_t> table)
{
    const State& state = TheState();
    const auto found = state.Sequences.find(MCAddressKey::OfData(table));
    return found != state.Sequences.end() && found->second.KeepsEdges;
}

bool MCHdArt::Attached(std::span<const uint8_t> table)
{
    return AttachedSequence(table).has_value();
}

std::optional<std::filesystem::path> MCHdArt::AttachedFolder(std::span<const uint8_t> table)
{
    const MCOptionalRef<const Sequence> sequence = AttachedSequence(table);

    if (!sequence)
    {
        return std::nullopt;
    }

    return TheState().Folders[sequence->get().Folder].Path;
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

void MCHdArt::KeepReadAhead()
{
    State& state = TheState();
    std::vector<std::pair<FrameKey, std::shared_ptr<Frame>>> read;
    // Port-only: the maps' own HD pictures read off the game's thread (NoteMapPicture).
    KeepMapPicturesRead();

    {
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);

        // Port-only: the readers' reads since the last keep (a frame's, from the display), in the frame log's count.
        if (ahead.ArchiveReads > state.ReaderReadsLogged)
        {
            MCFrameLog::Count(FrameLogReaderReads, static_cast<int64_t>(ahead.ArchiveReads - state.ReaderReadsLogged));
        }

        state.ReaderReadsLogged = ahead.ArchiveReads;

        if (ahead.Pictures.empty() && ahead.Ready.empty())
        {
            return;
        }

        for (auto& [key, frame] : ahead.Pictures)
        {
            read.emplace_back(key, std::move(frame));
            ahead.Known.insert(key);
        }

        // The oldest read first, so that kept in the cache's order they go first.
        for (const FrameKey& key : ahead.Order)
        {
            if (const auto ready = ahead.Ready.find(key); ready != ahead.Ready.end())
            {
                read.emplace_back(key, std::move(ready->second.Frame));
                ahead.Known.insert(key);
            }
        }

        ahead.Pictures.clear();
        ahead.PictureBytes = 0;
        ahead.Ready.clear();
        ahead.Order.clear();
        ahead.Bytes = 0;
    }

    // Kept as a first draw keeps a frame read (Cache), numbered as the draw would number it.
    for (auto& [key, frame] : read)
    {
        Cached& cached = state.Frames[key];

        if (cached.Frame != nullptr)
        {
            continue;
        }

        cached.Looked = true;
        cached.Undrawn = true;
        cached.LastFrame = state.Frame;
        Number(state, key, cached);
        frame->Id = cached.Id;
        KeepRead(state, key, cached, std::move(frame));
        ++state.Read;
        ++state.TakenAhead;
    }

    if (!read.empty())
    {
        Trim();
    }
}

MCHdArt::MCOpeningViewAsks::MCOpeningViewAsks()
{
    // A pass that never reached KeepOpeningView (an earlier mission's, cut short) leaves no folders to this one.
    State& state = TheState();
    state.OpeningFolders.clear();
    state.OpeningView = true;
}

MCHdArt::MCOpeningViewAsks::~MCOpeningViewAsks()
{
    TheState().OpeningView = false;
}

std::vector<std::shared_ptr<const MCHdArt::Frame>> MCHdArt::KeepOpeningView()
{
    KeepReadAhead();
    State& state = TheState();
    std::vector<std::shared_ptr<const Frame>> frames;

    for (const auto& [key, cached] : state.Frames)
    {
        if (cached.Frame != nullptr && cached.Undrawn && state.OpeningFolders.contains(key.Folder))
        {
            frames.push_back(cached.Frame);
        }
    }

    state.OpeningFolders.clear();
    return frames;
}

namespace
{
    /// <summary>
    /// Port-only (MCHdArt::KeepForMission, MCHdArt::KeepShapesForMission): marks the cached frame
    /// <paramref name="key"/> kept for the mission (Cached::ForMission), once.
    /// </summary>
    void KeepCachedForMission(State& state, const FrameKey& key)
    {
        if (Cached& cached = state.Frames.at(key); !cached.ForMission)
        {
            cached.ForMission = true;
            state.ForMission.push_back(key);
        }
    }
}

size_t MCHdArt::KeepForMission(std::span<const PictureAhead> pictures)
{
    if (!Active())
    {
        return 0;
    }

    State& state = TheState();

    for (const PictureAhead& picture : pictures)
    {
        if (picture.Width <= 0 || picture.Height <= 0)
        {
            continue;
        }

        // One the game made (KeptPictures) is kept apart from the cache already.
        const uint64_t hash = PictureHash(picture.Pixels, picture.Width, picture.Height);

        if (state.KeptPictures.contains(hash))
        {
            continue;
        }

        // Found as its draw finds it (checked against its size, as a first draw checks one kept as read ahead), read
        // now if the load's reads left it out; none when the pack lacks it.
        const FrameKey key{PictureFolderOf(hash), hash};

        if (Cache(key, picture.Width, picture.Height) == nullptr)
        {
            continue;
        }

        KeepCachedForMission(state, key);
    }

    return KeptForMissionBytes();
}

size_t MCHdArt::KeepShapesForMission(std::span<const std::vector<uint8_t>> tables)
{
    if (!Active())
    {
        return 0;
    }

    State& state = TheState();

    for (const std::vector<uint8_t>& table : tables)
    {
        const MCOptionalRef<const Sequence> sequence = AttachedSequence(table);

        if (!sequence.has_value())
        {
            continue;
        }

        const uint32_t folder = sequence->get().Folder;
        const int32_t frames = FramesIn(table);

        // Each frame found as its draw finds it (Find: checked against its bounds), none when the pack lacks it.
        for (int32_t frame = 0; frame < frames; ++frame)
        {
            if (!MCVfxHasShape(table, frame))
            {
                continue;
            }

            const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);
            const FrameKey key{folder, NumberedKey(frame, 0)};

            if (Cache(key, static_cast<int32_t>(bounds.Width), static_cast<int32_t>(bounds.Height), frames) != nullptr)
            {
                KeepCachedForMission(state, key);
            }
        }
    }

    return KeptForMissionBytes();
}

size_t MCHdArt::KeptForMissionBytes()
{
    const State& state = TheState();
    size_t bytes = 0;

    for (const FrameKey& key : state.ForMission)
    {
        if (const auto found = state.Frames.find(key); found != state.Frames.end() && found->second.Frame != nullptr)
        {
            bytes += found->second.Frame->Bytes() + found->second.Colors.size();
        }
    }

    return bytes;
}

void MCHdArt::LetGoKeptForMission()
{
    State& state = TheState();

    for (const FrameKey& key : state.ForMission)
    {
        if (const auto found = state.Frames.find(key); found != state.Frames.end())
        {
            found->second.ForMission = false;
        }
    }

    // Trimmed from the next frame on as any others are (NextFrame), not all at once here.
    state.ForMission.clear();
}

namespace
{
    /// <summary>The 64-bit FNV-1a hash of a terrain tile's data, which names it in the pack (TerrainTileName).</summary>
    uint64_t TerrainTileHash(std::span<const uint8_t> tile)
    {
        uint64_t hash = FnvOffset;

        for (const uint8_t byte : tile)
        {
            hash = (hash ^ byte) * FnvPrime;
        }

        return hash;
    }
}

std::string MCHdArt::TerrainTileName(std::span<const uint8_t> tile)
{
    return HashName(TerrainTileHash(tile));
}

uint64_t MCHdArt::TerrainTileKey(std::span<const uint8_t> tile)
{
    return TerrainTileHash(tile);
}

namespace
{
    /// <summary>A ground tile's or overlay's key: the one it carries, else its bytes' hash.</summary>
    uint64_t GroundKeyOf(const MCHdArt::GroundAhead& tile)
    {
        return tile.Key.has_value() ? *tile.Key : TerrainTileHash(tile.Tile);
    }

    /// <summary>
    /// The frame of <paramref name="folder"/> (TerrainFolder, ReliefFolder or OverlayFolder: State::KeyedFolders keeps
    /// its index) named <paramref name="key"/> (a terrain tile's, an overlay's: TerrainTileHash of its data), its bounds
    /// <paramref name="width"/> x <paramref name="height"/>; null with HD art off.
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> FindKeyed(std::string_view folder, uint64_t key, int32_t width,
                                                    int32_t height)
    {
        if (!MCHdArt::Active())
        {
            return nullptr;
        }

        State& state = TheState();
        auto [index, fresh] = state.KeyedFolders.try_emplace(folder, 0);

        if (fresh)
        {
            index->second = FolderIndex(MCHdArt::PackFolder() / folder, Naming::Hash);
        }

        return Cache(FrameKey{index->second, key}, width, height);
    }

    /// <summary>As FindKeyed, for the frame named by its picture's data <paramref name="data"/>.</summary>
    std::shared_ptr<const MCHdArt::Frame> FindHashed(std::string_view folder, std::span<const uint8_t> data,
                                                     int32_t width, int32_t height)
    {
        return MCHdArt::Active() ? FindKeyed(folder, TerrainTileHash(data), width, height) : nullptr;
    }
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindTerrainTile(std::span<const uint8_t> tile, int32_t width,
                                                               int32_t height)
{
    return FindHashed(TerrainFolder, tile, width, height);
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindTerrainTileByKey(uint64_t key, int32_t width, int32_t height)
{
    return FindKeyed(TerrainFolder, key, width, height);
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindTerrainRelief(std::span<const uint8_t> tile, int32_t width,
                                                                 int32_t height)
{
    return FindHashed(ReliefFolder, tile, width, height);
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindTerrainReliefByKey(uint64_t key, int32_t width, int32_t height)
{
    return FindKeyed(ReliefFolder, key, width, height);
}

namespace
{
    /// <summary>
    /// Port-only (SPEC-memory.md's ground by name): notes the ground's frames <paramref name="frames"/> of
    /// <paramref name="folder"/> (TerrainFolder's, OverlayFolder's) among the pack's folders the load handed the hold
    /// (MCHdArt::LoadFolders), each as its folder and name (<c>terrain/&lt;hash&gt;</c>), which a briefing holds by
    /// name (MCHdArt::StartBriefingHold).
    /// </summary>
    void NoteLoadGround(std::string_view folder, std::span<const MCHdArt::GroundAhead> frames)
    {
        if (!TheState().RecordingLoad)
        {
            return;
        }

        for (const MCHdArt::GroundAhead& frame : frames)
        {
            NoteLoadFolder(std::filesystem::path(folder) / HashName(GroundKeyOf(frame)));
        }
    }
}

void MCHdArt::ReadGroundAhead(std::span<const GroundAhead> tiles, bool relief)
{
    if (!Active() || tiles.empty())
    {
        return;
    }

    NoteLoadGround(TerrainFolder, tiles);

    // Each tile's relief map after the tiles (another archive), within the cache's budget: a load reads the ground
    // whole, and the frames past it are read as the load finds them.
    const uint32_t tileFolder = FolderIndex(PackFolder() / TerrainFolder, Naming::Hash);
    const uint32_t reliefFolder = FolderIndex(PackFolder() / ReliefFolder, Naming::Hash);
    std::vector<FrameAsk> asks;
    asks.reserve(tiles.size() * 2);

    for (const uint32_t folder : {tileFolder, reliefFolder})
    {
        for (const GroundAhead& tile : tiles)
        {
            if (folder == tileFolder || relief)
            {
                asks.push_back(FrameAsk{folder, GroundKeyOf(tile), tile.Width, tile.Height});
            }
        }
    }

    AskAhead(asks, AheadKind::Load, RoomIn(CacheBudget()));
}

void MCHdArt::ReadOverlaysAhead(std::span<const GroundAhead> overlays)
{
    if (!Active() || overlays.empty())
    {
        return;
    }

    NoteLoadGround(OverlayFolder, overlays);

    const uint32_t folder = FolderIndex(PackFolder() / OverlayFolder, Naming::Hash);
    std::vector<FrameAsk> asks;
    asks.reserve(overlays.size());

    for (const GroundAhead& overlay : overlays)
    {
        asks.push_back(FrameAsk{folder, GroundKeyOf(overlay), overlay.Width, overlay.Height});
    }

    AskAhead(asks, AheadKind::Load, RoomIn(CacheBudget()));
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindOverlay(std::span<const uint8_t> shape, int32_t width,
                                                           int32_t height)
{
    return FindHashed(OverlayFolder, shape, width, height);
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindOverlayByKey(uint64_t key, int32_t width, int32_t height)
{
    return FindKeyed(OverlayFolder, key, width, height);
}

uint64_t MCHdArt::ShapeTableHash(std::span<const uint8_t> table)
{
    return TerrainTileHash(table);
}

std::filesystem::path MCHdArt::ShapeTableFolder(uint64_t hash)
{
    return std::filesystem::path(ShapeFolder) / HashName(hash);
}

namespace
{
    /// <summary>The folder (FolderIndex) of the shape table whose bytes hash to <paramref name="hash"/>, found once.</summary>
    uint32_t ShapeTableFolderIndex(uint64_t hash)
    {
        const auto [folder, fresh] = TheState().ShapeTableFolders.try_emplace(hash, 0);

        if (fresh)
        {
            folder->second = FolderIndex(MCHdArt::PackFolder() / MCHdArt::ShapeTableFolder(hash), Naming::Number);

            // Each table named by its bytes was read from the original's files to be named (the guard's), but those
            // MCShapeFile read: noted where it read them, or the pack's copies.
            if (!TheState().LoadedShapeHashes.contains(hash))
            {
                MCHdArt::NoteOriginalRead(MCHdArt::ShapeHashRead, HashName(hash));
            }
        }

        return folder->second;
    }
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindShape(uint64_t hash, int32_t frame, int32_t width, int32_t height,
                                                         int32_t step, int32_t frames)
{
    if (!Active())
    {
        return nullptr;
    }

    State& state = TheState();
    const uint64_t name = NumberedKey(frame, step);
    Remembered& drawn = DrawnSlot(state, hash, name);

    // Port-only (unit-cost): a frame drawn before from a table of these bytes.
    if (std::shared_ptr<const Frame> recalled = Recall(state, drawn, hash, name, true); recalled != nullptr)
    {
        return recalled;
    }

    const uint64_t changes = state.Changes;
    const FrameKey key{ShapeTableFolderIndex(hash), name};
    std::shared_ptr<const Frame> cached = Cache(key, width, height, frames);
    Remember(state, drawn, hash, name, true, changes, std::nullopt, key);
    return cached;
}

void MCHdArt::ReadShapesAhead(std::span<const ShapeAhead> shapes, ReadAs as)
{
    if (!Active() || shapes.empty())
    {
        return;
    }

    std::vector<FrameAsk> asks;
    asks.reserve(shapes.size());

    for (const ShapeAhead& shape : shapes)
    {
        asks.push_back(FrameAsk{ShapeTableFolderIndex(ShapeTableHash(shape.Table)), NumberedKey(shape.Frame, 0),
                                shape.Width, shape.Height});
    }

    AskAhead(asks, KindOf(as), RoomIn(RoomFor(as)));
}

uint64_t MCHdArt::NewFrameId()
{
    // Only the number's own uniqueness is asked: nothing else is ordered by it.
    return TheState().LastId.fetch_add(1, std::memory_order_relaxed) + 1;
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

namespace
{
    /// <summary>Port-only (SPEC-memory.md's plan): the art's room shared out for a frame (PlanArt).</summary>
    struct ArtPlan
    {
        /// <summary>
        /// The frames kept in memory (records and colours): what the room leaves past the rest, never below their records
        /// and ColourFloorBytes (the records of frames on the GPU are never let go of).
        /// </summary>
        size_t FrameBytes = 0;
        /// <summary>
        /// On shared memory, the GPU's HD pictures: what the room leaves past the rest, the hold and the frames at their
        /// floor, never below the working set (MCMemoryRoom::WorkingSetBytes; the hold gives way to it instead); none on
        /// a card of its own, whose room the renderer reads (MCMemoryRoom::CardRoom).
        /// </summary>
        std::optional<uint64_t> PictureBytes;
        /// <summary>
        /// What the hold holds past its share (HoldShareOf, the pictures drawn counted), given back the least recently
        /// used first; 0 when -hdhold on forces it.
        /// </summary>
        uint64_t HoldOver = 0;
        /// <summary>
        /// The most of the unpacked streams kept (MCFastFile::KeepStreamsUpTo): what the room leaves past the rest less
        /// them, the hold, the pictures and the frames at their floor, from KeptStreamsLeast to KeptStreamsMost.
        /// </summary>
        size_t KeptStreams = MCFastFile::KeptStreamsLeast;
    };

    /// <summary>
    /// Port-only (SPEC-memory.md's "Filled in this order"): the art's room (MCMemoryRoom::ArtRoom) shared out now, by
    /// what the ledger counts: the working set first (the pictures drawn, the frames' records and a floor of colours),
    /// then the hold, then the pictures past the working set, then the frames' colours read ahead. Taken back in the
    /// reverse: the colours read ahead first (FrameBytes), then the pictures past the working set (PictureBytes), then
    /// the hold (HoldOver). The unpacked streams kept take what's left past all but the colours, within their bounds
    /// (KeptStreams).
    /// </summary>
    ArtPlan PlanArt(const MCHdArt::ReaderSettings& settings)
    {
        const ArtParts parts = ArtPartsNow();
        const uint64_t room = parts.Room.Bytes;
        ArtPlan plan;
        plan.FrameBytes =
            static_cast<size_t>(std::max(Less(room, parts.Rest + parts.Held + parts.Pictures), parts.Floor));

        if (parts.Room.Shared)
        {
            plan.PictureBytes = std::max(Less(room, parts.Rest + parts.Held + parts.Floor),
                                         std::min(Less(room, parts.Rest + parts.Floor), MCMemoryRoom::WorkingSetBytes));
        }

        if (!settings.Hold.value_or(false))
        {
            plan.HoldOver = Less(parts.Held, HoldShareOf(parts, parts.Pictures));
        }

        const uint64_t spare = Less(room, Less(parts.Rest, parts.Kept) + parts.Held + parts.Pictures + parts.Floor);
        plan.KeptStreams =
            static_cast<size_t>(std::clamp<uint64_t>(spare, MCFastFile::KeptStreamsLeast, MCFastFile::KeptStreamsMost));
        return plan;
    }

    /// <summary>
    /// Port-only: lets go of the frames kept, the least recently used first, until <paramref name="budget"/> fits them or
    /// MCMemoryRoom::TrimmedBytesPerFrame have gone or the next was asked for in the last frame (it and those after it
    /// are drawn, and would only be read again). A frame something else still holds (a texture's picture, asked for once)
    /// leaves the cache too, so its memory goes once that lets go of it, but it frees nothing now: it isn't counted, or
    /// the frames only the cache holds would wait for later frames. A frame whose picture the GPU holds keeps its record
    /// (MCHdArt::ColorsUploaded), and lets go of any colours read again for it; one kept for the mission's end
    /// (Cached::ForMission) keeps both.
    /// </summary>
    /// <returns>The bytes freed.</returns>
    size_t TrimFrames(State& state, size_t budget)
    {
        size_t freed = 0;
        auto next = state.Order.begin();

        while (next != state.Order.end() && freed < MCMemoryRoom::TrimmedBytesPerFrame && state.Bytes > budget)
        {
            const auto oldest = state.Frames.find(*next);

            if (oldest == state.Frames.end())
            {
                next = state.Order.erase(next);
                continue;
            }

            if (oldest->second.LastFrame + 1 >= state.Frame)
            {
                break;
            }

            ++next;

            if (oldest->second.OnGpu)
            {
                freed += oldest->second.Colors.size();
                LetGoColors(state, oldest->second);
                continue;
            }

            if (oldest->second.ForMission)
            {
                continue;
            }

            // The colours are the cache's alone; the record's bytes go with it when the cache's reference is its only one.
            freed += oldest->second.Colors.size();

            if (oldest->second.Frame.use_count() == 1)
            {
                freed += oldest->second.Frame->Bytes();
            }

            Drop(state, oldest->first, oldest->second);
        }

        return freed;
    }

    /// <summary>
    /// Port-only (MCHdArt::MCAskedPackets): counts the folders of the frames the readers dropped since as lost
    /// (FrameFolder::Lost), and those of frames left out of a read ahead for want of room once there's
    /// <paramref name="room"/> for a set's reads, so the packets asked for before are asked for again.
    /// </summary>
    void CountLostFolders(State& state, bool room)
    {
        std::vector<uint32_t> lost;

        {
            ReadAhead& ahead = state.Ahead;
            std::scoped_lock lock(ahead.Lock);
            lost.swap(ahead.LostFolders);

            if (room && !ahead.LeftOutFolders.empty())
            {
                lost.insert(lost.end(), ahead.LeftOutFolders.begin(), ahead.LeftOutFolders.end());
                ahead.LeftOutFolders.clear();
            }
        }

        for (const uint32_t folder : lost)
        {
            if (folder < state.Folders.size())
            {
                ++state.Folders[folder].Lost;
            }
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's give-back): the hold lets go of up to <paramref name="bytes"/>, its runs asked for
    /// least recently first, and reads no more this mission (its room is short), saying so in the frame log.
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
            ahead.Holding.Full = true;
            ahead.Holding.Archives.clear();
        }

        if (MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD hold: gave back {:.1f} MB, {:.1f} MB held",
                                         static_cast<double>(freed) / BytesPerMb,
                                         static_cast<double>(MCFastFile::HeldBytes()) / BytesPerMb));
        }
    }
}

size_t MCHdArt::CacheBudget()
{
    const State& state = TheState();

    if (state.Budget != 0)
    {
        return state.Budget;
    }

    return PlanArt(GetReaderSettings()).FrameBytes;
}

size_t MCHdArt::Frame::AllocatedBytes() const
{
    return MCAllocatedBytes(Colors.data()) + MCAllocatedBytes(Indices.data());
}

void MCHdArt::SetCacheBudget(size_t bytes)
{
    TheState().Budget = bytes;
    Trim();
}

void MCHdArt::SetMaxAheadBytes(size_t bytes)
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    ahead.MaxBytes = bytes != 0 ? bytes : MaxAheadBytes;
}

std::optional<uint64_t> MCHdArt::NextFrame(bool memoryShort)
{
    State& state = TheState();

    // Port-only (SPEC-campaigns.md's "HD"): a change of fan campaign (CAMPAIGNS', behind its fade) finds the packs again,
    // as a change of pack does, before this frame draws anything.
    if (state.CampaignRead.has_value() && *state.CampaignRead != MCFileSystem::CampaignRoot())
    {
        SetPackFolder(state.Folder);
    }

    // Port-only (the Astra review's a8-8): the fan campaign's HDs indexed by a reader from its first frame, and the
    // archives asked ahead meanwhile asked once their index is in.
    if (Active())
    {
        AskCampaignIndex(state);
        AskIndexWaiting(state, false);
    }

    ++state.Frame;
    UpdateGpuFill(state);

    // Port-only (SPEC-memory.md's indices): the frames whose pictures the GPU took a while ago let go of their indices,
    // but those of folders code on the CPU reads.
    std::erase_if(state.Uploaded,
                  [&state](const std::pair<FrameKey, uint64_t>& uploaded)
                  {
                      if (uploaded.second + IndicesKeptFrames > state.Frame)
                      {
                          return false;
                      }

                      const auto found = state.Frames.find(uploaded.first);

                      if (found != state.Frames.end() && found->second.OnGpu && found->second.Frame != nullptr &&
                          !state.Folders.at(uploaded.first.Folder).IndicesRead &&
                          !(state.KeepMarkedIndices && found->second.Frame->Marked))
                      {
                          LetGoIndices(state, found->second);
                      }

                      return true;
                  });

    // Port-only (SPEC-memory.md's ledger): the frames kept, those let go that live on, and those read ahead, as the
    // frame starts.
    state.Ledger.Set({.Payload = static_cast<int64_t>(state.Bytes - state.ColorBytes),
                      .Allocated = static_cast<int64_t>(state.AllocatedBytes - state.ColorAllocatedBytes)});
    state.ColorsLedger.Set({.Payload = static_cast<int64_t>(state.ColorBytes),
                            .Allocated = static_cast<int64_t>(state.ColorAllocatedBytes)});
    MCMemoryLedger::MCFigures letGo;
    std::erase_if(state.LetGo,
                  [&letGo](const LetGoFrame& frame)
                  {
                      if (frame.Frame.expired())
                      {
                          return true;
                      }

                      letGo.Payload += frame.Figures.Payload;
                      letGo.Allocated += frame.Figures.Allocated;
                      return false;
                  });
    state.LetGoLedger.Set(letGo);

    {
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        ahead.Ledger.SetBytes(ahead.Bytes + ahead.PictureBytes);
    }

    if (Tracing())
    {
        Trace& trace = TheTrace();
        std::scoped_lock lock(trace.Lock);
        trace.Out << std::format("F\t{}\t{}\n", TraceNow(trace), state.Frame);
    }

    // Port-only (SPEC-memory.md's plan): the art's room shared out for this frame, each holder past its share giving back
    // MCMemoryRoom::TrimmedBytesPerFrame at most: the frames' colours read ahead first, then (the renderer) the pictures
    // past the working set, then the hold.
    //
    // While the system says memory is short (SPEC-memory.md's "When the system says memory is short"), the hold's fill
    // stops first, the GPU's with it, then the frames kept go whatever the budget, then, when they've no more to give this
    // frame, the hold, whatever -hdhold says.
    if (memoryShort)
    {
        StopFilling();
        StopGpuFill(state);
    }

    const ArtPlan plan = PlanArt(GetReaderSettings());
    MCFastFile::KeepStreamsUpTo(memoryShort ? MCFastFile::KeptStreamsLeast : plan.KeptStreams);
    const size_t budget = memoryShort ? 0 : (state.Budget != 0 ? state.Budget : plan.FrameBytes);
    const size_t freed = state.Bytes > budget ? TrimFrames(state, budget) : 0;
    const size_t left = MCMemoryRoom::TrimmedBytesPerFrame - std::min(freed, MCMemoryRoom::TrimmedBytesPerFrame);
    CountLostFolders(state, budget / SetsAheadBudgetShare > state.Bytes);
    const size_t holdOver = memoryShort ? left : std::min(static_cast<size_t>(plan.HoldOver), left);

    if (holdOver > 0)
    {
        GiveBackHold(holdOver);
    }

    return plan.PictureBytes;
}

size_t MCHdArt::CachedBytes()
{
    return TheState().Bytes;
}

std::span<const uint8_t> MCHdArt::ColorsOf(const Frame& frame)
{
    State& state = TheState();
    const auto numbered = frame.Colors.empty() ? state.ById.find(frame.Id) : state.ById.end();

    if (numbered == state.ById.end())
    {
        return frame.Colors;
    }

    const FrameKey key = numbered->second;
    Cached& cached = state.Frames.at(key);

    // Let go of whole since (and the GPU's picture with it): read again, as a first draw reads it.
    if (cached.Frame == nullptr)
    {
        Cache(key, frame.OriginalWidth(), frame.OriginalHeight());
    }
    else if (cached.Colors.empty())
    {
        // The most recently used, so the trim after keeps it.
        state.Order.splice(state.Order.end(), state.Order, cached.InOrder);
        ReadColorsAgain(state, key, cached);
        Trim();
    }

    return cached.Colors;
}

void MCHdArt::ColorsUploaded(const Frame& frame)
{
    State& state = TheState();
    const auto numbered = frame.Colors.empty() ? state.ById.find(frame.Id) : state.ById.end();

    if (numbered == state.ById.end())
    {
        return;
    }

    if (const auto found = state.Frames.find(numbered->second);
        found != state.Frames.end() && found->second.Frame != nullptr)
    {
        found->second.OnGpu = true;
        LetGoColors(state, found->second);
        state.Uploaded.emplace_back(numbered->second, state.Frame);
    }
}

void MCHdArt::PictureDropped(uint64_t id)
{
    State& state = TheState();

    if (const auto numbered = state.ById.find(id); numbered != state.ById.end())
    {
        if (const auto found = state.Frames.find(numbered->second); found != state.Frames.end())
        {
            Cached& cached = found->second;
            cached.OnGpu = false;

            // Port-only (MCHdArt::FillGpu): a picture the GPU let go of held the frame's only colours, drawn or not (the
            // fill's, put up before its frame was drawn; a draw's, its colours let go once up): the frame goes whole, so the
            // readers read it ahead again as they read any frame to come, its appearance near the view asking for its
            // packet again (Drop). Kept as a record, its next draw would read it on the game's thread (a 4 GB card panning
            // back to what it let go). A draw holds a mission's frame only while it runs; a texture's record
            // (MCVulkanRenderer's TextureState::Hd) is read whole again by ColorsOf, as its colours alone were.
            if (cached.Frame != nullptr && cached.Colors.empty())
            {
                Drop(state, numbered->second, cached);
            }
        }
    }
}

size_t MCHdArt::ColorsReadAgain()
{
    return TheState().ColorsReadAgain;
}

std::span<const uint8_t> MCHdArt::IndicesOf(const Frame& frame, MCIndicesUse use)
{
    // The cache holds the record until its next trim.
    const std::shared_ptr<const Frame> record = IndexedRecord(frame, use);
    return record != nullptr ? std::span<const uint8_t>(record->Indices) : frame.Indices;
}

size_t MCHdArt::IndicesReadAgain()
{
    return TheState().IndicesReadAgain;
}

void MCHdArt::KeepIndices(bool marked)
{
    TheState().KeepMarkedIndices = marked;
}
