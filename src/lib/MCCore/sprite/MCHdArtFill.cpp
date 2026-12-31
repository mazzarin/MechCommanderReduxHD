#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCFastFile.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCMemoryLedger.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCUploadSlots.h"
#include "sprite/MCBc7.h"
#include "sprite/MCOpeningLists.h"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// The mission's pictures put on the GPU (sprite/MCHdArt.h; the workspace's SPEC-memory.md): the opening from the
// briefing on, the whole mission when it fits the card, in what order, the pictures staged in the upload slots and
// taken from them, and the loading bar's share.

using namespace MCHdArtParts;

namespace
{
    /// <summary>Port-only (StageForGpu): a frame's uploads in the slots, its colours and its indices, each aligned.</summary>
    constexpr size_t UploadsPerPicture = 2;
    /// <summary>
    /// Port-only (SPEC-memory.md's "The GPU from the briefing"): the most of a frame the fill's walk over the folders it
    /// takes in may take outside a load, the rest walked in the frames after. A folder's first look takes about 10 us
    /// (its archive found, its index made), and a briefing takes in thousands at once (mission 1's: 3,115, 31 ms walked
    /// in one frame). Under the loading bar it walks them all.
    /// </summary>
    constexpr std::chrono::microseconds FillWalkMostPerFrame{500};
    /// <summary>
    /// Port-only (SPEC-memory.md: "less only the plan's own error"): the whole mission is put on the GPU when it fits with
    /// a tenth to spare, and left there until it no longer fits at all, so the mode doesn't flip as a budget wavers.
    /// </summary>
    constexpr uint64_t FitsMarginDivisor = 10;
    /// <summary>
    /// Port-only (SPEC-memory.md: "the plan's own error, which the ledger measures"): the pages the HD pictures share take
    /// more than the pictures' own bytes (their places packed in shelves, each kind's last page part full): on the A10's
    /// NVIDIA driver, 20 Nov, 1.25-1.48 times them in the ten missions held whole. A mission's frames are counted at this
    /// many times their bytes until the fill has measured its own (PagesMeasuredFromBytes).
    /// </summary>
    constexpr double PagesShareFirst = 1.3;
    /// <summary>
    /// Port-only: the pictures' bytes on the GPU from which, once a fill has put a mission up whole, what their pages take
    /// is measured (a few pages part full make a small set's share no guide). Never part way: the share moves with the
    /// part of the mission going up (20 Nov, the A10: 2x 19's 1.58 near its load's end, 1.29 whole).
    /// </summary>
    constexpr uint64_t PagesMeasuredFromBytes = uint64_t{256} << 20;
    /// <summary>
    /// Port-only (MCHdArt::TakeStagedPicture): the frames a draw's picture taken from the slots waits for the renderer to
    /// ask for it as it draws the frame, before it goes up as the fill's do (MCHdArt::TakeStagedPictures: a frame read for
    /// the CPU alone, whose colours are in the picture alone).
    /// </summary>
    constexpr uint64_t DrawnStagedFrames = 2;
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (MCHdArt::FillGpu): the most of <paramref name="slots"/> the fill may hold at once, in bytes.
    /// </summary>
    size_t FillRoomBytes(const MCUploadSlots& slots)
    {
        return slots.MostFor(MCUploadSlots::MCKind::Fill) * MCUploadSlots::SlotBytes;
    }

    /// <summary>
    /// Port-only (MCHdArt::FillGpu; SPEC-memory.md's "A frame's path": the reader unpacks into its own memory, then copies
    /// the frame into an upload slot): <paramref name="frame"/>'s picture, its colours (decoded for a GPU without BC7)
    /// and indices, put in the slots, in <paramref name="lease"/> while they fit, else a new one if the slots have one
    /// free (never waiting: a reader waits for room before it takes a run, ReadFramesAhead); its colours let go of then.
    /// Why not, the frame left as it is, when it can't be: never (a movie's, or more than the fill may hold), or not now
    /// (the slots full).
    /// </summary>
    std::expected<MCHdArt::StagedPicture, StageMissed> StageForGpu(MCUploadSlots& slots,
                                                                   std::shared_ptr<MCUploadSlots::MCLease>& lease,
                                                                   MCHdArt::Frame& frame, bool bc7)
    {
        if (frame.Format == MCHdArt::ColorFormat::Yuv420)
        {
            return std::unexpected(StageMissed{});
        }

        const bool isBc7 = frame.Format == MCHdArt::ColorFormat::Bc7;
        std::vector<uint8_t> decoded;

        if (isBc7 && !bc7)
        {
            decoded = MCBc7::Decode(frame.Colors, frame.Width, frame.Height);
        }

        const std::span<const uint8_t> colors =
            isBc7 && !bc7 ? std::span<const uint8_t>(decoded) : std::span<const uint8_t>(frame.Colors);
        const std::span<const uint8_t> indices = frame.Indices;
        std::optional<size_t> colorsAt = lease != nullptr ? lease->Place(colors.size()) : std::nullopt;
        std::optional<size_t> indicesAt = colorsAt.has_value() ? lease->Place(indices.size()) : std::nullopt;

        if (!indicesAt.has_value())
        {
            const size_t need = colors.size() + indices.size() + UploadsPerPicture * MCUploadSlots::Alignment;
            const size_t most = FillRoomBytes(slots);

            if (need > most)
            {
                return std::unexpected(StageMissed{StageMiss::Never, need});
            }

            // The lease it doesn't fit let go of first (freed unless pictures in it hold it), its room the new one's.
            lease.reset();
            std::optional<MCUploadSlots::MCLease> taken =
                slots.TryTake(MCUploadSlots::MCKind::Fill, std::max(need, std::min(FillLeaseBytes, most)));

            if (!taken.has_value())
            {
                return std::unexpected(StageMissed{StageMiss::Full, need});
            }

            lease = std::make_shared<MCUploadSlots::MCLease>(std::move(*taken));
            colorsAt = lease->Place(colors.size());
            indicesAt = lease->Place(indices.size());
        }

        std::ranges::copy(colors, lease->At(*colorsAt, colors.size()).begin());
        std::ranges::copy(indices, lease->At(*indicesAt, indices.size()).begin());
        MCHdArt::StagedPicture picture;
        picture.Lease = lease;
        picture.ColorsAt = static_cast<uint32_t>(*colorsAt);
        picture.ColorBytes = static_cast<uint32_t>(colors.size());
        picture.IndicesAt = static_cast<uint32_t>(*indicesAt);
        picture.IndexBytes = static_cast<uint32_t>(indices.size());
        picture.Bc7 = isBc7 && bc7;
        picture.DrawnColors = frame.Marked ? MCHdArt::DrawnColorsOf(indices) : std::bitset<256>{};
        // Its picture is in the slots now: the record keeps no colours (SPEC-memory.md's one copy of a frame's colours).
        frame.Colors = {};
        return picture;
    }
}

namespace
{
    /// <summary>
    /// Port-only (MCHdArt::FinishLoadFill): whether the fill on the GPU has put up all it asked for: no ask or read left,
    /// nothing in the slots the game's thread hasn't taken. Call with ReadAhead::Lock held.
    /// </summary>
    bool GpuReadsDone(const ReadAhead& ahead)
    {
        return ahead.GpuAsks == 0 && ahead.WaitingOfKind[std::to_underlying(AheadKind::Gpu)] == 0 &&
               ahead.InFlight[std::to_underlying(AheadKind::Gpu)] == 0 &&
               ahead.JoinedOfKind[std::to_underlying(AheadKind::Gpu)] == 0 && ahead.GpuReading.empty() &&
               ahead.Staged.empty();
    }

    /// <summary>
    /// Port-only (MCHdArt::FinishLoadFill): whether the fill on the GPU has put up all it was handed: every folder asked
    /// for, and all it asked for up (GpuReadsDone). Call with ReadAhead::Lock held.
    /// </summary>
    bool GpuFillDone(const State& state)
    {
        return state.GpuOrderAsked == state.GpuOrder.size() && state.LoadFoldersAsked == state.LoadFolders.size() &&
               GpuReadsDone(state.Ahead);
    }

    /// <summary>
    /// Port-only (MCHdArt::FinishLoadFill, a mission that doesn't fit whole): whether its opening is up: walked to its end
    /// or its room, and all it asked for up; with no fill on the GPU, none to wait for. Call with ReadAhead::Lock held.
    /// </summary>
    bool OpeningUp(const State& state)
    {
        return !state.GpuFillOn || state.Ahead.Slots == nullptr ||
               ((state.OpeningDone || state.OpeningAtRoom) && GpuReadsDone(state.Ahead));
    }

    /// <summary>
    /// Port-only (SPEC-memory.md: "the plan's own error, which the ledger measures"): how many times their own bytes the HD
    /// pictures take on the GPU, in the pages they share: as last measured (MeasurePagesShare); until the first,
    /// PagesShareFirst.
    /// </summary>
    double PagesShare(const State& state)
    {
        return state.GpuPagesShare.value_or(PagesShareFirst);
    }

    /// <summary>
    /// Port-only (PagesShare): once this load's fill has put its mission up whole, what the pictures' pages take: the
    /// ledger's allocations over the pictures' bytes, once PagesMeasuredFromBytes of them are there, kept for the next
    /// mission's. Never under 1; once a load. Call with ReadAhead::Lock held.
    /// </summary>
    void MeasurePagesShare(State& state)
    {
        if (!state.GpuFits || state.GpuPagesMeasured || state.GpuUp == state.GpuUpAtLoad || !GpuFillDone(state))
        {
            return;
        }

        state.GpuPagesMeasured = true;
        const MCMemoryLedger::MCFigures pictures = MCMemoryLedger::Of(MCMemoryLedger::MCHolder::GpuHdPictures);

        if (pictures.Payload >= static_cast<int64_t>(PagesMeasuredFromBytes))
        {
            state.GpuPagesShare =
                std::max(1.0, static_cast<double>(pictures.Allocated) / static_cast<double>(pictures.Payload));
        }
    }

    /// <summary>
    /// Port-only (the opening): its walk from the start, nothing of it asked: what it asked goes back to the fill's
    /// (GpuAsked), to be asked again (the fill's reads were dropped: DropGpuReads); a frame up already isn't read again.
    /// </summary>
    void RewindOpening(State& state)
    {
        for (const uint32_t index : state.OpeningAsked)
        {
            state.GpuAsked.erase(index);
        }

        state.OpeningAsked.clear();
        state.OpeningWalked = 0;
        state.OpeningWalkedBytes = 0;
        state.OpeningDone = false;
        state.OpeningAtRoom = false;
        state.OpeningNotedAt = std::numeric_limits<size_t>::max();
    }

    /// <summary>
    /// Port-only (MCHdArt::FillGpu): the fill from its first folder again, the opening's too, its reads dropped; what's up
    /// stays, and isn't read again.
    /// </summary>
    void RewindFill(State& state)
    {
        {
            std::scoped_lock lock(state.Ahead.Lock);
            DropGpuReads(state.Ahead);
        }

        state.GpuAsked.clear();
        state.GpuOrderAsked = 0;
        state.BriefingFillAsked = 0;
        state.LoadFoldersAsked = 0;
        RewindOpening(state);
    }

    /// <summary>
    /// Port-only (the opening): the player's mechs' part archives brought up to date: those placed, in the order placed
    /// (as of PlacedGeneration), then those the load handed that aren't the mission's (LoadFolders); a change has the
    /// order built again (BuildOpening).
    /// </summary>
    void UpdateOpeningLance(State& state)
    {
        bool changed = false;
        const auto addTo = [&state](std::vector<std::string>& lance, std::string_view folder)
        {
            std::optional<std::string> archive = MCHdArt::MechPartArchive(folder);

            if (!archive.has_value() || state.OpeningMissionMechs.contains(*archive) ||
                std::ranges::contains(state.OpeningLancePlaced, *archive) ||
                std::ranges::contains(state.OpeningLanceLoaded, *archive))
            {
                return false;
            }

            lance.push_back(std::move(*archive));
            return true;
        };

        if (state.OpeningPlacedAt != state.PlacedGeneration)
        {
            state.OpeningPlacedAt = state.PlacedGeneration;
            std::vector<std::string> placed;
            std::swap(placed, state.OpeningLancePlaced);

            for (const std::filesystem::path& folder : state.ManifestPlayers)
            {
                const std::string key = folder.generic_string();

                if (const auto found = state.PlacedFolders.find(key);
                    found != state.PlacedFolders.end() && found->second.Mechs > 0)
                {
                    addTo(state.OpeningLancePlaced, key);
                }
            }

            changed = changed || placed != state.OpeningLancePlaced;
        }

        for (; state.OpeningLoadScanned < state.LoadFolders.size(); ++state.OpeningLoadScanned)
        {
            changed = addTo(state.OpeningLanceLoaded, state.LoadFolders[state.OpeningLoadScanned].generic_string()) ||
                      changed;
        }

        if (changed)
        {
            state.OpeningBuiltAt = std::numeric_limits<uint64_t>::max();
        }
    }

    /// <summary>
    /// Port-only (the opening): the order it goes up in, built again when the opening or the player's mechs changed
    /// (UpdateOpeningLance): each packet in turn, a folder of the mission's whole, a packet of the player's mechs' as
    /// that of each mech whose part is that PAK's and whose place among them (MCHdArt::OpeningLance's order), counted
    /// round the most places the list's play had of it, is the packet's (every one's, with no place), each folder once;
    /// the walk then from the start (what it asked stays asked).
    /// </summary>
    void BuildOpening(State& state)
    {
        UpdateOpeningLance(state);

        if (state.OpeningBuiltAt == state.OpeningGeneration)
        {
            return;
        }

        state.OpeningBuiltAt = state.OpeningGeneration;
        state.OpeningOrder.clear();
        std::unordered_set<std::string> seen;
        const auto add = [&state, &seen](std::string folder)
        {
            if (seen.insert(folder).second)
            {
                state.OpeningOrder.push_back(MCFileSystem::FromUtf8(folder));
            }
        };

        // Each PAK's places in the list's play: the most its packets name, plus one.
        std::unordered_map<std::string, uint32_t> places;

        for (const MCHdArt::OpeningPacket& packet : state.Opening)
        {
            if (packet.Packet.has_value() && packet.Place.has_value())
            {
                uint32_t& most = places[packet.Folder.generic_string()];
                most = std::max<uint32_t>(most, uint32_t{*packet.Place} + 1);
            }
        }

        for (const MCHdArt::OpeningPacket& packet : state.Opening)
        {
            std::string folder = packet.Folder.generic_string();

            if (!packet.Packet.has_value())
            {
                add(std::move(folder));
                continue;
            }

            const uint32_t most = packet.Place.has_value() ? places.at(folder) : 0;
            uint32_t place = 0;

            for (const std::vector<std::string>* lance : {&state.OpeningLancePlaced, &state.OpeningLanceLoaded})
            {
                for (const std::string& archive : *lance)
                {
                    if (!Under(archive, folder))
                    {
                        continue;
                    }

                    if (!packet.Place.has_value() || place % most == *packet.Place)
                    {
                        add(std::format("{}/{}", archive, *packet.Packet));
                    }

                    ++place;
                }
            }
        }

        state.OpeningWalked = 0;
        state.OpeningWalkedBytes = 0;
        state.OpeningDone = false;
        state.OpeningAtRoom = false;
        state.OpeningNotedAt = std::numeric_limits<size_t>::max();
    }

    /// <summary>
    /// Port-only (the opening): the bytes the frames of the folder <paramref name="index"/> take unpacked, as an ask of it
    /// whole reads them (each frame's entries: ForEachStep, with its turn middles), counted once
    /// (State::OpeningFolderBytes). Its archive found already (the fill's look).
    /// </summary>
    uint64_t FolderGpuBytes(State& state, uint32_t index)
    {
        if (const auto counted = state.OpeningFolderBytes.find(index); counted != state.OpeningFolderBytes.end())
        {
            return counted->second;
        }

        FrameFolder& folder = state.Folders.at(index);
        const int32_t frames = ArchivedFrames(folder);
        const FrameFolder::InArchive& archived = ArchiveOf(folder);
        uint64_t bytes = 0;

        if (archived.Archive != nullptr)
        {
            const MCFastFile& file = *archived.Archive->File;

            for (int32_t frame = 0; frame < frames; ++frame)
            {
                ForEachStep(frame, true,
                            [&](uint64_t name)
                            {
                                const std::optional<int32_t> entry =
                                    file.Find(archived.Prefix + NumberedName(name) + std::string(HdfExtension));

                                if (entry.has_value())
                                {
                                    bytes += static_cast<uint64_t>(std::max<int64_t>(file.EntryAt(*entry).RealSize, 0));
                                }

                                return entry.has_value();
                            });
            }
        }

        state.OpeningFolderBytes.emplace(index, bytes);
        return bytes;
    }

    /// <summary>
    /// Port-only (the opening): the most of it on the GPU where the whole mission doesn't fit, at its pages' share: a
    /// quarter of <paramref name="room"/> (the pictures' room) up to MCHdArt::OpeningMostBytes.
    /// </summary>
    uint64_t OpeningRoom(uint64_t room)
    {
        return std::min(MCHdArt::OpeningMostBytes, room / MCHdArt::OpeningRoomShare);
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only: drops the fill's reads waiting, its asks not made reads yet and the pictures it put in the slots that
    /// the game's thread hasn't taken (their slots free as they go). Call with ReadAhead::Lock held.
    /// </summary>
    void DropGpuReads(ReadAhead& ahead)
    {
        std::deque<uint64_t>& queue = ahead.Reads[std::to_underlying(AheadKind::Gpu)];

        for (const uint64_t number : queue)
        {
            if (std::optional<WaitingRead> read = TakeWaiting(ahead, number); read.has_value())
            {
                Unasked(ahead, read->Read);
                DropEmptyIndex(ahead, read->Read.From->Archive);
            }
        }

        queue.clear();
        ++ahead.GpuLeaves;
        ahead.GpuLeaving = !ahead.GpuReading.empty();
        const size_t asks = static_cast<size_t>(
            std::erase_if(ahead.Asks, [](const AskBatch& batch) { return batch.Kind == AheadKind::Gpu; }));
        ahead.GpuAsks -= std::min(ahead.GpuAsks, asks);
        ahead.Staged.clear();
        ahead.StagedOrder.clear();
        ahead.GpuRoomNeed = 0;
        StopGpuRoomWaits(ahead);
    }

    /// <summary>
    /// Port-only (the opening): <paramref name="mission"/>'s opening as sprite/MCOpeningLists.h lists it, else (a match's
    /// map, a mod's mission) the player's mechs' packets most missions draw first (MCOpeningLists::AnyMission).
    /// </summary>
    std::vector<MCHdArt::OpeningPacket> OpeningOf(std::string_view mission)
    {
        const auto found =
            std::ranges::find_if(MCOpeningLists::Missions, [mission](const MCOpeningLists::Mission& listed)
                                 { return MCIEquals(listed.Name, mission); });
        const std::span<const MCOpeningLists::Entry> entries =
            found != MCOpeningLists::Missions.end() ? found->Entries : std::span(MCOpeningLists::AnyMission);
        std::vector<MCHdArt::OpeningPacket> packets;
        packets.reserve(entries.size());

        for (const MCOpeningLists::Entry& entry : entries)
        {
            if (entry.Folder >= MCOpeningLists::Folders.size())
            {
                continue;
            }

            packets.push_back(MCHdArt::OpeningPacket{
                MCFileSystem::FromUtf8(MCOpeningLists::Folders[entry.Folder]),
                entry.Packet == MCOpeningLists::NoPacket ? std::nullopt : std::optional<uint16_t>(entry.Packet),
                entry.Place == MCOpeningLists::AnyPlace ? std::nullopt : std::optional<uint8_t>(entry.Place)});
        }

        return packets;
    }

    /// <summary>
    /// Port-only (the opening): the held mission's: <paramref name="packets"/> and its own mechs' archives, those of
    /// <paramref name="folders"/> (its list's), which tell the player's from them; the order built again.
    /// </summary>
    void SetMissionOpening(State& state, std::string_view mission, std::vector<MCHdArt::OpeningPacket> packets,
                           std::span<const std::filesystem::path> folders)
    {
        state.OpeningMission = std::string(mission);
        state.Opening = std::move(packets);
        state.OpeningMissionMechs.clear();

        for (const std::filesystem::path& folder : folders)
        {
            if (std::optional<std::string> archive = MCHdArt::MechPartArchive(folder.generic_string());
                archive.has_value())
            {
                state.OpeningMissionMechs.insert(std::move(*archive));
            }
        }

        ++state.OpeningGeneration;
    }

    /// <summary>
    /// Port-only (the opening): its folders of the mission's own (whole: no packet), whose archives are opened and held
    /// before the list's (MCHdArt::StartBriefingHold, MCHdArt::StartLoadFill), so it goes up first, and none it names
    /// that the list leaves out is opened on the game's thread.
    /// </summary>
    std::vector<std::filesystem::path> OpeningFolders(const State& state)
    {
        std::vector<std::filesystem::path> folders;

        for (const MCHdArt::OpeningPacket& packet : state.Opening)
        {
            if (!packet.Packet.has_value())
            {
                folders.push_back(packet.Folder);
            }
        }

        return folders;
    }

    /// <summary>Port-only (MCHdArt::LetGoHold, a pack set): no opening, nothing of it asked or counted.</summary>
    void ClearOpening(State& state)
    {
        RewindOpening(state);
        state.Opening.clear();
        state.OpeningMission.clear();
        state.OpeningMissionMechs.clear();
        state.OpeningLancePlaced.clear();
        state.OpeningLanceLoaded.clear();
        state.OpeningLoadScanned = 0;
        state.OpeningPlacedAt = std::numeric_limits<uint64_t>::max();
        state.OpeningOrder.clear();
        state.OpeningFolderBytes.clear();
        ++state.OpeningGeneration;
    }

    /// <summary>
    /// Port-only (MCHdArt::FillGpu; SPEC-memory.md's plan, item 2): whether the whole mission fits on the GPU now (the
    /// frames of every archive handed the hold unpacked, at what their pages take: PagesShare; with the hold beside them on
    /// shared memory), the mode entered with a tenth to spare, never while archives are being opened for the hold (the
    /// mission's size isn't known whole until they're open: its list's, from the briefing or the load's start) nor before
    /// the load's ground is in the card's room (MCHdArt::GroundOnGpu), and left only once it no longer fits (its
    /// reads waiting dropped then: the pictures up stay as the plan's room lets them); while it fits, the folders handed (FillGpu's, then the load's) asked for in order, each once its
    /// archive is held whole (its frames unpacked from memory, not read from the disk again), at once when the hold
    /// keeps no more or doesn't take it. In play no archive is opened for it. The game's thread's (MCHdArt::NextFrame,
    /// MCHdArt::FinishLoadFill).
    /// </summary>
    void UpdateGpuFill(State& state)
    {
        ReadAhead& ahead = state.Ahead;
        const std::filesystem::path pack = MCHdArt::PackFolder();
        uint64_t mission = 0;
        uint64_t handed = 0;
        uint64_t ground = 0;
        bool loading = false;
        bool opening = false;
        bool fillDone = false;

        {
            std::scoped_lock lock(ahead.Lock);
            MeasurePagesShare(state);

            if (!state.GpuFillOn || ahead.Slots == nullptr)
            {
                state.GpuFits = false;
                return;
            }

            handed = ahead.Holding.QueuedBytes;
            loading = ahead.Holding.Loading;
            opening = std::ranges::any_of(ahead.Opening, [&ahead](const auto& open)
                                          { return open.second == ahead.Holding.Generation; });
            // A mech taken off in the mech bay is the mission's no more (MCHdArt::MechTakenOff).
            mission = Less(ahead.Holding.HandedGpuBytes, TakenOffBytes(state));
            ground = ahead.Holding.GroundGpuBytes;
            fillDone = GpuFillDone(state);
        }

        state.GpuMissionBytes = mission;

        // Not decided on part of the mission (one that doesn't fit whole puts only its opening up: below), nor under the
        // load before the room holds its ground. From the briefing the ground is counted ahead (below).
        const bool decide = state.GpuFits ||
                            !(opening || !state.GpuMissionKnown || (loading && state.GpuGround != GroundState::InRoom));

        // The mission's frames at what their pages take. A card's room counts the pictures up at what the card holds for
        // them (MCMemoryRoom::CardRoom), so there only the frames still to go up are counted at the pages' share; the
        // art's room on shared memory leaves the pictures out, so there all of them are.
        const MCMemoryLedger::MCFigures pictures = MCMemoryLedger::Of(MCMemoryLedger::MCHolder::GpuHdPictures);
        const auto picturesUp = static_cast<uint64_t>(std::max<int64_t>(pictures.Payload, 0));
        const double share = PagesShare(state);
        const auto atShare = [share](uint64_t bytes)
        { return static_cast<uint64_t>(static_cast<double>(bytes) * share); };
        // A mission up whole once the load's fill is done: nothing more of it goes up, so what's up is all of it (the
        // estimate counts bytes of its archives the GPU never takes: on the A10 a whole mission's ended 66-175 MB over
        // what went up, and two were counted out in play). Entering counts it all.
        const uint64_t up = std::min(mission, picturesUp);
        // Not a briefing's (SPEC-memory.md's "The GPU from the briefing"): its ground and its load are still to come.
        const bool done = state.GpuFits && !loading && state.GpuGround == GroundState::InRoom && fillDone;
        const uint64_t onCard = done ? up : up + atShare(mission - up);
        const uint64_t inPages = done ? atShare(up) : atShare(mission);
        // Port-only (SPEC-memory.md's "The GPU from the briefing"): the ground before the room holds it (the briefing's,
        // and a load's until it's up), as its pieces held take unpacked, at the pages' share (est.).
        const uint64_t groundAhead = state.GpuGround == GroundState::InRoom ? 0 : atShare(ground);

        // On shared memory the mission and the hold beside it within the art's room past the rest and the floor; on any
        // GPU the mission within the room the renderer's card gives its pictures (MCHdArt::NoteGpuRoom).
        const ArtParts parts = ArtPartsNow();
        constexpr uint64_t Unbounded = std::numeric_limits<uint64_t>::max();
        const uint64_t space =
            parts.Room.Shared ? Less(parts.Room.Bytes, parts.Rest + parts.Floor + groundAhead) : Unbounded;
        // The card's room as last read, never more than what the ledger has on it now: a read before the load's ground
        // was made left it out (the A10: 2478 MB of room at every decision, about 450 MB less at the next read).
        const uint64_t cardRoom =
            std::min(state.GpuCardRoom.value_or(Unbounded),
                     MCMemoryRoom::CardRoomNow(static_cast<uint64_t>(std::max<int64_t>(pictures.Allocated, 0)))
                         .value_or(Unbounded));
        const uint64_t card = cardRoom == Unbounded ? Unbounded : Less(cardRoom, groundAhead);
        const uint64_t held = parts.Room.Shared ? std::max<uint64_t>(parts.Held, handed) : 0;
        const auto within = [&state](uint64_t need, uint64_t room)
        { return state.GpuFits ? need <= room : need + need / FitsMarginDivisor <= room; };

        if (decide)
        {
            const bool fits = mission > 0 && within(inPages + held, space) && within(onCard, card);

            if (fits != state.GpuFits && MCFrameLog::Enabled())
            {
                MCFrameLog::Note(std::format(
                    "HD fill on the GPU: {} ({:.1f} MB for the mission, {:.1f} MB as its pages take it at {:.2f} times "
                    "its bytes, {:.1f} MB held, {:.1f} MB for the ground ahead, {:.1f} MB of room{})",
                    fits ? "the whole mission fits" : "the mission no longer fits",
                    static_cast<double>(mission) / BytesPerMb,
                    static_cast<double>(parts.Room.Shared ? inPages : onCard) / BytesPerMb, share,
                    static_cast<double>(held) / BytesPerMb, static_cast<double>(groundAhead) / BytesPerMb,
                    static_cast<double>(std::min(space - std::min(space, held), card)) / BytesPerMb,
                    state.BriefingFill ? ", from the briefing" : ""));
            }

            // Left, its reads dropped; the opening then walked again within its room, its folders asked again whoever asked
            // them (what's up stays, and isn't read again).
            if (!fits && state.GpuFits)
            {
                RewindFill(state);
            }

            state.GpuFits = fits;
        }

        // Port-only: nothing asked for until the reads in hand as the fill was left (this mission's or the last one's:
        // DropGpuReads) have ended. Each is dropped then (ReadRun), and an ask of its frame before that finds it being
        // read and leaves it out (AheadHas): neither would put it up.
        {
            std::scoped_lock lock(ahead.Lock);
            ahead.GpuLeaving = ahead.GpuLeaving && !ahead.GpuReading.empty();

            if (ahead.GpuLeaving)
            {
                return;
            }
        }

        enum class Next : uint8_t
        {
            Ask,
            Wait,
            Skip,
        };

        const auto look = [&](const std::filesystem::path& folder, uint32_t& index)
        {
            index = FolderIndex(pack / folder, Naming::Number);
            FrameFolder& frames = state.Folders.at(index);

            // A mech's taken off since waits until it's placed again (MCHdArt::MechTakenOff), noted again then.
            if (state.GpuAsked.contains(index) || TakenOff(state, folder))
            {
                return Next::Skip;
            }

            // In play no archive is opened for it. From the briefing (SPEC-memory.md's "The GPU from the briefing") its
            // folders' archives are opened ahead: one a reader opens still is waited for, never opened here.
            if (!frames.Archived.has_value() && !loading)
            {
                if (!state.BriefingFill)
                {
                    return Next::Skip;
                }

                std::scoped_lock lock(ahead.Lock);

                if (OpensFor(ahead, frames.Path, frames.Root))
                {
                    return Next::Wait;
                }
            }

            const std::shared_ptr<MCHdArchive> archive = ArchiveOf(frames).Archive;

            if (archive == nullptr)
            {
                return Next::Skip;
            }

            std::scoped_lock lock(ahead.Lock);
            const HoldQueue& holding = ahead.Holding;
            const bool held =
                !holding.On || holding.Full || !holding.Queued.contains(archive) ||
                std::ranges::find(holding.Archives, archive, &HoldItem::Archive) == holding.Archives.end();
            return held ? Next::Ask : Next::Wait;
        };

        std::vector<MCHdArt::PacketAhead> packets;
        std::vector<std::filesystem::path> typePackets;
        // Each in its order from where it was left (packetAt: its packet at an index), up to the first whose archive the
        // hold reads still, or outside a load to the frame's share (FillWalkMostPerFrame; one folder at least). With
        // types, a folder naming a type (TypePackets) brings its archive's other packets after.
        const auto walkUntil = std::chrono::steady_clock::now() + FillWalkMostPerFrame;
        bool walked = false;
        const auto walk = [&](size_t count, size_t& asked, const auto& packetAt, bool types)
        {
            for (; asked < count; ++asked)
            {
                if (walked && !loading && std::chrono::steady_clock::now() >= walkUntil)
                {
                    return false;
                }

                walked = true;
                const MCHdArt::PacketAhead packet = packetAt(asked);
                uint32_t index = 0;
                const Next next = look(packet.Folder, index);

                if (next == Next::Wait)
                {
                    return false;
                }

                if (types)
                {
                    std::ranges::move(TypePackets(state.Folders.at(index), packet.Folder),
                                      std::back_inserter(typePackets));
                }

                if (next == Next::Ask && state.GpuAsked.insert(index).second)
                {
                    packets.push_back(packet);
                }
            }

            return true;
        };

        // A list of folders, each one's frames whole.
        const auto folderAt = [](std::span<const std::filesystem::path> folders)
        { return [folders](size_t at) { return MCHdArt::PacketAhead{folders[at], std::nullopt, true, 0}; }; };

        // Port-only (SPEC-memory.md's "The GPU from the briefing": the opening, on every card): its folders first, in its
        // order from where it was left, each one's bytes counted as walked, those asked before too, until they'd pass its
        // room at their pages' share (none where the mission fits: all of it goes up), each asked for once; up to the first
        // whose archive the hold reads still, or outside a load to the frame's share. Stopped at its room, it looks again
        // each frame: a room grown (the mission fitting) takes it further.
        const auto walkOpening = [&](uint64_t room)
        {
            state.OpeningAtRoom = false;

            // No pack, no opening to put up. Built again first: a change since it was done walks it again.
            if (pack.empty())
            {
                state.OpeningDone = true;
                return;
            }

            BuildOpening(state);

            if (state.OpeningDone)
            {
                return;
            }

            // Where its walk stops (its end, or its room), noted once there.
            const auto note = [&state, room]
            {
                if (std::exchange(state.OpeningNotedAt, state.OpeningWalked) != state.OpeningWalked &&
                    MCFrameLog::Enabled() && !state.OpeningOrder.empty())
                {
                    MCFrameLog::Note(std::format(
                        "HD fill on the GPU: the opening, {} of its {} folders walked, {:.1f} MB, {} asked ({})",
                        state.OpeningWalked, state.OpeningOrder.size(),
                        static_cast<double>(state.OpeningWalkedBytes) / BytesPerMb, state.OpeningAsked.size(),
                        room == Unbounded ? std::string("the whole mission fits")
                                          : std::format("{:.1f} MB of room", static_cast<double>(room) / BytesPerMb)));
                }
            };

            for (; state.OpeningWalked < state.OpeningOrder.size(); ++state.OpeningWalked)
            {
                if (walked && !loading && std::chrono::steady_clock::now() >= walkUntil)
                {
                    return;
                }

                walked = true;
                const std::filesystem::path& folder = state.OpeningOrder[state.OpeningWalked];
                uint32_t index = FolderIndex(pack / folder, Naming::Number);
                const bool before = state.OpeningAsked.contains(index) || state.GpuAsked.contains(index);
                const Next next = before ? Next::Skip : look(folder, index);

                // An archive the hold reads still waits; one not there, or a mech's taken off, isn't counted.
                if (next == Next::Wait)
                {
                    return;
                }

                if (!before && next == Next::Skip)
                {
                    continue;
                }

                const uint64_t bytes = FolderGpuBytes(state, index);

                if (room != Unbounded && atShare(state.OpeningWalkedBytes + bytes) > room)
                {
                    state.OpeningAtRoom = true;
                    note();
                    return;
                }

                state.OpeningWalkedBytes += bytes;

                if (next == Next::Ask)
                {
                    state.GpuAsked.insert(index);
                    state.OpeningAsked.insert(index);
                    packets.push_back(MCHdArt::PacketAhead{folder, std::nullopt, true, 0});
                }
            }

            state.OpeningDone = true;
            note();
        };

        walkOpening(state.GpuFits ? Unbounded : OpeningRoom(std::min(space, card)));

        // FillGpu's order, then the briefing's folders (SPEC-memory.md's "The GPU from the briefing"), then the load's:
        // the whole mission's, the opening's asked before them each frame (one whose archive is held later doesn't hold
        // them back).
        const auto orderAt = [&state](size_t at) { return state.GpuOrder[at]; };

        if (state.GpuFits && walk(state.GpuOrder.size(), state.GpuOrderAsked, orderAt, false) &&
            walk(state.BriefingFillFolders.size(), state.BriefingFillAsked, folderAt(state.BriefingFillFolders), true))
        {
            walk(state.LoadFolders.size(), state.LoadFoldersAsked, folderAt(state.LoadFolders), false);
        }

        // Walked from the next frame on: the walk's list stays as it was while walked.
        NoteBriefingFillFolders(state, typePackets);

        if (!packets.empty())
        {
            AskAhead(PacketAsks(packets), AheadKind::Gpu, std::numeric_limits<size_t>::max());
        }
    }
}

void MCHdArt::StartLoadFill(std::string_view mission)
{
    if (!Active() || !HoldWanted())
    {
        return;
    }

    // Port-only (MCHdArt::FillGpu): a load no briefing held for opens its mission's list now, as the briefing would have.
    const bool briefed = mission.empty() || HoldsFor(mission);
    State& state = TheState();
    state.LoadFolders.clear();
    state.LoadFolderKeys.clear();
    state.LoadFoldersAsked = 0;

    // Port-only (the opening): the player's mechs the load hands looked for again in this load's folders, its order built
    // again if it had any from the last.
    if (!state.OpeningLanceLoaded.empty())
    {
        state.OpeningLanceLoaded.clear();
        state.OpeningBuiltAt = std::numeric_limits<uint64_t>::max();
    }

    state.OpeningLoadScanned = 0;
    // Port-only (SPEC-memory.md's "The GPU from the briefing"): a fill begun at the briefing goes on, what it put up
    // counted from there.
    const bool fromBriefing = state.BriefingFill;
    state.BriefingFill = false;
    state.GpuFillOn = true;
    state.GpuMissionKnown = briefed;
    state.GpuGround = GroundState::Waiting;

    if (!fromBriefing)
    {
        state.GpuUpAtLoad = state.GpuUp;
        state.GpuPagesMeasured = false;
    }

    // Every player's mechs are in once the load begins (MCHdArt::Manifest).
    state.ManifestFinal = true;
    ++state.ManifestGeneration;

    {
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        HoldQueue& holding = ahead.Holding;

        // A hold already on (its briefing's, MCHdArt::StartBriefingHold; a load begun without the last mission's let go)
        // holds what it holds and takes this load's too, its reads now as many at once as the readers are free; the
        // mechs that don't play let go of first, so one that met its room takes those that do.
        LetGoTakenOff(state);
        BeginHolding(holding);
        holding.Loading = true;
        holding.Briefing = false;
        holding.BarShown = 0;

        if (!fromBriefing)
        {
            state.GpuReadsAtLoad = ahead.GpuReads;
        }

        ahead.Changed.notify_all();
    }

    // Before the load's folders are noted (MCHdArt::LoadFolders, which the lists are worked out from). Port-only (the
    // opening): its list's too, as a briefing's would be (a saved game, a load no briefing held for).
    if (!briefed)
    {
        const std::vector<std::filesystem::path> folders = BriefingFolders(mission);

        if (!mission.empty() && !MCIEquals(state.OpeningMission, mission))
        {
            SetMissionOpening(state, mission, OpeningOf(mission), folders);
        }

        OpenArchivesAhead(OpeningFolders(state));
        OpenArchivesAhead(folders);
    }

    state.RecordingLoad = true;
}

void MCHdArt::FinishLoadFill(const std::function<void()>& shown, bool waitForGpu)
{
    State& state = TheState();
    state.RecordingLoad = false;
    // Port-only (SPEC-memory.md's "Under the loading bar"): when the whole mission fits on the GPU, the bar ends once it's
    // there too, and when it doesn't once its opening is, unless none of it went up for GpuFillStall. The load has handed
    // the hold all it will, and its ground has gone up (MCHdArt::GroundOnGpu) if it has one.
    state.GpuMissionKnown = true;
    state.GpuGround = GroundState::InRoom;
    UpdateGpuFill(state);
    state.GpuUpAt = std::chrono::steady_clock::now();
    ReadAhead& ahead = state.Ahead;
    std::unique_lock lock(ahead.Lock);
    const auto done = [&]
    {
        return !HoldPending(ahead) && ahead.InFlight[std::to_underlying(AheadKind::Hold)] == 0 &&
               (!waitForGpu || (state.GpuFits ? GpuFillDone(state) : OpeningUp(state)) ||
                std::chrono::steady_clock::now() - state.GpuUpAt > GpuFillStall);
    };

    while (ahead.Holding.Loading && !ahead.Changed.wait_for(lock, LoadFillShowEvery, done))
    {
        lock.unlock();
        // The fill's folders asked for as the hold has them (each frame does too: MCHdArt::NextFrame).
        UpdateGpuFill(state);
        shown();
        lock.lock();
    }

    if (ahead.Holding.Loading && state.GpuFits && MCFrameLog::Enabled())
    {
        MCFrameLog::Note(std::format("HD fill on the GPU: the load's end, {} of {} frames up ({:.1f} MB), {:.1f} MB "
                                     "for the mission (est.){}",
                                     state.GpuUp - state.GpuUpAtLoad, ahead.GpuReads - state.GpuReadsAtLoad,
                                     static_cast<double>(state.GpuUpBytes) / BytesPerMb,
                                     static_cast<double>(state.GpuMissionBytes) / BytesPerMb,
                                     GpuFillDone(state) ? "" : ", stalled"));
    }

    if (ahead.Holding.Loading && MCFrameLog::Enabled())
    {
        MCFrameLog::Note(
            std::format("HD fill: the load's end, {:.1f} MB held of {:.1f} MB handed, {:.2f} s after the load began",
                        static_cast<double>(MCFastFile::HeldBytes()) / BytesPerMb,
                        static_cast<double>(ahead.Holding.QueuedBytes) / BytesPerMb,
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - ahead.Holding.Began).count()));
    }

    // Port-only (SPEC-memory.md's "The GPU from the briefing", a match): what's left asked for while the load's archives
    // are its to look up, all held now, or where the mission doesn't fit its opening; in play none is opened for it
    // (UpdateGpuFill).
    if (!waitForGpu && ahead.Holding.Loading &&
        (state.GpuFits ? !GpuFillDone(state) : !(state.OpeningDone || state.OpeningAtRoom)))
    {
        lock.unlock();
        UpdateGpuFill(state);
        lock.lock();
    }

    const bool filled = ahead.Holding.Loading;
    ahead.Holding.Loading = false;
    lock.unlock();

    // The bar shown whole once the fill is done: its last showing while it waited fell short of it.
    if (filled)
    {
        shown();
    }
}

void MCHdArt::LoadUnitsMade()
{
    TheState().GpuMissionKnown = true;
}

void MCHdArt::PicturesOffGpu()
{
    if (State& state = TheState(); state.GpuFillOn)
    {
        RewindFill(state);
    }
}

void MCHdArt::GroundOnGpu()
{
    State& state = TheState();

    if (state.GpuGround == GroundState::Waiting)
    {
        state.GpuGround = GroundState::ReadingCard;
        // The card read again for the next frame's room (MCMemoryRoom's reads are CardReadInterval apart).
        MCMemoryRoom::AskAgain();
    }
}

double MCHdArt::LoadFillShare()
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return FillShareOf(ahead.Holding);
}

int32_t MCHdArt::LoadBarPercent(int32_t progress)
{
    constexpr int32_t Whole = 100;
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    HoldQueue& holding = ahead.Holding;

    if (!holding.Loading)
    {
        return progress;
    }

    const int32_t steps = std::clamp(progress, 0, Whole) * (Whole - LoadFillBarPercent) / Whole;
    // Port-only (MCHdArt::FillGpu): with the whole mission going on the GPU, or its opening, half the stretch is its
    // frames going up.
    const State& state = TheState();
    const uint64_t asked = ahead.GpuReads - state.GpuReadsAtLoad;
    const double gpu =
        asked == 0 ? 0.0
                   : std::min(1.0, static_cast<double>(state.GpuUp - state.GpuUpAtLoad) / static_cast<double>(asked));
    constexpr double GpuFillParts = 2.0;
    const double share =
        state.GpuFits || asked > 0 ? (FillShareOf(holding) + gpu) / GpuFillParts : FillShareOf(holding);
    const int32_t percent = steps + static_cast<int32_t>(share * LoadFillBarPercent);
    holding.BarShown = std::max(holding.BarShown, percent);
    return holding.BarShown;
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (SPEC-memory.md's "When the system says memory is short", its first step): the hold's fill stops before
    /// anything is given back: what's left to read waits until there's room again (ReadOnWithRoom).
    /// </summary>
    void StopFilling()
    {
        ReadAhead& ahead = TheState().Ahead;
        std::scoped_lock lock(ahead.Lock);
        HoldQueue& holding = ahead.Holding;

        if (!holding.On || holding.Full)
        {
            return;
        }

        holding.Full = true;
        ahead.Changed.notify_all();

        if (MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD hold: memory short, the fill stopped at {:.1f} MB held",
                                         static_cast<double>(MCFastFile::HeldBytes()) / BytesPerMb));
        }
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "When the system says memory is short", its first step): the mission's fill on the GPU
    /// stops with the hold's: its reads waiting dropped, and nothing more asked for until the next briefing or load starts
    /// it (MCHdArt::StartBriefingHold, MCHdArt::StartLoadFill); the pictures up stay. Without it the fill went on asking
    /// for the rest of the mission, read from the disk once the hold kept no more. The same for a mission that doesn't fit,
    /// whose opening alone fills (up to OpeningMostBytes): its reads asked go too.
    /// </summary>
    void StopGpuFill(State& state)
    {
        if (!state.GpuFillOn)
        {
            return;
        }

        state.GpuFillOn = false;
        state.GpuFits = false;

        {
            std::scoped_lock lock(state.Ahead.Lock);
            DropGpuReads(state.Ahead);
        }

        if (MCFrameLog::Enabled())
        {
            MCFrameLog::Note(std::format("HD fill on the GPU: memory short, the fill stopped at {:.1f} MB up",
                                         static_cast<double>(state.GpuUpBytes) / BytesPerMb));
        }
    }
}

std::string MCHdArt::OpeningMission()
{
    return TheState().OpeningMission;
}

namespace
{
    /// <summary>The frame log's counts of the fill's pictures taken up, and their KB.</summary>
    constexpr std::string_view FrameLogGpuUp = "HD fill up";
    constexpr std::string_view FrameLogGpuUpKb = "HD fill up KB";
    constexpr int64_t BytesPerKb = 1024;

    /// <summary>Counts <paramref name="picture"/> taken up (MCHdArt::GpuFillNow, the frame log).</summary>
    void CountUp(State& state, const MCHdArt::StagedPicture& picture)
    {
        const uint64_t bytes = uint64_t{picture.ColorBytes} + picture.IndexBytes;
        ++state.GpuUp;
        state.GpuUpBytes += bytes;
        state.GpuUpAt = std::chrono::steady_clock::now();
        MCFrameLog::Count(FrameLogGpuUp);
        MCFrameLog::Count(FrameLogGpuUpKb, static_cast<int64_t>(bytes) / BytesPerKb);
    }
}

void MCHdArt::SetUploadSlots(std::shared_ptr<MCUploadSlots> slots, bool bc7)
{
    State& state = TheState();
    ReadAhead& ahead = state.Ahead;
    std::scoped_lock lock(ahead.Lock);

    // The renderer's slots gone, nothing of the fill's holds them.
    if (slots == nullptr)
    {
        DropGpuReads(ahead);
        state.DrawnStaged.clear();
    }

    ahead.Slots = std::move(slots);
    ahead.Bc7 = bc7;
}

void MCHdArt::NoteGpuRoom(std::optional<uint64_t> cardPictureBytes)
{
    State& state = TheState();
    state.GpuCardRoom = cardPictureBytes;

    // The first room noted after the ground went up was read after it (MCHdArt::GroundOnGpu asked for it).
    if (state.GpuGround == GroundState::ReadingCard)
    {
        state.GpuGround = GroundState::InRoom;
    }
}

void MCHdArt::FillGpu(std::span<const PacketAhead> packets)
{
    State& state = TheState();
    state.GpuOrder.insert(state.GpuOrder.end(), packets.begin(), packets.end());
}

MCHdArt::GpuFill MCHdArt::GpuFillNow()
{
    const State& state = TheState();
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return GpuFill{.Fits = state.GpuFits,
                   .MissionBytes = state.GpuMissionBytes,
                   .PagesShare = state.GpuPagesShare.value_or(PagesShareFirst),
                   .Asked = ahead.GpuReads,
                   .Staged = ahead.GpuStaged,
                   .Up = state.GpuUp,
                   .UpBytes = state.GpuUpBytes,
                   .Waiting = ahead.Staged.size() + state.DrawnStaged.size(),
                   .Reading = !GpuFillDone(state),
                   .OpeningBytes = state.OpeningWalkedBytes,
                   .OpeningAsked = state.OpeningAsked.size(),
                   .OpeningDone = state.OpeningDone || state.OpeningAtRoom};
}

std::optional<std::string> MCHdArt::MechPartArchive(std::string_view folder)
{
    // The start of a mech part's folders in the pack (mechs/legs90/7/0).
    constexpr std::string_view MechsFolderStart = "mechs/";

    if (!folder.starts_with(MechsFolderStart))
    {
        return std::nullopt;
    }

    const size_t part = folder.find('/', MechsFolderStart.size());

    if (part == std::string_view::npos || part + 1 == folder.size())
    {
        return std::nullopt;
    }

    return std::string(folder.substr(0, folder.find('/', part + 1)));
}

void MCHdArt::SetOpening(std::span<const OpeningPacket> packets)
{
    State& state = TheState();
    state.Opening.assign(packets.begin(), packets.end());
    ++state.OpeningGeneration;
    OpenArchivesAhead(OpeningFolders(state));
}

std::vector<std::string> MCHdArt::OpeningLance()
{
    State& state = TheState();
    UpdateOpeningLance(state);
    std::vector<std::string> lance = state.OpeningLancePlaced;
    lance.insert(lance.end(), state.OpeningLanceLoaded.begin(), state.OpeningLanceLoaded.end());
    return lance;
}

std::vector<MCHdArt::StagedPicture> MCHdArt::TakeStagedPictures(size_t mostCount, size_t mostBytes)
{
    State& state = TheState();
    std::vector<std::pair<FrameKey, StagedRead>> taken;
    std::vector<StagedPicture> pictures;
    size_t bytes = 0;
    const auto sizeOf = [](const StagedPicture& picture) { return size_t{picture.ColorBytes} + picture.IndexBytes; };

    // A draw's the renderer didn't ask for (a frame read for the CPU alone) goes up first, its colours in its picture
    // alone: else they'd be read again when it's drawn.
    for (auto drawn = state.DrawnStaged.begin(); drawn != state.DrawnStaged.end() && pictures.size() < mostCount;)
    {
        if (drawn->second.second + DrawnStagedFrames >= state.Frame)
        {
            ++drawn;
            continue;
        }

        const size_t size = sizeOf(drawn->second.first);

        if (!pictures.empty() && bytes + size > mostBytes)
        {
            break;
        }

        bytes += size;
        CountUp(state, drawn->second.first);
        pictures.push_back(std::move(drawn->second.first));
        drawn = state.DrawnStaged.erase(drawn);
    }

    {
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);

        while (!ahead.StagedOrder.empty() && pictures.size() + taken.size() < mostCount)
        {
            const FrameKey key = ahead.StagedOrder.front();
            const auto found = ahead.Staged.find(key);

            // One a draw took (TakeAhead) is the draw's.
            if (found == ahead.Staged.end())
            {
                ahead.StagedOrder.pop_front();
                continue;
            }

            const size_t size = sizeOf(found->second.Picture);

            if ((!taken.empty() || !pictures.empty()) && bytes + size > mostBytes)
            {
                break;
            }

            bytes += size;
            ahead.Known.insert(key);
            taken.emplace_back(key, std::move(found->second));
            ahead.Staged.erase(found);
            ahead.StagedOrder.pop_front();
        }
    }

    // Kept as KeepReadAhead keeps a frame read ahead, numbered as a draw would number it.
    pictures.reserve(pictures.size() + taken.size());

    for (auto& [key, read] : taken)
    {
        Cached& cached = state.Frames[key];

        // Read meanwhile by the game's thread itself: its own picture goes up as it's drawn.
        if (cached.Frame != nullptr)
        {
            continue;
        }

        cached.Looked = true;
        cached.Undrawn = true;
        cached.LastFrame = state.Frame;
        Number(state, key, cached);
        read.Frame->Id = cached.Id;
        read.Picture.Record = read.Frame;
        KeepRead(state, key, cached, std::move(read.Frame));
        ++state.Read;
        ++state.TakenAhead;
        CountUp(state, read.Picture);
        pictures.push_back(std::move(read.Picture));
    }

    return pictures;
}

std::optional<MCHdArt::StagedPicture> MCHdArt::TakeStagedPicture(uint64_t id)
{
    State& state = TheState();
    const auto found = state.DrawnStaged.find(id);

    if (found == state.DrawnStaged.end())
    {
        return std::nullopt;
    }

    StagedPicture picture = std::move(found->second.first);
    state.DrawnStaged.erase(found);
    CountUp(state, picture);
    return picture;
}

bool MCHdArt::LoadFilling()
{
    ReadAhead& ahead = TheState().Ahead;
    std::scoped_lock lock(ahead.Lock);
    return ahead.Holding.Loading;
}
