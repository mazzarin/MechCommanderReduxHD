#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCFastFile.h"
#include "lib/MCFile.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCZstd.h"
#include "main/MCGameContext.h"
#include "terrain/MCMapPictures.h"
#include "zstd.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <expected>
#include <format>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// The menus' and the maps' HD pictures (sprite/MCHdArt.h), named by their pixels' hash: found, read ahead (a screen's,
// the menus' whole set), kept, and a map's own file read off the game's thread.

using namespace MCHdArtParts;

uint64_t MCHdArt::PictureHash(std::span<const uint8_t> pixels, int32_t width, int32_t height)
{
    // FNV-1a over the size, then eight bytes at a time (the rest one at a time).
    uint64_t hash = FnvOffset;
    const auto mix = [&hash](uint64_t value)
    {
        hash ^= value;
        hash *= FnvPrime;
    };

    mix(static_cast<uint64_t>(static_cast<uint32_t>(width)));
    mix(static_cast<uint64_t>(static_cast<uint32_t>(height)));
    size_t at = 0;

    for (; at + sizeof(uint64_t) <= pixels.size(); at += sizeof(uint64_t))
    {
        uint64_t word = 0;
        std::memcpy(&word, pixels.data() + at, sizeof(word));
        mix(word);
    }

    for (; at < pixels.size(); ++at)
    {
        mix(pixels[at]);
    }

    return hash;
}

std::string MCHdArt::PictureName(uint64_t hash)
{
    return HashName(hash);
}

namespace
{
    /// <summary>
    /// The most maps' own pictures kept read (MCHdArt::NoteMapPicture) apart from the cache, the earliest read going
    /// first: CHOOSE MAP's pictures, browsed, with the minimap and briefing map of the map played, at a few MB each.
    /// </summary>
    constexpr size_t MostMapPictures = 16;

    /// <summary>Whether the pack has an HD copy of picture <paramref name="hash"/> (PictureFolders').</summary>
    bool PackHoldsPicture(uint64_t hash)
    {
        const std::string name = HashName(hash);
        return std::ranges::any_of(PictureFolders,
                                   [&](std::string_view folder)
                                   {
                                       const uint32_t index = FolderIndex(MCHdArt::PackFolder() / folder, Naming::Hash);
                                       return HoldsFrame(TheState().Folders.at(index), name);
                                   });
    }

    /// <summary>What a map's own HD picture's problems are logged as (the file after them).</summary>
    constexpr std::string_view OwnPicture = "a map's own picture";

    /// <summary>A map's own HD picture's file of <paramref name="size"/> bytes too large to be one, said so.</summary>
    std::string TooLargeMapPicture(size_t size)
    {
        return std::format("{} is too large ({} bytes)", OwnPicture, size);
    }

    /// <summary>
    /// The map's own HD picture in its file's <paramref name="packed"/> bytes (terrain/MCMapPictures.h's PackedPicture,
    /// a frame file packed by zstd with no dictionary) for a picture of <paramref name="width"/> x
    /// <paramref name="height"/>, or what is wrong with them. Any thread.
    /// </summary>
    std::expected<MCHdArt::Frame, std::string> UnpackMapPicture(std::span<const uint8_t> packed, int32_t width,
                                                                int32_t height)
    {
        if (packed.size() > MaxHdfBytes)
        {
            return std::unexpected(TooLargeMapPicture(packed.size()));
        }

        // Checked before unpacking, so a bad file can't make the game unpack a huge picture.
        const unsigned long long unpacked = ZSTD_getFrameContentSize(packed.data(), packed.size());

        if (unpacked == ZSTD_CONTENTSIZE_UNKNOWN || unpacked == ZSTD_CONTENTSIZE_ERROR || unpacked > MaxHdfBytes)
        {
            return std::unexpected(std::format("{} isn't packed", OwnPicture));
        }

        const std::expected<std::vector<uint8_t>, std::string> bytes =
            MCZstd::Unpack(packed, static_cast<size_t>(unpacked));

        if (!bytes)
        {
            return std::unexpected(std::format("{} doesn't unpack: {}", OwnPicture, bytes.error()));
        }

        std::expected<MCHdArt::Frame, std::string> frame = MCHdArt::DecodeHdf(*bytes, width, height);
        return frame ? std::move(frame) : std::unexpected(std::format("{}: {}", OwnPicture, frame.error()));
    }

    /// <summary>
    /// The map's own HD picture in the game's file <paramref name="file"/> (loose or in an archive), read on the game's
    /// thread, for a picture of <paramref name="width"/> x <paramref name="height"/>: none when there is no such file
    /// (a map the map editor hasn't saved), else the frame or what is wrong with the file.
    /// </summary>
    std::optional<std::expected<MCHdArt::Frame, std::string>> ReadMapPicture(const std::string& file, int32_t width,
                                                                             int32_t height)
    {
        MCFile read;

        if (read.Open(file) != 0)
        {
            return std::nullopt;
        }

        const size_t size = read.FileSize();

        if (size > MaxHdfBytes)
        {
            read.Close();
            return std::unexpected(TooLargeMapPicture(size));
        }

        std::vector<uint8_t> packed(size);
        const int32_t got = read.Read(packed);
        read.Close();

        if (got < 0 || static_cast<size_t>(got) != size)
        {
            return std::unexpected(std::format("{} can't be read", OwnPicture));
        }

        return UnpackMapPicture(packed, width, height);
    }

    /// <summary>The tests' call as each map picture's read off the game's thread starts (MCHdArt::SetMapPictureReadForTests).</summary>
    struct MapPictureReadHook
    {
        std::mutex Lock;
        std::function<void(const MCFastFileSet&)> Reading;
    };

    MapPictureReadHook& TheMapPictureReadHook()
    {
        static MapPictureReadHook hook;
        return hook;
    }

    /// <summary>
    /// The map's own HD picture in <paramref name="file"/>, read on the calling thread (any) as MCFile would read it,
    /// from <paramref name="context"/>'s files (the game's, kept open by the caller): left to the game's thread where
    /// MCFile must read it itself.
    /// </summary>
    MapPictureRead ReadMapPictureOffThread(const std::string& file, int32_t width, int32_t height,
                                           MCGameContext& context)
    {
        try
        {
            std::function<void(const MCFastFileSet&)> reading;

            {
                MapPictureReadHook& hook = TheMapPictureReadHook();
                const std::scoped_lock lock(hook.Lock);
                reading = hook.Reading;
            }

            if (reading)
            {
                reading(context.FastFiles());
            }

            const std::optional<MCFilesAhead::MCAheadFile> read =
                MCFilesAhead::ReadOnAnyThread(file, context.FastFiles());

            if (!read.has_value())
            {
                return MapPictureRead{.LeftHere = true};
            }

            return read->Found ? MapPictureRead{.Read = UnpackMapPicture(read->Bytes, width, height)}
                               : MapPictureRead{};
        }
        catch (const std::exception& error)
        {
            return MapPictureRead{
                .Read = std::unexpected(std::format("{} couldn't be read: {}", OwnPicture, error.what()))};
        }
    }

    /// <summary>
    /// Picture <paramref name="hash"/>'s own HD copy, from <paramref name="read"/> of its noted file
    /// <paramref name="file"/>: kept with KeptPictures (the last MostMapPictures); null when there was no file or a bad
    /// one (logged once), whose note is then dropped.
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> KeepMapPictureRead(
        uint64_t hash, const std::string& file, std::optional<std::expected<MCHdArt::Frame, std::string>> read)
    {
        State& state = TheState();

        if (!read.has_value() || !*read)
        {
            if (read.has_value())
            {
                LogOnce(file, read->error());
            }

            state.MapPictureFiles.erase(hash);
            return nullptr;
        }

        auto kept = std::make_shared<MCHdArt::Frame>(std::move(**read));
        kept->Id = MCHdArt::NewFrameId();
        state.KeptPictures.insert_or_assign(hash, kept);
        state.MapPicturesKept.push_back(hash);

        while (state.MapPicturesKept.size() > MostMapPictures)
        {
            state.KeptPictures.erase(state.MapPicturesKept.front());
            state.MapPicturesKept.pop_front();
        }

        return kept;
    }

    /// <summary>
    /// The map's own HD picture of the picture <paramref name="hash"/> names (<paramref name="width"/> x
    /// <paramref name="height"/>), read now on the game's thread from the file MCHdArt::NoteMapPicture noted, as
    /// KeepMapPictureRead keeps it; null when none was noted.
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> KeepMapPicture(uint64_t hash, int32_t width, int32_t height)
    {
        const auto noted = TheState().MapPictureFiles.find(hash);

        if (noted == TheState().MapPictureFiles.end())
        {
            return nullptr;
        }

        const std::string file = noted->second;
        return KeepMapPictureRead(hash, file, ReadMapPicture(file, width, height));
    }

    /// <summary>
    /// Starts reading picture <paramref name="hash"/>'s noted own file off the game's thread (MapPicturesReading), for
    /// a picture of <paramref name="width"/> x <paramref name="height"/>, unless the readers are stopped (or it can't
    /// be: then it's read at its draw).
    /// </summary>
    void ReadMapPictureAhead(uint64_t hash, int32_t width, int32_t height)
    {
        State& state = TheState();

        // None start once the readers are stopped (MCHdArt::StopReaders, the quit's): read at its draw, if any.
        {
            const std::scoped_lock lock(state.Ahead.Lock);

            if (state.Ahead.Stopped)
            {
                return;
            }
        }

        // Its archives stay open while it reads; with no game, it's read at its draw.
        std::shared_ptr<MCGameContext> context = MCGameContext::CurrentShared();

        if (context == nullptr)
        {
            return;
        }

        std::string file = state.MapPictureFiles.at(hash);

        try
        {
            std::future<MapPictureRead> result =
                std::async(std::launch::async, [file, width, height, context]
                           { return ReadMapPictureOffThread(file, width, height, *context); });
            state.MapPicturesReading.insert_or_assign(
                hash, MapPictureReading{std::move(file), std::move(context), std::move(result)});
        }
        catch (const std::system_error& error)
        {
            SDL_Log("HD art: %.*s %s isn't read ahead (read at its draw): %s", static_cast<int>(OwnPicture.size()),
                    OwnPicture.data(), file.c_str(), error.what());
        }
    }

    /// <summary>Whether <paramref name="reading"/>'s read has finished.</summary>
    bool ReadDone(const MapPictureReading& reading)
    {
        return reading.Result.wait_for(std::chrono::seconds::zero()) == std::future_status::ready;
    }

    /// <summary>
    /// Picture <paramref name="hash"/>'s own HD copy read off the game's thread, taken once read (waited for when
    /// <paramref name="wait"/>) and kept as KeepMapPictureRead keeps it; null when it isn't being read, isn't read yet,
    /// had no file or a bad one, or was left to the game's thread (its note kept, for KeepMapPicture).
    /// </summary>
    std::shared_ptr<const MCHdArt::Frame> TakeMapPictureRead(uint64_t hash, bool wait)
    {
        State& state = TheState();
        const auto reading = state.MapPicturesReading.find(hash);

        if (reading == state.MapPicturesReading.end() || (!wait && !ReadDone(reading->second)))
        {
            return nullptr;
        }

        MapPictureRead read = reading->second.Result.get();
        const std::string file = std::move(reading->second.File);
        state.MapPicturesReading.erase(reading);
        return read.LeftHere ? nullptr : KeepMapPictureRead(hash, file, std::move(read.Read));
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// The maps' own HD pictures read off the game's thread since the last look, kept; with <paramref name="wait"/>,
    /// those still being read too, their reads' ends waited for (the game's thread).
    /// </summary>
    void KeepMapPicturesRead(bool wait)
    {
        State& state = TheState();
        std::vector<uint64_t> done;

        for (const auto& [hash, reading] : state.MapPicturesReading)
        {
            if (wait || ReadDone(reading))
            {
                done.push_back(hash);
            }
        }

        for (const uint64_t hash : done)
        {
            static_cast<void>(TakeMapPictureRead(hash, wait));
        }
    }
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindPicture(std::span<const uint8_t> pixels, int32_t width,
                                                           int32_t height)
{
    if (!Active() || width <= 0 || height <= 0)
    {
        return nullptr;
    }

    const uint64_t hash = PictureHash(pixels, width, height);

    if (const auto kept = TheState().KeptPictures.find(hash); kept != TheState().KeptPictures.end())
    {
        return kept->second;
    }

    // Port-only: the pack's copy, else the map's own (NoteMapPicture): read off the game's thread as it was noted (its
    // read's end waited for), or read here where it couldn't be, or once a pack changed.
    if (std::shared_ptr<const Frame> frame = Cache(FrameKey{PictureFolderOf(hash), hash}, width, height);
        frame != nullptr)
    {
        return frame;
    }

    std::shared_ptr<const Frame> own = TakeMapPictureRead(hash, true);
    return own != nullptr ? own : KeepMapPicture(hash, width, height);
}

uint64_t MCHdArt::PieceHash(uint64_t pictureHash, int32_t top)
{
    uint64_t hash = FnvOffset;

    for (const uint64_t word : {PieceTag, pictureHash, static_cast<uint64_t>(static_cast<uint32_t>(top))})
    {
        hash ^= word;
        hash *= FnvPrime;
    }

    return hash;
}

std::shared_ptr<const MCHdArt::Frame> MCHdArt::FindNamedPicture(uint64_t hash, int32_t width, int32_t height)
{
    if (!Active() || width <= 0 || height <= 0)
    {
        return nullptr;
    }

    if (const auto kept = TheState().KeptPictures.find(hash); kept != TheState().KeptPictures.end())
    {
        return kept->second;
    }

    return Cache(FrameKey{PictureFolderOf(hash), hash}, width, height);
}

void MCHdArt::NoteMapPicture(std::string_view path, std::span<const uint8_t> pixels, int32_t width, int32_t height)
{
    std::string own = MCMapPictures::OwnPictureFile(path);

    if (own.empty() || width <= 0 || height <= 0)
    {
        return;
    }

    const uint64_t hash = PictureHash(pixels, width, height);
    State& state = TheState();

    if (const auto [noted, added] = state.MapPictureFiles.try_emplace(hash, own); !added && noted->second != own)
    {
        // Another map whose 1998 picture is the same: its own file shows now, not the one read for the first (whose
        // read, if it's still going, is waited for and dropped).
        noted->second = std::move(own);
        state.MapPicturesReading.erase(hash);

        if (std::erase(state.MapPicturesKept, hash) != 0)
        {
            state.KeptPictures.erase(hash);
        }
    }

    if (Active() && !state.KeptPictures.contains(hash) && !state.MapPicturesReading.contains(hash) &&
        !PackHoldsPicture(hash))
    {
        ReadMapPictureAhead(hash, width, height);
    }
}

void MCHdArt::ReadPicturesAhead(std::span<const PictureAhead> pictures, ReadAs as)
{
    if (!Active() || pictures.empty())
    {
        return;
    }

    // As <as> asks: a load's within the whole budget, else while they and the frames kept fit the sets' share (they're
    // kept as drawn ones are, and mustn't push those out); each from the first of PictureFolders holding it
    // (PictureFolderOf, as its draw finds it).
    std::vector<FrameAsk> asks;
    asks.reserve(pictures.size());

    for (const PictureAhead& picture : pictures)
    {
        if (picture.Width > 0 && picture.Height > 0)
        {
            const uint64_t hash = PictureHash(picture.Pixels, picture.Width, picture.Height);

            if (!TheState().KeptPictures.contains(hash))
            {
                asks.push_back(FrameAsk{PictureFolderOf(hash), hash, picture.Width, picture.Height});
            }
        }
    }

    AskAhead(asks, KindOf(as), RoomIn(RoomFor(as)));
}

void MCHdArt::ReadNamedPictureAhead(uint64_t hash, int32_t width, int32_t height, ReadAs as)
{
    if (!Active() || width <= 0 || height <= 0 || TheState().KeptPictures.contains(hash))
    {
        return;
    }

    const std::array asks = {FrameAsk{PictureFolderOf(hash), hash, width, height}};
    AskAhead(asks, KindOf(as), RoomIn(RoomFor(as)));
}

bool MCHdArt::PictureBeingRead(uint64_t hash)
{
    if (!Active())
    {
        return false;
    }

    // Port-only: a map's own HD copy being read off the game's thread (NoteMapPicture).
    if (const auto reading = TheState().MapPicturesReading.find(hash);
        reading != TheState().MapPicturesReading.end() && !ReadDone(reading->second))
    {
        return true;
    }

    const FrameKey key{PictureFolderOf(hash), hash};
    ReadAhead& ahead = TheState().Ahead;
    const std::scoped_lock lock(ahead.Lock);
    // A batch not yet made reads may hold it (AskAhead's asks become reads on a reader), but the fill's
    // (MCHdArt::FillGpu), which wait on the GPU's room, as WaitForReadAhead leaves them; and a load's a reader is
    // making reads of (LoadAsks: out of Asks before its pictures are asked, ExpandAsks), as a picture's are.
    const auto asked = [](const AskBatch& batch) { return batch.Kind != AheadKind::Gpu; };
    return ahead.LoadAsks > 0 || std::ranges::any_of(ahead.Asks, asked) || ahead.PicturesAsked.contains(key) ||
           ahead.Reading.contains(key);
}

namespace
{
    /// <summary>
    /// Port-only (MCHdArt::ReadMenuSetAhead): the menus' archive <paramref name="set"/>'s entries, in the order they lie
    /// in it: a version 1 archive's directory's, a version 2 archive's from its names (SPEC-pack-v2.md: it has no
    /// directory), in its streams' order, read once and kept in <paramref name="state"/> until the archive changes;
    /// none (logged) when it keeps no names.
    /// </summary>
    const std::vector<MenuSetEntry>& MenuSetOf(State& state, const std::shared_ptr<MCHdArchive>& set)
    {
        if (state.MenuSetFrom.lock() == set)
        {
            return state.MenuSet;
        }

        state.MenuSetFrom = set;
        state.MenuSet.clear();
        const MCFastFile& file = *set->File;

        if (!file.IsVersion2())
        {
            for (const MCFileEntry& entry : file.GetEntries())
            {
                state.MenuSet.push_back(
                    {std::string(entry.GetName()), static_cast<size_t>(std::max(entry.RealSize, 0))});
            }

            return state.MenuSet;
        }

        std::expected<std::vector<std::string>, std::string> names = file.Names();

        if (!names.has_value())
        {
            LogOnce(set->Path, std::format("the screens' set isn't read ahead: {}", names.error()));
            return state.MenuSet;
        }

        // Each with its stream's place, so the readers take them as they lie.
        std::vector<std::pair<int32_t, MenuSetEntry>> placed;

        for (std::string& name : *names)
        {
            if (const std::optional<int32_t> index = file.Find(name); index.has_value())
            {
                const MCFileEntry entry = file.EntryAt(*index);
                placed.push_back({entry.Offset, {std::move(name), static_cast<size_t>(std::max(entry.RealSize, 0))}});
            }
        }

        std::ranges::stable_sort(placed, {}, &std::pair<int32_t, MenuSetEntry>::first);

        for (auto& [offset, entry] : placed)
        {
            state.MenuSet.push_back(std::move(entry));
        }

        return state.MenuSet;
    }
}

size_t MCHdArt::ReadMenuSetAhead()
{
    if (!Active())
    {
        return 0;
    }

    State& state = TheState();
    // Both indices first: finding a folder may add one, and moves the others.
    const uint32_t menus = FolderIndex(PackFolder() / PictureFolder, Naming::Hash);
    const uint32_t maps = FolderIndex(PackFolder() / MapFolder, Naming::Hash);
    const std::shared_ptr<MCHdArchive> set = ArchiveOf(state.Folders.at(menus)).Archive;
    const std::shared_ptr<MCHdArchive> apart = ArchiveOf(state.Folders.at(maps)).Archive;

    if (set == nullptr || apart == nullptr || apart == set)
    {
        return 0;
    }

    const std::string& prefix = ArchiveOf(state.Folders.at(menus)).Prefix;
    const size_t room = RoomIn(RoomFor(ReadAs::Set));
    std::vector<FrameAsk> asks;
    size_t bytes = 0;
    ReadAhead& ahead = state.Ahead;
    std::unique_lock lock(ahead.Lock);

    for (const MenuSetEntry& entry : MenuSetOf(state, set))
    {
        // "<prefix><16 hex digits>.hdf" (the archive's names compared without regard to case): the picture's hash
        // (HashName), its size any, checked at its first draw.
        const std::string_view name = entry.Name;

        if (name.size() != prefix.size() + HashNameDigits + HdfExtension.size() ||
            MCPort::StrICmp(name.substr(0, prefix.size()), prefix) != 0 ||
            MCPort::StrICmp(name.substr(name.size() - HdfExtension.size()), HdfExtension) != 0)
        {
            continue;
        }

        if (const std::optional<uint64_t> hash = HashOfName(name.substr(prefix.size(), HashNameDigits));
            hash.has_value() && !AheadHas(ahead, FrameKey{menus, *hash}))
        {
            // The readers take them in this order while they fit the room (ExpandAsks): so many bytes are asked for.
            const size_t size = entry.Bytes;

            if (bytes + size > room)
            {
                break;
            }

            bytes += size;
            asks.push_back(FrameAsk{menus, *hash, 0, 0});
        }
    }

    lock.unlock();
    AskAhead(asks, AheadKind::Set, room);
    return bytes;
}

void MCHdArt::KeepPicture(std::span<const uint8_t> pixels, int32_t width, int32_t height, Frame&& frame)
{
    auto kept = std::make_shared<Frame>(std::move(frame));
    kept->Id = NewFrameId();
    TheState().KeptPictures.insert_or_assign(PictureHash(pixels, width, height), std::move(kept));
}

void MCHdArt::SettleMapPictures()
{
    // Each waited for as it goes (its future's end); its file stays noted, read again at its draw.
    TheState().MapPicturesReading.clear();
}

void MCHdArt::KeepMapPictures()
{
    if (Active())
    {
        KeepMapPicturesRead(true);
    }
}

void MCHdArt::SetMapPictureReadForTests(std::function<void(const MCFastFileSet&)> reading)
{
    MapPictureReadHook& hook = TheMapPictureReadHook();
    const std::scoped_lock lock(hook.Lock);
    hook.Reading = std::move(reading);
}
