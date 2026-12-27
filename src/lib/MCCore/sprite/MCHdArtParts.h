#pragma once

// Port-only: HD art's own parts (sprite/MCHdArt.h is its public face), shared by its sources, MCHdArt*.cpp, each a job:
// the types they all hold, the state, and the functions of each that another calls. No other code includes this. A
// function's note is where it's defined.

#include "sprite/MCHdArt.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFastFile.h"
#include "lib/MCOptionalRef.h"
#include "lib/MCZstd.h"
#include "main/MCGameContext.h"
#include "platform/MCAddressKey.h"
#include "platform/MCMemoryLedger.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCSharpLines.h"
#include "platform/MCThreadPriority.h"
#include "platform/MCUploadSlots.h"
#include "sprite/MCInBetween.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace MCHdArtParts
{
    /// <summary>The ground tiles' relief maps (MCHdArt::FindTerrainRelief).</summary>
    inline constexpr std::string_view ReliefFolder = "relief";
    /// <summary>The pack's folder of shape tables loaded outside the sprite, crater and icon files, each named by its hash.</summary>
    inline constexpr std::string_view ShapeFolder = "shapes";
    /// <summary>The pack's folder of pictures (the menus' and logistics' art), each named by its hash.</summary>
    inline constexpr std::string_view PictureFolder = "menus";
    /// <summary>
    /// Port-only: the pack's folder of the briefing maps and their tactical maps, pictures named as the menus' are, kept
    /// apart (<c>maps.hda</c>) so that the menus' archive holds only what the screens show (MCHdArt.h).
    /// </summary>
    inline constexpr std::string_view MapFolder = "maps";
    /// <summary>The folders a picture is looked for in, in order.</summary>
    inline constexpr std::array<std::string_view, 2> PictureFolders = {PictureFolder, MapFolder};
    /// <summary>
    /// The pack's settings (MCHdArt::WritePackFile): a FIT file, as prefs.cfg, with a block of the pack format and the
    /// game's sprite files it was made from.
    /// </summary>
    inline constexpr std::string_view PackFile = "pack.cfg";
    inline constexpr std::string_view PackBlock = "HDArtPack";
    inline constexpr std::string_view PackFormatKey = "Format";
    inline constexpr std::string_view PackSpritesKey = "Sprites";
    /// <summary>
    /// The latest pack format this code reads (2: SPEC-pack-v2.md's, its archives' tables found by keys; 1 today's): a
    /// pack of a later one is left out whole.
    /// </summary>
    inline constexpr int32_t PackFormat = 2;
    /// <summary>An archive's extension: <c>X.hda</c> holds what folder <c>X</c> would (MCHdArt.h).</summary>
    inline constexpr std::string_view ArchiveExtension = ".hda";
    inline constexpr char ArchiveSeparator = '\\';

    /// <summary>The most bytes of frames read ahead and not taken yet (the oldest dropped past it).</summary>
    inline constexpr size_t MaxAheadBytes = 32u * 1024u * 1024u;
    /// <summary>
    /// Port-only: the sets (a screen's pictures, MCHdArt::ReadPicturesAhead; a mech's packets near the view,
    /// MCHdArt::ReadPacketAhead) are read ahead while they and the frames kept would take at most the cache's budget over
    /// this: those read ahead are kept as drawn ones are, and mustn't push those out.
    /// </summary>
    inline constexpr size_t SetsAheadBudgetShare = 2;

    /// <summary>An open archive, and the first folders of its entries' names (upper-cased).</summary>
    struct MCHdArchive
    {
        /// <summary>Shared, so the files kept open (KeepOpen) can tell an archive that's gone.</summary>
        std::shared_ptr<MCFastFile> File;
        std::unordered_set<std::string> Folders;
        /// <summary>Port-only: its file's path (the HD trace names it: MCHdArt::OpenTrace).</summary>
        std::filesystem::path Path;
        /// <summary>
        /// Port-only: the numbered frames each of its folders holds (ArchivedFrames), by the start of their entries'
        /// names (upper-cased, as Find compares them): one past the highest frame number, not an in-between's or a turn
        /// middle's; found as it opens.
        /// </summary>
        std::unordered_map<std::string, int32_t> FrameCounts;
        /// <summary>
        /// Port-only (SPEC-memory.md's fill): the stored bytes the hold keeps of it (HoldsArchive; 0: none), counted as it
        /// opens, since every ask hands the hold its archives again (QueueHold).
        /// </summary>
        uint64_t HoldBytes = 0;
    };

    /// <summary>
    /// Port-only: a folder's path as the folders and archives found are kept by (State::FolderIndices,
    /// State::Archives): its text, normalized (one separator, the system's), so hashed: a mech coming into view asks for
    /// hundreds of packets' folders in a frame, and a map of paths compares them part by part.
    /// </summary>
    using PathKey = std::filesystem::path::string_type;

    /// <summary>The 64-bit FNV-1a hash's start and prime (TerrainTileName, MCHdArt::PictureHash).</summary>
    inline constexpr uint64_t FnvOffset = 0xcbf29ce484222325ull;
    inline constexpr uint64_t FnvPrime = 0x100000001b3ull;
    /// <summary>Where a frame key's folder goes in its hash: above any frame number and in-between step.</summary>
    inline constexpr int FolderHashShift = 40;
    /// <summary>
    /// Where a numbered frame's key holds the step of its in-between (MCInBetween; 0: the frame itself), above the
    /// frame's number (the bits below).
    /// </summary>
    inline constexpr int InBetweenNameShift = 32;
    inline constexpr uint64_t FrameNumberMask = (uint64_t{1} << InBetweenNameShift) - 1;
    /// <summary>A loose frame's pictures' extension, as the generator writes them.</summary>
    inline constexpr std::string_view PngExtension = ".png";
    /// <summary>A frame file's extension (MCHdArt::EncodeHdf), and what it may be at most.</summary>
    inline constexpr std::string_view HdfExtension = ".hdf";
    inline constexpr size_t MaxHdfBytes = 64u * 1024u * 1024u;

    /// <summary>How a folder of the pack names its frames: by number (a mech part's), or by a hash in hex (the ground's).</summary>
    enum class Naming : uint8_t
    {
        Number,
        Hash,
    };

    /// <summary>A folder of the pack frames are looked up in, and whether it is a folder of frame files (not looked yet: none).</summary>
    struct FrameFolder
    {
        std::filesystem::path Path;
        Naming Names = Naming::Number;
        std::optional<bool> Loose;
        /// <summary>
        /// Port-only (SPEC-campaigns.md's "HD"): the pack it lies in (the pack in use's folder, or a fan campaign's HD
        /// folder searched before it), the furthest up its archive is looked for; and whether it stands for art the
        /// campaign's package changed that its HD hasn't made (MCHdArt's unmade list): it then has no frames, and the
        /// original's pixels draw.
        /// </summary>
        std::filesystem::path Root;
        bool Unmade = false;
        /// <summary>
        /// Port-only (the Astra review's a8-8): whether it was found in a fan campaign's HD by their index (FolderAt), so
        /// not looked for again on the disk (AttachTo).
        /// </summary>
        bool Indexed = false;
        /// <summary>Whether its frames are objects', whose baked shadows are marked (MCHdArt::MarkBakedShadows).</summary>
        bool BakedShadows = false;
        /// <summary>
        /// Port-only (SPEC-memory.md's indices): whether code on the CPU read its frames' indices (MCHdArt::IndicesOf:
        /// HD lighting's glows and outlines, the weather's measures, braking's stops, the ground's overlays, a menu
        /// picture's keyed test), so they keep them once the GPU has their pictures; others' go.
        /// </summary>
        bool IndicesRead = false;

        /// <summary>An archive holding a folder's frames, and the start of their entries' names in it.</summary>
        struct InArchive
        {
            std::shared_ptr<MCHdArchive> Archive;
            std::string Prefix;
            /// <summary>
            /// Port-only (ArchivedFrames): its numbered frames, counted once: a version 2 archive's by their keys, a
            /// thousand looks, which each ask again would repeat.
            /// </summary>
            std::optional<int32_t> Frames = std::nullopt;
        };

        /// <summary>The archive its frames are in (found once: ArchiveOf; none there: null).</summary>
        std::optional<InArchive> Archived;
        /// <summary>
        /// Port-only (MCHdArt::MCAskedPackets): how many times a numbered folder lost frames: dropped from the cache (Drop:
        /// trimmed, or their pictures let go by the GPU) or from what the readers read ahead (Hold), or left out of a read
        /// ahead for want of room (ExpandAsks). A packet asked for before is asked for again. The game's thread's.
        /// </summary>
        uint64_t Lost = 0;
    };

    /// <summary>
    /// A frame: its folder (an index into State::Folders) and its name there (a number or a hash). Numbers, so the lookup
    /// each draw makes hashes two integers rather than comparing paths part by part.
    /// </summary>
    struct FrameKey
    {
        uint32_t Folder = 0;
        uint64_t Name = 0;

        bool operator==(const FrameKey&) const = default;
    };

    struct FrameKeyHash
    {
        size_t operator()(const FrameKey& key) const
        {
            return std::hash<uint64_t>{}(key.Name ^ (static_cast<uint64_t>(key.Folder) << FolderHashShift));
        }
    };

    /// <summary>
    /// A shape table the pack has frames for, what keeps it (its MCShape, or a crater manager's token: the table is that
    /// owner's while it lives), and their folder (an index into State::Folders).
    /// </summary>
    struct Sequence
    {
        std::weak_ptr<const void> Owner;
        uint32_t Folder = 0;
        /// <summary>Whether its frames keep their own edges (MCHdArt::KeepsFrameEdges).</summary>
        bool KeepsEdges = false;
        /// <summary>Port-only: whether the table is a stripped one, without rows (MCShape::Stripped).</summary>
        bool Stripped = false;
    };

    /// <summary>
    /// Port-only (the ledger): a frame the cache let go of while something else held it, and its figures then.
    /// </summary>
    struct LetGoFrame
    {
        std::weak_ptr<const MCHdArt::Frame> Frame;
        MCMemoryLedger::MCFigures Figures;
    };

    /// <summary>
    /// A frame read (null: the pack has none, it is unusable, or it was dropped), its place in State::Order, and its Id,
    /// kept when it is dropped so that it is read again with the same one (the GPU's copy stays good for it). Port-only:
    /// the frame (State::Frame) it was last asked for in, which MCHdArt::NextFrame never lets it go in or after.
    /// </summary>
    struct Cached
    {
        std::shared_ptr<const MCHdArt::Frame> Frame;
        std::list<FrameKey>::iterator InOrder;
        bool Looked = false;
        uint64_t Id = 0;
        /// <summary>
        /// Port-only: kept as read ahead (MCHdArt::KeepReadAhead) and not drawn yet: its first draw checks it against the
        /// size it asks for and hands the reading thread the frames drawn after it, as a first draw that reads it does.
        /// </summary>
        bool Undrawn = false;
        uint64_t LastFrame = 0;
        /// <summary>
        /// Port-only (SPEC-memory.md's one copy of a frame's colours): its colours, which Frame (its record) leaves out,
        /// held until the GPU has its picture (MCHdArt::ColorsUploaded); empty after, until they're read again.
        /// </summary>
        std::vector<uint8_t> Colors;
        /// <summary>
        /// Port-only: the GPU holds its picture (from MCHdArt::ColorsUploaded to MCHdArt::PictureDropped), so its record
        /// is never let go of: a draw of it reads nothing.
        /// </summary>
        bool OnGpu = false;
        /// <summary>
        /// Port-only (SPEC-memory.md's cache budget): kept for the mission's end (MCHdArt::KeepForMission), its record and
        /// colours never let go of, as a frame on the GPU keeps its record, until the hold lets go
        /// (MCHdArt::LetGoHold) or the pack changes.
        /// </summary>
        bool ForMission = false;
    };

    /// <summary>
    /// Port-only (unit-cost): the slots a draw's frame is remembered in (<see cref="Remembered"/>): 4096, for the few
    /// hundred tables and frames a 256-unit battle draws in a frame.
    /// </summary>
    inline constexpr int RememberedBits = 12;

    /// <summary>
    /// Port-only (unit-cost): a frame drawn, remembered by its table's address (or, <c>ByHash</c>, its table's hash) and
    /// its number with the sequence it was found by and its record in the cache, so a draw of it again (98% of a
    /// battle's: the same frame of a unit, or of another unit like it, earlier in the frame or in the one before) skips
    /// the looks in the attached tables, the folders and the cache. Good while State::Changes is <c>Changes</c>: no
    /// table has been attached, detached or let go since, nor the cache emptied (a record stays in it till then).
    /// </summary>
    struct Remembered
    {
        uint64_t Table = 0;
        uint64_t Name = 0;
        bool ByHash = false;
        uint64_t Changes = 0;
        MCOptionalRef<const Sequence> Found;
        MCOptionalRef<Cached> Entry;
    };

    /// <summary>
    /// A frame for the reading thread to read: its name, its entry in the follow's archive and that's name, and the size
    /// in original pixels it must have (0 x 0: any; port-only, a picture read ahead's).
    /// </summary>
    struct AheadEntry
    {
        uint64_t Name = 0;
        int32_t Index = 0;
        std::string Entry;
        int32_t Width = 0;
        int32_t Height = 0;
    };

    /// <summary>
    /// Port-only (SPEC-first-use.md): the kinds of reads, in the order the readers take them: what a load waits for, then
    /// the frames drawn next (a first draw's followers and its neighbours'), then the few a gesture to come starts on
    /// (MCHdArt::ReadAs::Starts), then what the camera's surroundings draw soon (a unit's packets now and next:
    /// MCHdArt::ReadAs::Soon), then the sets read ahead (a screen's pictures, the objects near the view), which go as far
    /// as MCHdArt::ReaderSettings::SetReads lets them; then the first steps the player's units may take whichever way
    /// they're sent, asked with the opening view (MCHdArt::ReadAs::Opening): they may never be drawn, so they take the
    /// readers the rest leave, and the load doesn't wait for them; then, when nothing else waits, the hold's
    /// (MCHdArt::StartHold), HoldReadsAtOnce at a time. Port-only: beside the hold, the mission's fill on the GPU
    /// (MCHdArt::FillGpu), GpuReadsAtOnce at a time, whose frames go into the upload slots.
    /// </summary>
    enum class AheadKind : uint8_t
    {
        Load,
        Next,
        Starts,
        Soon,
        Set,
        FirstSteps,
        Hold,
        Gpu,
    };

    inline constexpr size_t AheadKinds = 8;

    /// <summary>Port-only: the bytes a fill's reader takes of the slots at a time (its frames put in them in turn).</summary>
    inline constexpr size_t FillLeaseBytes = size_t{8} << 20;

    /// <summary>Port-only: the bytes in a MB, as the frame log's notes of the hold count them.</summary>
    inline constexpr double BytesPerMb = 1024.0 * 1024.0;

    /// <summary>
    /// Port-only (HD art): a numbered folder's frame drawn the first time, whose next ones the reading thread reads: its
    /// key, its shape table's frame count, and copies of what its folder says (the folder may go while it reads): its
    /// archive, its entries' start there, and whether its frames' baked shadows are marked.
    /// </summary>
    struct Follow
    {
        FrameKey Key;
        int32_t Frames = 0;
        std::shared_ptr<MCHdArchive> Archive;
        std::string Prefix;
        bool BakedShadows = false;
        /// <summary>
        /// Port-only: the frames to read, when given (pictures read ahead: MCHdArt::ReadPicturesAhead, Key's folder's),
        /// in place of those drawn after Key's; they go to ReadAhead::Pictures, not Ready.
        /// </summary>
        std::vector<AheadEntry> Entries;
        /// <summary>
        /// Port-only: whether to read Key's own frame (its steps from the first), not those drawn after it: a neighbour's
        /// in a turn (MCHdArt::SetNeighbours).
        /// </summary>
        bool Itself = false;
        /// <summary>Port-only: the kind of reads its frames are (Next, unless its Entries are given).</summary>
        AheadKind Kind = AheadKind::Next;
    };

    /// <summary>
    /// Port-only: a frame for a reader to read: the follow it is of (its folder, archive, kind; shared by its frames'
    /// reads, without their entries) and its entry.
    /// </summary>
    struct AheadRead
    {
        std::shared_ptr<const Follow> From;
        AheadEntry Entry;
    };

    /// <summary>Port-only: a reader's handle on an archive's file, kept for the next read of it (ReadAhead::Idle).</summary>
    struct ReaderHandle
    {
        std::shared_ptr<MCHdArchive> Archive;
        MCDiskFile File;
    };

    /// <summary>
    /// A read waiting (ReadAhead::Waiting): the read, the kind it was asked as, and its place in its archive's index
    /// (ReadAhead::ByOffset).
    /// </summary>
    struct WaitingRead
    {
        AheadRead Read;
        AheadKind Kind = AheadKind::Set;
        std::multimap<int64_t, uint64_t>::iterator Place;
    };

    /// <summary>
    /// A span of an archive a reader reads now (ReadAhead::SpansRead; ReadRun): its archive, its bytes, the pack's
    /// generation it was taken in, and the reads asked for since whose entries lie in it, each with the kind it was asked
    /// as, for it to serve from the same bytes (JoinRead).
    /// </summary>
    struct SpanRead
    {
        /// <summary>A reference, compared by owner (the reader pins the archive while it reads).</summary>
        std::weak_ptr<const MCHdArchive> Archive;
        uint64_t Start = 0;
        uint64_t End = 0;
        uint64_t Generation = 0;
        /// <summary>
        /// Port-only: ReadAhead::GpuLeaves as it was taken: left since, the pictures it unpacks are dropped (ReadRun), so no
        /// read for the GPU joins it.
        /// </summary>
        uint64_t GpuLeaves = 0;
        std::vector<std::pair<AheadKind, AheadRead>> Joined;
    };

    /// <summary>A frame read ahead (numbered when the game's thread takes it), and its place in ReadAhead::Order.</summary>
    struct ReadyFrame
    {
        std::shared_ptr<MCHdArt::Frame> Frame;
        std::list<FrameKey>::iterator InOrder;
    };

    /// <summary>
    /// Port-only (MCHdArt::OpenArchivesAhead): an archive for a reader to open: the folders ArchiveOf looks in for it,
    /// nearest first (each looked in until one has an archive), and the pack's generation it was asked in.
    /// </summary>
    struct ArchiveOpen
    {
        std::vector<std::filesystem::path> Folders;
        uint64_t Generation = 0;
        /// <summary>The pack's dictionaries, as the game's thread read them (PackDictionaries).</summary>
        std::shared_ptr<const MCZstd::Dictionaries> Dictionaries;
    };

    /// <summary>
    /// Port-only (MCHdArt::OpenArchivesAhead): an archive a reader opened for the game's thread to take (or why it
    /// couldn't), and the hold's generation (HoldQueue::Generation) its folder was last asked for in: only that hold's
    /// takes it (QueueHold, MCHdArt::StartHold), never a later mission's (a briefing left with its opens in flight).
    /// </summary>
    struct OpenedArchive
    {
        std::expected<std::shared_ptr<MCHdArchive>, std::string> Archive;
        uint64_t HoldGeneration = 0;
    };

    /// <summary>
    /// Port-only (the Astra review's a8-8): a fan campaign's HD as a reader indexed it (IndexHd), for FolderAt to look in
    /// rather than the disk: each folder in it, and each archive in it, opened (or why it couldn't be), by the folder it
    /// stands for; both relative to it, as UnmadeKey keys them; and why its listing stopped, if it did.
    /// </summary>
    struct CampaignHdIndex
    {
        std::unordered_set<std::string> Folders;
        std::unordered_map<std::string, std::expected<std::shared_ptr<MCHdArchive>, std::string>> Archives;
        std::string Stopped;
    };

    /// <summary>
    /// Port-only (the Astra review's a8-8): a fan campaign's HDs for a reader to index (IndexCampaign): each of
    /// State::CampaignLayers' (none for one without), the pack's dictionaries as the game's thread read them, and the
    /// pack's generation it was asked in.
    /// </summary>
    struct CampaignIndexAsk
    {
        std::vector<std::optional<std::filesystem::path>> Hds;
        std::shared_ptr<const MCZstd::Dictionaries> Dictionaries;
        uint64_t Generation = 0;
    };

    /// <summary>
    /// Port-only (AskAhead): a frame asked for ahead, for a reader to look for in its folder's archive with its
    /// in-betweens (Steps) and a legs packet's turn middles: its folder's follow in its batch (AskBatch::Follows), its
    /// name, the shape size a picture is asked for at (0 x 0 with Steps: a numbered frame's, any), and whether its
    /// folder's frames are named by a hash.
    /// </summary>
    struct AheadAsk
    {
        uint32_t From = 0;
        uint64_t Name = 0;
        int32_t Width = 0;
        int32_t Height = 0;
        bool Steps = false;
        bool TurnMiddles = false;
        bool Hashed = false;
    };

    /// <summary>
    /// Port-only (AskAhead): frames asked for ahead as reads of one kind, at most Room bytes of them, which a reader makes
    /// reads (ExpandAsks), not the game's thread: a unit's packets are hundreds of frames and in-betweens, each a look in
    /// its archive. Each folder's follow once (its archive, its entries' start, its shadows, the kind), and the pack's
    /// generation they were asked in.
    /// </summary>
    struct AskBatch
    {
        std::vector<std::shared_ptr<const Follow>> Follows;
        std::vector<AheadAsk> Asks;
        AheadKind Kind = AheadKind::Set;
        size_t Room = 0;
        uint64_t Generation = 0;
    };

    /// <summary>
    /// Port-only (MCHdArt::StartHold): an archive for the hold to read, and the pieces of it to keep, in the order they
    /// lie: the ground's frames asked for by name (HoldGround: terrain.hda's, relief.hda's and overlays.hda's, whose own
    /// pieces the hold keeps none of, as they hold every map's); none for the pieces the archive keeps
    /// (MCFastFile::HoldPiece::Kept).
    /// </summary>
    struct HoldItem
    {
        std::shared_ptr<MCHdArchive> Archive;
        std::vector<uint32_t> Pieces;
    };

    /// <summary>
    /// Port-only (MCHdArt::StartHold, SPEC-pack-v2.md's Memory): the hold: whether it holds now (a mission's, until let
    /// go), the archives it reads in turn (each it keeps any of once while it holds, MCHdArchive::HoldBytes: Queued; the
    /// ground's pieces by name once each, PiecesQueued), the first one's next piece to look at (an index into its Pieces
    /// when it names them), its generation (a run read across a let-go keeps nothing), how many reads it made, and when it
    /// began.
    /// </summary>
    struct HoldQueue
    {
        bool On = false;
        std::deque<HoldItem> Archives;
        std::unordered_set<std::shared_ptr<MCHdArchive>> Queued;
        /// <summary>
        /// Port-only (MCHdArt::FillGpu): every archive handed it while it holds, kept or not (Full, none of it kept), and
        /// their frames' bytes unpacked (UnpackedKept): the mission's whole size on the GPU (UpdateGpuFill).
        /// </summary>
        std::unordered_set<std::shared_ptr<MCHdArchive>> Handed;
        uint64_t HandedGpuBytes = 0;
        std::unordered_map<std::shared_ptr<MCHdArchive>, std::unordered_set<uint32_t>> PiecesQueued;
        /// <summary>Port-only (MCHdArt::Manifest): each archive queued, whole or its pieces, once, in turn.</summary>
        std::vector<std::shared_ptr<MCHdArchive>> Taken;
        /// <summary>
        /// Port-only (SPEC-memory.md's ground, HoldGround): the ground's frames asked for by name while their archives
        /// open, by the archive's path (KeyOfPath), queued as it opens (QueueHold).
        /// </summary>
        std::unordered_map<PathKey, std::vector<uint64_t>> GroundAsked;
        /// <summary>
        /// Port-only (SPEC-memory.md's "The GPU from the briefing"): the pieces queued by name (PiecesQueued: the
        /// ground's), unpacked: the ground's share of the GPU until the load puts it up (UpdateGpuFill).
        /// </summary>
        uint64_t GroundGpuBytes = 0;
        uint32_t NextStream = 0;
        uint64_t Generation = 0;
        size_t Reads = 0;
        std::chrono::steady_clock::time_point Began;
        /// <summary>
        /// Port-only (SPEC-memory.md's fill): the bytes of the pieces it keeps of the archives queued, and those read, for
        /// the loading bar (MCHdArt::FillShare).
        /// </summary>
        uint64_t QueuedBytes = 0;
        uint64_t ReadBytes = 0;
        /// <summary>Port-only: the bytes of the hold's runs being read now (HoldRun), which the room counts as held.</summary>
        uint64_t InFlightBytes = 0;
        /// <summary>
        /// Port-only (SPEC-memory.md's fill, as much as fits): the hold has met its room (MCHdArt::HoldRoom), gave some
        /// back, or memory is low: it reads no more until there's room (ReadOnWithRoom).
        /// </summary>
        bool Full = false;
        /// <summary>Port-only: with room again there's some to read past Archives: a run given back, or not kept.</summary>
        bool Missing = false;
        /// <summary>Port-only: it has read on since (ReadOnWithRoom): in play, in runs of MCHdArt::BriefingRunBytes.</summary>
        bool InPlay = false;
        /// <summary>
        /// Port-only: a mission's load fills (MCHdArt::StartLoadFill to MCHdArt::FinishLoadFill): the hold's reads go
        /// several at once, as the readers are free, rather than HoldReadsAtOnce.
        /// </summary>
        bool Loading = false;
        /// <summary>
        /// Port-only (SPEC-memory.md's "From the briefing"): the mission the hold holds for since its briefing
        /// (MCHdArt::StartBriefingHold), which that mission's load keeps (MCHdArt::HoldsFor); empty when it holds for a
        /// load alone.
        /// </summary>
        std::string Mission;
        /// <summary>
        /// Port-only: the hold reads behind a briefing's screens (MCHdArt::StartBriefingHold to MCHdArt::StartLoadFill),
        /// in runs of MCHdArt::BriefingRunBytes, so a screen's read waits behind one for little.
        /// </summary>
        bool Briefing = false;
        /// <summary>
        /// Port-only (MCHdArt::LoadBarPercent): the most of the loading bar shown since the load began: the fill's share
        /// falls as the load hands the hold more archives, and the bar never goes back.
        /// </summary>
        int32_t BarShown = 0;
    };

    /// <summary>
    /// Port-only (MCHdArt::FillGpu): a frame of the mission's fill a reader put in the upload slots: its record (its
    /// colours left out), and where its picture's bytes lie.
    /// </summary>
    struct StagedRead
    {
        std::shared_ptr<MCHdArt::Frame> Frame;
        MCHdArt::StagedPicture Picture;
    };

    /// <summary>
    /// Port-only (HD art): what the game's thread and the readers share, under Lock. The game's thread hands them each
    /// numbered frame it draws the first time (Follows) and the sets to read ahead (Reads), and takes what they read when
    /// a frame is first drawn; the readers read the frames drawn after each follow, and the sets, those the game's thread
    /// hasn't looked at (Known), several at once (SPEC-first-use.md).
    /// </summary>
    struct ReadAhead
    {
        std::mutex Lock;
        /// <summary>Told of every frame read ahead, follow ended, handle given back and change of what was found.</summary>
        std::condition_variable_any Changed;
        /// <summary>The first draws whose followers aren't in Reads yet: a reader makes them reads, in turn.</summary>
        std::deque<Follow> Follows;
        /// <summary>
        /// The frames to read, by kind (AheadKind), each kind's in the order they were asked for: their numbers in Waiting
        /// (a number no longer there was read with a neighbour, or dropped).
        /// </summary>
        std::array<std::deque<uint64_t>, AheadKinds> Reads;
        /// <summary>
        /// The reads waiting, by number (the next given ReadNumbers), how many of each kind, and each archive's by its
        /// entries' offsets, so a reader finds a read's neighbours waiting to read with it (TakeRun) without looking
        /// through them all.
        /// </summary>
        std::unordered_map<uint64_t, WaitingRead> Waiting;
        std::array<size_t, AheadKinds> WaitingOfKind{};
        std::unordered_map<std::shared_ptr<MCHdArchive>, std::multimap<int64_t, uint64_t>> ByOffset;
        uint64_t ReadNumbers = 0;
        /// <summary>Port-only, for the tests: the readers take no reads (MCHdArt::HoldReads).</summary>
        bool Held = false;
        /// <summary>
        /// Port-only, for the tests: the readers hold each run they take before reading it (MCHdArt::HoldTakenRuns), and
        /// how many hold one now.
        /// </summary>
        bool RunsHeld = false;
        size_t RunsHolding = 0;
        /// <summary>
        /// The spans of the archives the readers read now, each with the reads asked for meanwhile whose entries lie in it,
        /// which it serves too (JoinRead): an entry asked while its stream is read waits on that read rather than read it
        /// again; and how many of those reads wait on one, by kind.
        /// </summary>
        std::list<SpanRead> SpansRead;
        std::array<size_t, AheadKinds> JoinedOfKind{};
        /// <summary>How many of each kind the readers read now.</summary>
        std::array<size_t, AheadKinds> InFlight{};
        /// <summary>
        /// The frames the game's thread has looked at (kept, missing from the pack, unusable, or being read by it), which
        /// the reading thread leaves alone.
        /// </summary>
        std::unordered_set<FrameKey, FrameKeyHash> Known;
        /// <summary>
        /// The frames the readers read now: the game's thread waits for one rather than read it too; port-only, those of
        /// the fill's among them (MCHdArt::FillGpu: a run of another kind's may read one, and the fill's another's).
        /// </summary>
        std::unordered_set<FrameKey, FrameKeyHash> Reading;
        std::unordered_set<FrameKey, FrameKeyHash> GpuReading;
        /// <summary>The frames read ahead, the oldest first in Order, and their bytes.</summary>
        std::unordered_map<FrameKey, ReadyFrame, FrameKeyHash> Ready;
        std::list<FrameKey> Order;
        size_t Bytes = 0;
        /// <summary>The most bytes Ready holds: MaxAheadBytes, unless a test set less (MCHdArt::SetMaxAheadBytes).</summary>
        size_t MaxBytes = MaxAheadBytes;
        /// <summary>
        /// Port-only (MCHdArt::MCAskedPackets): the folders of frames read ahead and dropped before the game's thread kept
        /// them (Hold), and of those left out of a read ahead for want of room (ExpandAsks), which the game's thread counts
        /// as lost (FrameFolder::Lost; the left out once there's room again: CountLostFolders).
        /// </summary>
        std::vector<uint32_t> LostFolders;
        std::unordered_set<uint32_t> LeftOutFolders;
        /// <summary>
        /// Port-only: the pictures read ahead (Follow::Entries), kept apart from Ready (MCHdArt::ReadPicturesAhead
        /// bounds them, not MaxAheadBytes) until the game's thread keeps them (MCHdArt::KeepReadAhead) or a draw
        /// takes one; and those asked for and not read yet.
        /// </summary>
        std::unordered_map<FrameKey, std::shared_ptr<MCHdArt::Frame>, FrameKeyHash> Pictures;
        std::unordered_set<FrameKey, FrameKeyHash> PicturesAsked;
        /// <summary>Port-only: the bytes of Pictures' frames.</summary>
        size_t PictureBytes = 0;
        /// <summary>Port-only: Ready's and Pictures' bytes in the ledger, set each frame (MCHdArt::NextFrame).</summary>
        MCMemoryLedger::MCShare Ledger{MCMemoryLedger::MCHolder::HdReadAhead};
        /// <summary>Counts the times what was found was forgotten (the pack set): a read begun before is dropped.</summary>
        uint64_t Generation = 0;
        /// <summary>How many readers work on a follow or a read now.</summary>
        size_t Working = 0;
        /// <summary>Port-only: how many frames they have read as a neighbour's in a turn (Follow::Itself).</summary>
        size_t NeighbourReads = 0;
        /// <summary>How many reads of the archives they have made (a read of neighbouring entries is one).</summary>
        size_t ArchiveReads = 0;
        /// <summary>
        /// The readers' handles on the archives' files not reading now, the most recently given back first (at most
        /// IdleHandlesPerReader for each reader), and how many are reading: ForgetAhead closes the first and waits for the
        /// rest, as the pack's files may go once another is set.
        /// </summary>
        std::list<ReaderHandle> Idle;
        size_t Borrowed = 0;
        /// <summary>How the readers read (MCHdArt::SetReaderSettings), and the game's thread's priority as they started.</summary>
        MCHdArt::ReaderSettings Settings;
        /// <summary>
        /// Port-only: Settings' MovesAhead, read without the lock (MCHdArt::MovesAheadOn: each mech's read-ahead each
        /// frame).
        /// </summary>
        std::atomic<bool> MovesAhead{true};
        MCThreadPriority GamePriority;
        /// <summary>
        /// Port-only (MCHdArt::OpenArchivesAhead): the archives to open, ahead of everything else (a read needs its
        /// archive's directory); the folders the game's thread waits on while their archives are opened (each open's, not
        /// in Opened yet), each with the hold's generation it was last asked for in (OpenedArchive's); and those opened,
        /// until it takes them (ArchiveFor), by the folder each stands for.
        /// </summary>
        std::deque<ArchiveOpen> Opens;
        std::map<std::filesystem::path, uint64_t> Opening;
        std::map<std::filesystem::path, OpenedArchive> Opened;
        /// <summary>Port-only, for the tests: the readers take no opens, nor a fan campaign's HD's index (MCHdArt::HoldOpens).</summary>
        bool OpensHeld = false;
        /// <summary>
        /// Port-only (the Astra review's a8-8): the fan campaign's HDs to index, ahead of everything else
        /// (AskCampaignIndex), and their index once a reader has built it, each layer's, until the game's thread takes it
        /// (CampaignIndexOf).
        /// </summary>
        std::optional<CampaignIndexAsk> IndexAsk;
        std::optional<std::vector<CampaignHdIndex>> Indexed;
        /// <summary>
        /// Port-only (AskAhead): the frames asked for ahead, not made reads yet, in turn; and how many of those batches,
        /// with one a reader is making reads of, are a load's (MCHdArt::WaitForLoadReads waits for them too).
        /// </summary>
        std::deque<AskBatch> Asks;
        size_t LoadAsks = 0;
        /// <summary>Port-only: the hold (MCHdArt::StartHold).</summary>
        HoldQueue Holding;
        /// <summary>
        /// Port-only (MCHdArt::FillGpu): the upload slots the mission's fill puts its pictures in (none: no fill), and
        /// whether the GPU takes BC7; the pictures put there, by frame, the soonest first in StagedOrder (a key no longer
        /// in Staged a draw took), for the game's thread to take (MCHdArt::TakeStagedPictures); how many of the fill's
        /// asks aren't made reads yet; the reads it made, and the frames put in the slots.
        /// </summary>
        std::shared_ptr<MCUploadSlots> Slots;
        bool Bc7 = false;
        std::unordered_map<FrameKey, StagedRead, FrameKeyHash> Staged;
        std::deque<FrameKey> StagedOrder;
        size_t GpuAsks = 0;
        uint64_t GpuReads = 0;
        uint64_t GpuStaged = 0;
        /// <summary>
        /// Port-only (DropGpuReads): how many times the fill was left. A reader making reads of the fill's asks
        /// (ExpandAsks) or reading its frames (ReadRun) since before the last leave stops, its pictures dropped (20 Nov, the
        /// A10: 2x missions 22 and 24, left at the reading after they entered, went up whole in play from the ask a reader
        /// was making reads of).
        /// </summary>
        uint64_t GpuLeaves = 0;
        /// <summary>
        /// Port-only: a read of the fill in a reader's hands at its last leave (DropGpuReads) may not have ended yet: the
        /// fill asks for nothing until it has (UpdateGpuFill).
        /// </summary>
        bool GpuLeaving = false;
        /// <summary>
        /// Port-only: a fill reader's room, at least this (a frame that found the slots full needed it), and what stops
        /// its wait for it (StopGpuRoomWaits): the fill dropped, the read-ahead forgotten, or other work for the readers.
        /// </summary>
        size_t GpuRoomNeed = 0;
        std::stop_source GpuRoomStop;
        /// <summary>Port-only: the readers stopped for good (MCHdArt::StopReaders, the quit's): none start again.</summary>
        bool Stopped = false;
        /// <summary>The readers, started with the first follow or set; last, so they stop before the rest goes.</summary>
        std::vector<std::jthread> Readers;
    };

    /// <summary>Port-only (MCHdArt::ReadMenuSetAhead): an entry of the menus' archive, its name and unpacked bytes.</summary>
    struct MenuSetEntry
    {
        std::string Name;
        size_t Bytes = 0;
    };

    /// <summary>Port-only (MCHdArt::GroundOnGpu): where a load's ground is, for the fill on the GPU.</summary>
    enum class GroundState : uint8_t
    {
        /// <summary>From a load's start until its ground goes up.</summary>
        Waiting,
        /// <summary>Up, the room noted before it went up (the card is read again for the next frame's).</summary>
        ReadingCard,
        /// <summary>In the room the card gives the pictures (or no load is under way).</summary>
        InRoom,
    };

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD", ReadCampaign): a fan campaign's package's own art, or that of a package it
    /// sits on ("Over other packages"): its HD folder when it has one, the pack's folders of art its package changed (its
    /// UnmadeFile, lower case, '/' between folders), each standing for those below it, and whether it lists them (has an
    /// UnmadeFile, if empty).
    /// </summary>
    struct CampaignLayer
    {
        std::optional<std::filesystem::path> Hd;
        std::set<std::string> Unmade;
        bool Listed = false;
    };

    /// <summary>
    /// Port-only: what a read of a map's own HD picture off the game's thread found (MCHdArt::NoteMapPicture): the
    /// frame, or what is wrong with its file (none: no file); or left to the game's thread, where MCFile must read the
    /// file itself (MCFilesAhead::ReadOnAnyThread's none).
    /// </summary>
    struct MapPictureRead
    {
        std::optional<std::expected<MCHdArt::Frame, std::string>> Read;
        bool LeftHere = false;
    };

    /// <summary>
    /// Port-only: a map's own HD picture being read off the game's thread: its file, the game whose files it reads
    /// (held here too, and let go of after the read's end, so the read never lets go of a game last), and the read's
    /// result.
    /// </summary>
    struct MapPictureReading
    {
        std::string File;
        std::shared_ptr<MCGameContext> Context;
        std::future<MapPictureRead> Result;
    };

    struct State
    {
        /// <summary>The folder set (empty: the default), and whether the folder in use exists (unknown: not looked).</summary>
        std::filesystem::path Folder;
        std::optional<bool> FolderExists;
        /// <summary>
        /// Port-only (SPEC-campaigns.md's "HD", ReadCampaign): the fan campaign's package the campaign's art was found for
        /// (MCFileSystem::CampaignRoot then; none: not looked yet), its art and that of each package it sits on, top
        /// down (its HD lies over theirs), the fan campaigns' shared HD (the pictures and maps several add-on packages
        /// share: the install's Campaigns/HD) when there is one, and the pack's for the packages installed by default
        /// (their shared pictures and maps, PackCampaignsFolder's, looked for whether or not one plays) when it has it.
        /// </summary>
        std::optional<std::filesystem::path> CampaignRead;
        std::vector<CampaignLayer> CampaignLayers;
        std::optional<std::filesystem::path> SharedHd;
        std::optional<std::filesystem::path> PackCampaignsHd;
        /// <summary>
        /// Port-only (the Astra review's a8-8): whether the readers were asked to index the fan campaign's HDs
        /// (AskCampaignIndex), their index once taken (CampaignIndexOf: CampaignLayers' each), which FolderAt looks in,
        /// and the pack's folders whose archives were asked ahead before it was in (AskArchiveOpens), asked once it is
        /// (AskIndexWaiting).
        /// </summary>
        bool IndexAsked = false;
        std::optional<std::vector<CampaignHdIndex>> CampaignIndex;
        std::vector<std::filesystem::path> IndexWaitingOpens;
        /// <summary>The pack's sharp.hda, once looked for (MCHdArt::SharpArchive).</summary>
        std::optional<std::optional<std::filesystem::path>> Sharp;
        /// <summary>
        /// The tables attached. Port-only (unit-cost): State::Drawn holds references to these: whatever assigns, erases
        /// or clears one counts State::Changes.
        /// </summary>
        std::unordered_map<MCAddressKey, Sequence> Sequences;
        size_t Attached = 0;
        /// <summary>
        /// Port-only (unit-cost): counts each change that can end a remembered draw (Remembered): a table attached,
        /// detached or let go, the cache emptied. From 1, so an empty slot never matches.
        /// </summary>
        uint64_t Changes = 1;
        /// <summary>The folders frames were looked up in, and each one's index there.</summary>
        std::vector<FrameFolder> Folders;
        std::unordered_map<PathKey, uint32_t> FolderIndices;
        /// <summary>
        /// Port-only (FindKeyed): the ground's folders' indices (TerrainFolder's, ReliefFolder's, OverlayFolder's) by
        /// their names: making a folder's path and finding it among the rest for each of hundreds of draws a frame cost a
        /// pan up to 0.9 ms a frame with the overlays' hashing (21 Nov).
        /// </summary>
        std::unordered_map<std::string_view, uint32_t> KeyedFolders;
        /// <summary>
        /// FindShape's folders' indices by their shape table's hash: making a folder's path and finding it among the
        /// folders' cost more, every draw, than finding its frame.
        /// </summary>
        std::unordered_map<uint64_t, uint32_t> ShapeTableFolders;
        /// <summary>
        /// The hashes of the tables MCShapeFile read (NoteShapeLoaded): the guard noted each read from the game's
        /// files where it was read, and those from the pack read nothing of the original's, so ShapeTableFolderIndex
        /// notes neither. Kept across packs: the bytes stay the loaders' whichever pack is drawn.
        /// </summary>
        std::unordered_set<uint64_t> LoadedShapeHashes;
        /// <summary>
        /// Port-only (SPEC-first-use.md: a mission's effects at its load): the hashes NoteShapeLoaded took since the last
        /// MCHdArt::ReadLoadedShapesAhead, in the order read, for it to read their frames ahead.
        /// </summary>
        std::vector<uint64_t> ShapeHashesToRead;
        /// <summary>
        /// Port-only (SPEC-memory.md's "Under the loading bar": the opening view): whether an MCHdArt::MCOpeningViewAsks
        /// lives, and the folders asked for under it as the load's reads (MCHdArt::KeepOpeningView gives their frames).
        /// </summary>
        bool OpeningView = false;
        std::unordered_set<uint32_t> OpeningFolders;
        /// <summary>Port-only, for test runs (-hdbriefinghold off): no hold from the briefing, so it starts at the load.</summary>
        bool BriefingHoldOff = false;
        /// <summary>
        /// Port-only (SPEC-memory.md's "The GPU from the briefing"): no fill on the GPU from the briefing, for test runs
        /// (-hdbriefingfill off); whether the briefing's fill runs (from MCHdArt::StartBriefingHold to the load); the
        /// folders the briefing's hold was handed, each once, in turn (its list's but the ground's, then each mech's as
        /// placed: MCHdArt::HoldMechAhead), their keys in BriefingFillKeys; and how far through them the fill has asked.
        /// </summary>
        bool BriefingFillOff = false;
        bool BriefingFill = false;
        std::vector<std::filesystem::path> BriefingFillFolders;
        std::unordered_set<std::string> BriefingFillKeys;
        size_t BriefingFillAsked = 0;
        /// <summary>
        /// Port-only (SPEC-memory.md's "From the briefing": a mission's list): whether a load's fill runs
        /// (MCHdArt::StartLoadFill to MCHdArt::FinishLoadFill), and the pack's folders it handed the hold meanwhile, each
        /// once, in the order handed (NoteLoadFolder: MCHdArt::LoadFolders), its keys in LoadFolderKeys.
        /// </summary>
        bool RecordingLoad = false;
        std::vector<std::filesystem::path> LoadFolders;
        std::unordered_set<std::string> LoadFolderKeys;
        /// <summary>
        /// Port-only (MCHdArt::Manifest): the players' mechs' folders the hold was handed for its mission
        /// (MCHdArt::HoldMechAhead), each once; whether the players' part is final (the load began); and the manifest's
        /// changes. The game's thread's.
        /// </summary>
        std::vector<std::filesystem::path> ManifestPlayers;
        std::unordered_set<std::string> ManifestPlayerKeys;
        /// <summary>Port-only (MCHdArt::Manifest): the mission's own folders its briefing's hold was handed.</summary>
        std::vector<std::string> ManifestFolders;
        bool ManifestFinal = false;
        uint64_t ManifestGeneration = 0;
        /// <summary>
        /// Port-only (MCHdArt::MechTakenOff): each of ManifestPlayers' folders (by its key there) and how many of the
        /// mechs placed now it's one of (none: every mech it's one of was taken off), and the changes to them; the bytes
        /// of the archives handed that only mechs taken off need (TakenOffBytes), as counted at PlacedCounted's change
        /// with HoldQueue::Handed that size.
        /// </summary>
        struct PlacedFolder
        {
            std::filesystem::path Folder;
            uint32_t Mechs = 0;
        };

        std::unordered_map<std::string, PlacedFolder> PlacedFolders;
        uint64_t PlacedGeneration = 0;
        uint64_t PlacedCounted = 0;
        size_t PlacedHanded = 0;
        uint64_t TakenOffGpuBytes = 0;
        /// <summary>
        /// The frames' records, never erased one by one (Drop empties a record). Port-only (unit-cost): State::Drawn
        /// holds references to these: whatever erases or clears one counts State::Changes.
        /// </summary>
        std::unordered_map<FrameKey, Cached, FrameKeyHash> Frames;
        /// <summary>Port-only (unit-cost): the frames drawn, remembered (Remembered).</summary>
        std::array<Remembered, size_t{1} << RememberedBits> Drawn{};
        /// <summary>The keys of the frames held (those in Frames with one), least recently used first.</summary>
        std::list<FrameKey> Order;
        /// <summary>
        /// The last number given a frame (MCHdArt::NewFrameId). Port-only (the WIP 15 review): atomic, as the operation
        /// video opens on a menus' reader (MCVideoMenu::Prepare) and numbers its frames there while the game's thread
        /// numbers the pictures it reads.
        /// </summary>
        std::atomic<uint64_t> LastId = 0;
        size_t Bytes = 0;
        /// <summary>Port-only (the ledger): what Bytes' frames take, as the allocator rounds their blocks up.</summary>
        size_t AllocatedBytes = 0;
        /// <summary>Port-only: how much of Bytes and AllocatedBytes is the frames' colours (Cached::Colors).</summary>
        size_t ColorBytes = 0;
        size_t ColorAllocatedBytes = 0;
        /// <summary>
        /// Port-only: Bytes and AllocatedBytes in the ledger, set each frame (MCHdArt::NextFrame): the records' and the
        /// colours' apart.
        /// </summary>
        MCMemoryLedger::MCShare Ledger{MCMemoryLedger::MCHolder::HdFrames};
        MCMemoryLedger::MCShare ColorsLedger{MCMemoryLedger::MCHolder::HdColors};
        /// <summary>Port-only: the key of each frame numbered (Cached::Id), for MCHdArt::ColorsOf and the rest.</summary>
        std::unordered_map<uint64_t, FrameKey> ById;
        /// <summary>Port-only (MCHdArt::ColorsReadAgain): the times a frame was read again for its colours.</summary>
        size_t ColorsReadAgain = 0;
        /// <summary>
        /// Port-only (SPEC-memory.md's indices): the frames whose pictures the GPU took (MCHdArt::ColorsUploaded) and the
        /// frame it took each in; IndicesKeptFrames after, each record lets go of its indices unless its folder's are
        /// read on the CPU (FrameFolder::IndicesRead). The times a frame was read again for them (MCHdArt::IndicesOf).
        /// </summary>
        std::vector<std::pair<FrameKey, uint64_t>> Uploaded;
        size_t IndicesReadAgain = 0;
        /// <summary>
        /// Port-only (MCHdArt::FillGpu; SPEC-memory.md's plan, item 2): the mission's fill on the GPU: whether it may run
        /// (from a load's start to its mission's end) and whether the whole mission fits (it fills), the mission's bytes
        /// there (est.: HoldQueue::HandedGpuBytes), the room a card gives the
        /// pictures (MCHdArt::NoteGpuRoom; none on shared memory, planned here); the folders asked for (State::Folders'
        /// indices), those handed in order (FillGpu, then the load's), and how far through each it has asked.
        /// </summary>
        bool GpuFillOn = false;
        bool GpuFits = false;
        /// <summary>
        /// Port-only: whether the mission's whole size is known: from a load's start when a briefing held for it (its
        /// list, the lance as placed), else once the load has made its units (MCHdArt::LoadUnitsMade) or ends.
        /// </summary>
        bool GpuMissionKnown = false;
        /// <summary>
        /// Port-only (MCHdArt::GroundOnGpu): where a load's ground is: not yet up (from the load's start), up with the card
        /// not yet read again since, or in the room the card gives the pictures; the fill enters only once it is.
        /// </summary>
        GroundState GpuGround = GroundState::InRoom;
        /// <summary>
        /// Port-only (PagesShare): how many times their own bytes the HD pictures' pages took, as last measured once a
        /// fill had put a mission up whole (none yet: PagesShareFirst), and whether this load's fill has measured it.
        /// </summary>
        std::optional<double> GpuPagesShare;
        bool GpuPagesMeasured = false;
        uint64_t GpuMissionBytes = 0;
        std::optional<uint64_t> GpuCardRoom;
        std::unordered_set<uint32_t> GpuAsked;
        std::vector<MCHdArt::PacketAhead> GpuOrder;
        size_t GpuOrderAsked = 0;
        size_t LoadFoldersAsked = 0;
        /// <summary>
        /// Port-only (SPEC-memory.md's "The GPU from the briefing": the opening): the held mission's (its list's,
        /// sprite/MCOpeningLists.h, or MCHdArt::SetOpening's), with OpeningGeneration counting its changes; the
        /// mission's own mechs' archives (<c>mechs/legs90/7</c>: SetMissionMechs), which tell the player's from them;
        /// the player's mechs' archives, those placed (in the order placed, as of PlacedGeneration OpeningPlacedAt) and
        /// those the load handed that aren't the mission's (LoadFolders, OpeningLoadScanned of them looked at); the order
        /// built from them (BuildOpening, for OpeningBuiltAt's generation), how far the walk is through it, the bytes
        /// of the folders walked (asked now or before), whether it reached its end, whether it stopped at the opening's
        /// room this frame, and where it last stopped as the frame log noted it; those it asked for (State::Folders'
        /// indices, in GpuAsked too) and each folder's bytes unpacked as counted (FolderGpuBytes).
        /// </summary>
        std::vector<MCHdArt::OpeningPacket> Opening;
        std::string OpeningMission;
        uint64_t OpeningGeneration = 0;
        std::unordered_set<std::string> OpeningMissionMechs;
        std::vector<std::string> OpeningLancePlaced;
        uint64_t OpeningPlacedAt = std::numeric_limits<uint64_t>::max();
        std::vector<std::string> OpeningLanceLoaded;
        size_t OpeningLoadScanned = 0;
        std::vector<std::filesystem::path> OpeningOrder;
        uint64_t OpeningBuiltAt = std::numeric_limits<uint64_t>::max();
        size_t OpeningWalked = 0;
        uint64_t OpeningWalkedBytes = 0;
        bool OpeningDone = false;
        bool OpeningAtRoom = false;
        size_t OpeningNotedAt = std::numeric_limits<size_t>::max();
        std::unordered_set<uint32_t> OpeningAsked;
        std::unordered_map<uint32_t, uint64_t> OpeningFolderBytes;
        /// <summary>
        /// Port-only (MCHdArt::FillGpu): the pictures taken up (by the renderer: TakeStagedPictures, TakeStagedPicture)
        /// and their bytes; a draw's taken from the slots (TakeAhead, kept here until the renderer asks for it as it draws
        /// it: MCHdArt::TakeStagedPicture, or DrawnStagedFrames have gone and it goes up as the fill's do), by the frame's
        /// number, with the frame it was taken in; and when the last went up (FinishLoadFill's stall).
        /// </summary>
        uint64_t GpuUp = 0;
        uint64_t GpuUpBytes = 0;
        /// <summary>Port-only: GpuUp and ReadAhead::GpuReads as the last load began (the bar's and its note's share).</summary>
        uint64_t GpuUpAtLoad = 0;
        uint64_t GpuReadsAtLoad = 0;
        std::optional<MCHdArt::StagedPicture> TakenStaged;
        std::unordered_map<uint64_t, std::pair<MCHdArt::StagedPicture, uint64_t>> DrawnStaged;
        std::chrono::steady_clock::time_point GpuUpAt;
        /// <summary>
        /// Port-only (MCHdArt::KeepIndices): whether version 2 frames keep their indices whatever their folder (the
        /// weather shown, which measures every unit's frames as they're drawn).
        /// </summary>
        bool KeepMarkedIndices = false;
        /// <summary>
        /// Port-only (the ledger): the frames the cache let go of while something else held them (a texture's picture,
        /// a draw's), until they go, and their bytes in the ledger, set each frame (MCHdArt::NextFrame).
        /// </summary>
        std::vector<LetGoFrame> LetGo;
        MCMemoryLedger::MCShare LetGoLedger{MCMemoryLedger::MCHolder::HdFramesLetGo};
        /// <summary>The budget set (0: none, the plan's share: MCHdArt::CacheBudget).</summary>
        size_t Budget = 0;
        /// <summary>Port-only: the frames begun (MCHdArt::NextFrame).</summary>
        uint64_t Frame = 0;
        size_t Read = 0;
        /// <summary>How many of those the reading thread read (ReadAhead).</summary>
        size_t TakenAhead = 0;
        /// <summary>Port-only: the readers' reads (ReadAhead::ArchiveReads) the frame log has counted.</summary>
        size_t ReaderReadsLogged = 0;
        /// <summary>Port-only: the archives taken open from the readers (MCHdArt::OpenArchivesAhead).</summary>
        size_t OpenedAhead = 0;
        /// <summary>
        /// Port-only: the times the readers forgot what they read (ReadAhead::Generation's count, the game's thread's
        /// own: MCHdArt::AheadGeneration reads it without their lock).
        /// </summary>
        uint64_t Forgets = 0;
        std::chrono::nanoseconds ReadTime{0};
        /// <summary>The folders whose problems were logged (once each).</summary>
        std::set<std::filesystem::path> Logged;
        /// <summary>The pack's palette.rgb, once read (Looked), and the pack's version.</summary>
        std::optional<std::array<uint8_t, MCHdArt::PaletteBytes>> MadeWith;
        bool PaletteLooked = false;
        uint64_t Version = 1;
        /// <summary>The folder found for the pack when none is set (the user folder's HD, else the game folder's).</summary>
        std::optional<std::filesystem::path> FoundFolder;
        /// <summary>
        /// The pack's pack.cfg, once read: whether its format is one this code reads, the format (1 without the file),
        /// and its sprite files.
        /// </summary>
        bool PackFileLooked = false;
        bool PackFormatReadable = true;
        int32_t PackFormatRead = 1;
        std::optional<std::string> PackSprites;
        /// <summary>The pack's dicts.hdd, once read (DictionariesLooked; null: none, or it can't be read).</summary>
        bool DictionariesLooked = false;
        std::shared_ptr<const MCZstd::Dictionaries> Dictionaries;
        /// <summary>
        /// Port-only (MenuSetOf, the game's thread's): the menus' archive whose entries MenuSet holds, in the order they
        /// lie in it (a version 2 archive's read from its names once, SPEC-pack-v2.md).
        /// </summary>
        std::weak_ptr<const MCHdArchive> MenuSetFrom;
        std::vector<MenuSetEntry> MenuSet;
        /// <summary>This game's sprite files (MCHdArt::SetSpriteFiles; empty: not known yet).</summary>
        std::string SpriteFiles;
        /// <summary>
        /// Whether the pack's sprite files are this game's (MCHdArt::NumberedFolders), once worked out: asked each frame
        /// for every object near the view (MCAppearance::ReadAheadNear). Forgotten when either changes.
        /// </summary>
        std::optional<bool> SpritesMatch;
        /// <summary>
        /// Port-only (ListPack): the pack's folders and archives as found once, the first time the game's thread asks
        /// (IsDirectory, IsArchive), by ListedName: it holds a few dozen folders and about a thousand files, so it is
        /// listed in milliseconds, and nothing the game's thread asks of the pack's layout looks at the disk after.
        /// </summary>
        std::optional<std::unordered_set<std::string>> Listed;
        /// <summary>The archives looked for, by the folder each stands for (null: none there).</summary>
        std::unordered_map<PathKey, std::shared_ptr<MCHdArchive>> Archives;
        /// <summary>
        /// Guards the archives' files kept open (MCFastFile's reads, Release and IsOpen) and the four below: the reading
        /// thread reads through a handle of its own (a file's stream can't be read from two threads), so it holds this
        /// only to count that one, which may close one of these. Never held with ReadAhead::Lock.
        /// </summary>
        std::mutex ArchiveFiles;
        /// <summary>The readers' own handles open (ReadAhead's, reading or kept), counted against MaxOpenArchiveFiles.</summary>
        size_t ReaderFiles = 0;
        /// <summary>How many times the readers have opened handles of their own (MCHdArt::ReaderFilesOpened).</summary>
        size_t ReaderOpens = 0;
        /// <summary>
        /// The archives' files kept open, the most recently read first (at most MaxOpenArchiveFiles), and each one's
        /// place there.
        /// </summary>
        std::list<std::weak_ptr<MCFastFile>> OpenFiles;
        std::map<std::weak_ptr<MCFastFile>, std::list<std::weak_ptr<MCFastFile>>::iterator, std::owner_less<>> OpenAt;
        /// <summary>The shape tables drawn with smooth edges (SetSmoothEdgeTables).</summary>
        std::unordered_set<MCAddressKey> SmoothTables;
        /// <summary>
        /// The shape frames redrawn as line art (SetLineArtFrames): which set each is in, and its parts drawn by hand.
        /// </summary>
        std::map<std::pair<MCAddressKey, int32_t>,
                 std::pair<MCHdArt::LineArtSet, std::vector<MCSharpLines::MCDrawnLoop>>>
            LineArtFrames;
        /// <summary>
        /// The pictures the game made of the pack's (MCHdArt::KeepPicture), and the maps' own HD pictures read
        /// (MCHdArt::NoteMapPicture), by their pixels' hash.
        /// </summary>
        std::unordered_map<uint64_t, std::shared_ptr<const MCHdArt::Frame>> KeptPictures;
        /// <summary>
        /// Port-only: the maps' own HD pictures' files noted (MCHdArt::NoteMapPicture), by their 1998 pictures' hashes:
        /// kept whatever the pack, so that one changed finds them again; one with no file, or a bad one, is dropped.
        /// </summary>
        std::unordered_map<uint64_t, std::string> MapPictureFiles;
        /// <summary>Port-only: the maps' own pictures in KeptPictures, the earliest read first (MostMapPictures).</summary>
        std::deque<uint64_t> MapPicturesKept;
        /// <summary>
        /// Port-only: the maps' own HD pictures being read off the game's thread as they were noted, by their 1998
        /// pictures' hashes (MCHdArt::NoteMapPicture), until the game's thread keeps them (KeepReadAhead) or a draw
        /// does.
        /// </summary>
        std::unordered_map<uint64_t, MapPictureReading> MapPicturesReading;
        /// <summary>Port-only: the frames kept for the mission's end (Cached::ForMission, MCHdArt::KeepForMission).</summary>
        std::vector<FrameKey> ForMission;
        /// <summary>
        /// Port-only: a folder's neighbours in a turn (MCHdArt::SetNeighbours), nearest first, by their indices in
        /// Folders, whose frames the reading thread reads when one of its own is drawn the first time.
        /// </summary>
        std::unordered_map<uint32_t, std::vector<uint32_t>> Neighbours;
        /// <summary>The frames read ahead; last, so its thread stops before the rest it reads goes.</summary>
        ReadAhead Ahead;
    };

    /// <summary>Port-only: where a folder's frames are found (ResolvedFolder).</summary>
    struct ResolvedFrames
    {
        std::filesystem::path Path;
        std::filesystem::path Root;
        bool Unmade = false;
    };

    /// <summary>
    /// The steps a numbered frame's step goes with (sprite/MCInBetween.h): the frame's own and its in-betweens toward
    /// the next frame (an effect's, a walk's), or (HDTurns) a legs frame's turn middle and its in-betweens; or a walk's
    /// in-betweens round its loop's wrap (WrapStep), its turn middle's too. Its members are numbered from the frame's own
    /// (or the turn middle's), 0.
    /// </summary>
    struct StepFamily
    {
        /// <summary>The turn middle's step (TurnStep or TurnMirroredStep); 0: the frame's own.</summary>
        int32_t Turn = 0;
        /// <summary>The member a step is, and how many members there may be.</summary>
        int32_t Member = 0;
        int32_t Members = MaxInBetweenSteps;
        /// <summary>Whether its in-betweens are toward the loop's first frame (WrapStep), not the art's next.</summary>
        bool Wrap = false;

        /// <summary>
        /// The step that names member <paramref name="member"/>: a wrap's member 0 is the frame's own (or its turn
        /// middle), which has no wrap of its own.
        /// </summary>
        int32_t StepOf(int32_t member) const
        {
            const int32_t step = Turn == 0 ? member : TurnBetweenStep(Turn, member);
            return Wrap && member > 0 ? WrapBetweenStep(step) : step;
        }

        /// <summary>The family of the frames after: the art's next frames have their own in-betweens, not a wrap's.</summary>
        StepFamily Unwrapped() const { return {Turn, 0, Members, false}; }
    };

    /// <summary>The digits of the name a hash gives a frame (HashName).</summary>
    inline constexpr size_t HashNameDigits = 16;

    /// <summary>
    /// Port-only (MCHdArt::OpenTrace): the HD trace: its file, its clock's start, whether it's open (tested without the
    /// lock), and the archives it has named, each by a number.
    /// </summary>
    struct Trace
    {
        std::mutex Lock;
        std::ofstream Out;
        std::chrono::steady_clock::time_point Start;
        std::atomic<bool> On = false;
        /// <summary>The archives' numbers, by references compared by owner: an archive made where a freed one was gets
        /// a number of its own.</summary>
        std::map<std::weak_ptr<const MCHdArchive>, size_t, std::owner_less<>> Archives;
        /// <summary>
        /// The pack's folder, which the archives' paths are given from: set by the game's thread (OpenTrace,
        /// SetPackFolder), read by the readers' (TraceArchive), so never MCHdArt::PackFolder's state there.
        /// </summary>
        std::filesystem::path Pack;
    };

    /// <summary>
    /// Port-only (StageForGpu): why a frame of the fill's isn't put in the upload slots: it never can be, or the slots are
    /// full now.
    /// </summary>
    enum class StageMiss
    {
        Never,
        Full,
    };

    /// <summary>Port-only (StageForGpu): why a frame wasn't put in the slots, and the room it needed there.</summary>
    struct StageMissed
    {
        StageMiss Why = StageMiss::Never;
        size_t Need = 0;
    };

    /// <summary>Port-only (SPEC-memory.md's plan): the art's room and its parts now, as the ledger counts them.</summary>
    struct ArtParts
    {
        MCMemoryRoom::MCArtRoom Room;
        /// <summary>The hold's stored bytes (MCFastFile::HeldBytes).</summary>
        uint64_t Held = 0;
        /// <summary>What none of the shares takes back: the kept unpacked streams, what's read ahead, frames let go that live on.</summary>
        uint64_t Rest = 0;
        /// <summary>The kept unpacked streams, of Rest (MCFastFile::KeepStreamsUpTo).</summary>
        uint64_t Kept = 0;
        /// <summary>
        /// The frames' records (never let go of while the GPU holds their pictures) and the colours always kept past them
        /// (ColourFloorBytes, or ScarceColourFloorBytes while memory is scarce).
        /// </summary>
        uint64_t Floor = 0;
        /// <summary>The GPU's HD pictures when they're in the same room (shared memory), else 0.</summary>
        uint64_t Pictures = 0;
        /// <summary>
        /// The pictures' working set, kept before the hold on shared memory (MCMemoryRoom::WorkingSetBytes, or
        /// ScarceWorkingSetBytes while memory is scarce).
        /// </summary>
        uint64_t WorkingSet = 0;
    };

    /// <summary>
    /// A frame to read ahead (AskAhead): its folder (FolderIndex), its key there and its draw's size (0 x 0: any, as
    /// DecodeHdf takes it); or (Steps) a numbered folder's frame with its in-betweens, from the first up to the first its
    /// archive lacks (and with TurnMiddles its turn middles'), of any size (each checked at its first draw, as a
    /// follow's is).
    /// </summary>
    struct FrameAsk
    {
        uint32_t Folder = 0;
        uint64_t Name = 0;
        int32_t Width = 0;
        int32_t Height = 0;
        bool Steps = false;
        /// <summary>With Steps: the frame's turn middles too (a legs packet's: MCInBetween.h's TurnStep), each with its
        /// in-betweens.</summary>
        bool TurnMiddles = false;
    };

    // MCHdArtPack.cpp: the pack
    std::string Upper(std::string_view text);
    PathKey KeyOfPath(const std::filesystem::path& path);
    void LogOnce(const std::filesystem::path& folder, const std::string& problem);
    void TrimOpenFiles(State& state);
    void KeepOpen(const std::shared_ptr<MCFastFile>& file);
    bool IsDirectory(const std::filesystem::path& path);
    std::shared_ptr<const MCZstd::Dictionaries> PackDictionaries();
    std::expected<std::shared_ptr<MCHdArchive>, std::string> OpenArchive(
        const std::filesystem::path& folder, std::shared_ptr<const MCZstd::Dictionaries> dictionaries);
    bool Under(std::string_view folder, std::string_view archive);
    ResolvedFrames KnownFolder(const State& state, const std::filesystem::path& folder);
    const FrameFolder::InArchive& ArchiveOf(FrameFolder& folder);
    int32_t ArchivedFrames(FrameFolder& folder);
    std::vector<std::filesystem::path> TypePackets(const FrameFolder& folder, const std::filesystem::path& name);
    bool HoldsFrame(FrameFolder& folder, std::string_view frame);
    bool HasFolder(const std::filesystem::path& folder, const std::filesystem::path& pack);

    /// <summary>The key of frame <paramref name="frame"/> of a numbered folder, or of its in-between <paramref name="step"/>.</summary>
    inline uint64_t NumberedKey(int32_t frame, int32_t step)
    {
        return static_cast<uint64_t>(static_cast<uint32_t>(frame)) | static_cast<uint64_t>(step) << InBetweenNameShift;
    }

    StepFamily FamilyOf(uint64_t step);
    std::string NumberedName(uint64_t key);
    std::string HashName(uint64_t hash);
    std::optional<uint64_t> HashOfName(std::string_view name);
    bool IsHashName(std::string_view name);
    std::optional<std::filesystem::path> CampaignPackOf(const State& state, const std::filesystem::path& path);
    std::vector<std::filesystem::path> PicturePacks(State& state);
    void IndexCampaign(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, const CampaignIndexAsk& ask);
    bool CampaignHasHd(State& state);
    void AskCampaignIndex(State& state);
    const std::vector<CampaignHdIndex>* CampaignIndexOf(State& state, bool wait);
    uint32_t FolderIndex(const std::filesystem::path& path, Naming names);
    ResolvedFrames ResolvedFolder(State& state, const std::filesystem::path& folder);
    uint32_t PictureFolderOf(uint64_t hash);
    bool SoftwareDraws();

    // MCHdArtFrames.cpp: a frame from its bytes to a picture
    bool FitsFrameFile(const MCFileEntry& entry);
    std::expected<MCHdArt::Frame, std::string> ReadEntry(const std::shared_ptr<MCHdArchive>& from, int32_t index,
                                                         std::string_view name, int32_t width, int32_t height,
                                                         MCOptionalRef<MCDiskFile> own = std::nullopt);
    std::shared_ptr<MCHdArt::Frame> Finished(MCHdArt::Frame&& frame, bool bakedShadows, uint64_t id);
    std::expected<std::shared_ptr<MCHdArt::Frame>, std::string> ReadFrame(const FrameKey& key, int32_t width,
                                                                          int32_t height, uint64_t id);

    // MCHdArt.cpp: what's drawn and kept
    /// <summary>All HD art holds, one for the program, made the first time it's asked for (its static is there).</summary>
    State& TheState();

    void CountLetGo(State& state, const std::shared_ptr<const MCHdArt::Frame>& frame);
    void KeepRead(State& state, const FrameKey& key, Cached& cached, std::shared_ptr<MCHdArt::Frame> frame);
    void Number(State& state, const FrameKey& key, Cached& cached);
    void Drop(State& state, const FrameKey& key, Cached& cached);
    std::shared_ptr<const MCHdArt::Frame> Cache(const FrameKey& key, int32_t width, int32_t height, int32_t frames = 0);
    bool PackReadable();

    // MCHdArtPictures.cpp: the menus' and maps' pictures
    void KeepMapPicturesRead(bool wait = false);

    // MCHdArtReadAhead.cpp: reading ahead
    std::optional<ReaderHandle> BorrowHandle(ReadAhead& ahead, std::unique_lock<std::mutex>& lock,
                                             const std::shared_ptr<MCHdArchive>& archive);
    void GiveBack(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, std::optional<ReaderHandle>&& handle, bool keep,
                  uint64_t generation);
    std::pair<uint32_t, uint32_t> RunSpan(const std::vector<AheadRead>& run);
    void Unasked(ReadAhead& ahead, const AheadRead& read);
    void StopGpuRoomWaits(ReadAhead& ahead);
    bool OpensFor(const ReadAhead& ahead, const std::filesystem::path& path, const std::filesystem::path& pack);
    std::optional<WaitingRead> TakeWaiting(ReadAhead& ahead, uint64_t number);
    void DropEmptyIndex(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive);
    bool HoldPending(const ReadAhead& ahead);
    void WaitWhileRunsHeld(ReadAhead& ahead, std::unique_lock<std::mutex>& lock);
    bool AheadHas(const ReadAhead& ahead, const FrameKey& key);
    void StartReaders(ReadAhead& ahead);

    /// <summary>
    /// Port-only: calls <paramref name="look"/> with the names an ask of numbered <paramref name="frame"/> reads, in order:
    /// the frame and its in-betweens, its loop's wrap's in-betweens, and with <paramref name="turnMiddles"/> each turn
    /// middle with its in-betweens and its wrap's, each run up to the first name <paramref name="look"/> says the archive
    /// lacks (it returns false). ExpandAsks' reads and the opening's bytes (FolderGpuBytes).
    /// </summary>
    template <typename Look> void ForEachStep(int32_t frame, bool turnMiddles, const Look& look)
    {
        for (int32_t step = 0; step < MaxInBetweenSteps && look(NumberedKey(frame, step)); ++step)
        {
        }

        // A walk's loop's wrap (the last frame a tree plays, where its art draws more): its in-betweens toward the first
        // frame, up to the first the archive lacks.
        for (int32_t step = 1; step < LegsInBetweenSteps && look(NumberedKey(frame, WrapBetweenStep(step))); ++step)
        {
        }

        // Each turn middle, then its in-betweens (and its wrap's), up to the first the archive lacks.
        for (const int32_t turn : {TurnStep, TurnMirroredStep})
        {
            for (int32_t step = 0; turnMiddles && step < LegsInBetweenSteps &&
                                   look(NumberedKey(frame, step == 0 ? turn : TurnBetweenStep(turn, step)));
                 ++step)
            {
            }

            for (int32_t step = 1; turnMiddles && step < LegsInBetweenSteps &&
                                   look(NumberedKey(frame, WrapBetweenStep(TurnBetweenStep(turn, step))));
                 ++step)
            {
            }
        }
    }

    void FollowAhead(const FrameKey& key, int32_t frames, bool itself = false);
    void FollowNeighbours(const FrameKey& key, int32_t frames);
    void ForgetAhead();
    std::expected<std::shared_ptr<MCHdArt::Frame>, std::string> ReadOrTake(const FrameKey& key, int32_t width,
                                                                           int32_t height, uint64_t id);
    void AskIndexWaiting(State& state, bool wait);
    void AskAhead(std::span<const FrameAsk> asks, AheadKind kind, size_t room);
    size_t RoomIn(size_t budget);
    AheadKind KindOf(MCHdArt::ReadAs as);
    size_t RoomFor(MCHdArt::ReadAs as);
    std::vector<FrameAsk> PacketAsks(std::span<const MCHdArt::PacketAhead> packets);

    // MCHdArtFill.cpp: the mission's pictures put on the GPU
    double PagesShare(const State& state);

    // MCHdArtHold.cpp: the mission held in memory
    void NoteLoadFolder(const std::filesystem::path& folder);
    void NoteBriefingFillFolders(State& state, std::span<const std::filesystem::path> folders);
    bool TakenOff(const State& state, const std::filesystem::path& folder);
    uint64_t TakenOffBytes(State& state);
    bool HoldsArchive(const MCHdArchive& archive);
    double FillShareOf(const HoldQueue& holding);

    /// <summary><paramref name="from"/> less <paramref name="take"/>, 0 when it takes it all.</summary>
    constexpr uint64_t Less(uint64_t from, uint64_t take)
    {
        return from > take ? from - take : 0;
    }

    ArtParts ArtPartsNow();
    uint64_t HoldShareOf(const ArtParts& parts, uint64_t pictures);
    void HoldRun(ReadAhead& ahead, std::unique_lock<std::mutex>& lock);
    void QueueHold(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive);
    void BeginHolding(HoldQueue& holding);
    void LetGoTakenOff(State& state);
    void StopHolding(ReadAhead& ahead);
    void KeepRead(ReadAhead& ahead, const std::shared_ptr<MCHdArchive>& archive, int32_t first, int32_t last,
                  std::vector<uint8_t>&& stored);
    void GiveBackHold(size_t bytes);
    void ReadOnWithRoom();

    // MCHdArtFill.cpp: the mission's pictures on the GPU
    size_t FillRoomBytes(const MCUploadSlots& slots);
    std::expected<MCHdArt::StagedPicture, StageMissed> StageForGpu(MCUploadSlots& slots,
                                                                   std::shared_ptr<MCUploadSlots::MCLease>& lease,
                                                                   MCHdArt::Frame& frame, bool bc7);
    void DropGpuReads(ReadAhead& ahead);
    std::vector<MCHdArt::OpeningPacket> OpeningOf(std::string_view mission);
    void SetMissionOpening(State& state, std::string_view mission, std::vector<MCHdArt::OpeningPacket> packets,
                           std::span<const std::filesystem::path> folders);
    std::vector<std::filesystem::path> OpeningFolders(const State& state);
    void ClearOpening(State& state);
    void UpdateGpuFill(State& state);
    void StopFilling();
    void StopGpuFill(State& state);

    // MCHdArtDiagnostics.cpp: the trace
    /// <summary>The trace, one for the program, made the first time it's asked for (its static is there).</summary>
    Trace& TheTrace();

    bool Tracing();
    int64_t TraceNow(const Trace& trace);
    void TraceAsked(const AheadRead& read, AheadKind kind);
    void TraceRun(const std::vector<AheadRead>& run, size_t joined, int64_t begun, std::optional<int64_t> read);
    void TraceHold(const std::shared_ptr<MCHdArchive>& archive, int64_t begun, int64_t read, uint64_t offset,
                   uint64_t bytes, size_t streams);
    int64_t TraceTime();
    void TraceUse(const FrameKey& key, std::string_view how, int64_t micros);
}
