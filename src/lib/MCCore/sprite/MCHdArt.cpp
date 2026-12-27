#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCFastFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCOptionalRef.h"
#include "platform/MCAddressKey.h"
#include "platform/MCAllocator.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCMemoryLedger.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCSharpLines.h"
#include "sprite/MCShape.h"
#include "sprite/MCSpriteMath.h"
#include "vfx/MCVfxClip.h"
#include "vfx/MCVfxFunctions.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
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
    /// Port-only (SPEC-memory.md's indices): the frames a frame's record keeps its indices after the GPU took its
    /// picture, so that code on the CPU reading them in the same frame (the weather's measure of a unit just drawn, HD
    /// lighting's glow of an effect) finds them, and its folder keeps its frames' from then on.
    /// </summary>
    constexpr uint64_t IndicesKeptFrames = 2;
    /// <summary>A shape table's header up to its frame count (VfxShapeCount reads it at byte 4).</summary>
    constexpr size_t ShapeCountEnd = 8;
    /// <summary>The frame log's part for a frame's first use (read then, or taken from the reading thread), and its count.</summary>
    constexpr std::string_view FrameLogRead = "hd.read";
    constexpr std::string_view FrameLogReads = "HD frames first used";
    /// <summary>Port-only: the frame log's count of the readers' reads of the archives (MCHdArt::ReaderReads).</summary>
    constexpr std::string_view FrameLogReaderReads = "HD reads by the readers";

    /// <summary>Shapes attached between sweeps of those that are gone.</summary>
    constexpr size_t SweepInterval = 256;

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
    /// <summary>A frame's figures in the ledger: the bytes it keeps, and what they take.</summary>
    MCMemoryLedger::MCFigures FiguresOf(const MCHdArt::Frame& frame)
    {
        return {.Payload = static_cast<int64_t>(frame.Bytes()),
                .Allocated = static_cast<int64_t>(frame.AllocatedBytes())};
    }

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

    /// <summary>
    /// Drops the kept frame <paramref name="key"/> (<paramref name="cached"/>); its entry stays, to be read again (or read
    /// ahead again) with its Id.
    /// </summary>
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
}

namespace
{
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

std::string MCHdArt::TerrainTileName(std::span<const uint8_t> tile)
{
    return HashName(MCGroundArtKey(tile));
}

uint64_t MCHdArt::TerrainTileKey(std::span<const uint8_t> tile)
{
    return MCGroundArtKey(tile);
}

namespace
{
    /// <summary>A ground tile's or overlay's key: the one it carries, else its bytes' hash.</summary>
    uint64_t GroundKeyOf(const MCHdArt::GroundAhead& tile)
    {
        return tile.Key.has_value() ? *tile.Key : MCGroundArtKey(tile.Tile);
    }

    /// <summary>
    /// The frame of <paramref name="folder"/> (TerrainFolder, ReliefFolder or OverlayFolder: State::KeyedFolders keeps
    /// its index) named <paramref name="key"/> (a terrain tile's, an overlay's: MCGroundArtKey of its data), its bounds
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
        return MCHdArt::Active() ? FindKeyed(folder, MCGroundArtKey(data), width, height) : nullptr;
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
    return MCGroundArtKey(table);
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
        /// used first; 0 when -hdhold on forces it, and while the system's memory leaves the art less than the plan
        /// (MCArtRoom::Limited), which it keeps to without giving any back; unless memory is low.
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
    ArtPlan PlanArt(const MCHdArt::ReaderSettings& settings, bool memoryShort = false)
    {
        const ArtParts parts = ArtPartsNow();
        const uint64_t room = parts.Room.Bytes;
        ArtPlan plan;
        plan.FrameBytes =
            static_cast<size_t>(std::max(Less(room, parts.Rest + parts.Held + parts.Pictures), parts.Floor));

        if (parts.Room.Shared)
        {
            plan.PictureBytes = std::max(Less(room, parts.Rest + parts.Held + parts.Floor),
                                         std::min(Less(room, parts.Rest + parts.Floor), parts.WorkingSet));
        }

        if (memoryShort || !(settings.Hold.value_or(false) || parts.Room.Limited))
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
    // While the system says memory is low (SPEC-memory.md's "When the system says memory is short"), the hold's fill stops
    // first, the GPU's with it; then the room itself falls (MCMemoryRoom::ArtRoom), so the frames kept
    // go first and then, when they've no more to give, the hold, whatever -hdhold says. With room again, the hold reads on.
    if (memoryShort)
    {
        StopFilling();
        StopGpuFill(state);
    }
    else
    {
        ReadOnWithRoom();
    }

    const ArtPlan plan = PlanArt(GetReaderSettings(), memoryShort);
    MCFastFile::KeepStreamsUpTo(memoryShort ? MCFastFile::KeptStreamsLeast : plan.KeptStreams);
    const size_t budget = state.Budget != 0 ? state.Budget : plan.FrameBytes;
    const size_t freed = state.Bytes > budget ? TrimFrames(state, budget) : 0;
    const size_t left = MCMemoryRoom::TrimmedBytesPerFrame - std::min(freed, MCMemoryRoom::TrimmedBytesPerFrame);
    CountLostFolders(state, budget / SetsAheadBudgetShare > state.Bytes);
    const size_t holdOver = std::min(static_cast<size_t>(plan.HoldOver), left);

    if (holdOver > 0)
    {
        GiveBackHold(holdOver);
    }

    if (!plan.PictureBytes.has_value())
    {
        return std::nullopt;
    }

    // The room is what their pages take, and the renderer counts the pictures' own bytes: as many of those go as the pages
    // take past the room.
    const MCMemoryLedger::MCFigures pictures = MCMemoryLedger::Of(MCMemoryLedger::MCHolder::GpuHdPictures);
    const uint64_t over = Less(static_cast<uint64_t>(std::max<int64_t>(pictures.Allocated, 0)), *plan.PictureBytes);
    return over == 0 ? *plan.PictureBytes : Less(static_cast<uint64_t>(std::max<int64_t>(pictures.Payload, 0)), over);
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
