#include "stdafx.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCHdArtParts.h"
#include "lib/MCFastFile.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCOptionalRef.h"
#include "lib/MCZstd.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "sprite/MCInBetween.h"
#include "sprite/MCPackRecords.h"
#include "sprite/MCShape.h"
#include "sprite/MCSpriteMath.h"
#include "vfx/MCVfxClip.h"
#include "vfx/MCVfxFunctions.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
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

// The HD pack (sprite/MCHdArt.h; the workspace's SPEC-pack-v2.md): its folder, palette and dictionaries, what it lists,
// a fan campaign's HD over it, its archives opened and kept open, where a frame's folder and archive are, the names of
// its entries, and the shape tables it holds.

using namespace MCHdArtParts;

namespace
{
    /// <summary>The pack's folders of mech part frames and of the other appearances' frames.</summary>
    constexpr std::string_view MechFolder = "mechs";
    constexpr std::string_view ObjectFolder = "objects";
    constexpr std::string_view CraterFolder = "craters";
    constexpr std::string_view IconFolder = "icons";
    /// <summary>Port-only: the pack's archive of the sharp screens' pictures (MCHdArt::SharpArchive).</summary>
    constexpr std::string_view SharpArchiveName = "sharp.hda";
    /// <summary>Port-only: the pack's folders whose frames are named by hashes (the rest by numbers).</summary>
    constexpr std::array<std::string_view, 5> HashedFolders = {PictureFolder, MapFolder, MCHdArt::TerrainFolder,
                                                               MCHdArt::OverlayFolder, ReliefFolder};
    constexpr std::string_view PaletteFile = "palette.rgb";
    /// <summary>The pack's folder of movies' HD frames, and their extension (MCHdArt::FindMovie).</summary>
    constexpr std::string_view MovieFolder = "movies";
    constexpr std::string_view MovieExtension = ".ivf";
    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): a fan campaign's package's folder of its own HD art, a pack laid out as the
    /// pack in use is, searched before it (MCHdArt::CampaignPack); and the package's list of the pack's folders of art
    /// it changed (MCHdArt::Unmade), a folder a line, <c>#</c> starting a note, in UTF-8.
    /// </summary>
    constexpr std::string_view CampaignHdFolder = "HD";
    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): the HD pack's folder of the fan campaigns installed by default: their
    /// shared pictures and maps, which come with the pack's, in CampaignHdFolder (as the install's Campaigns folder holds
    /// the add-on packages'). A package's own HD stays in its package, removed with it.
    /// </summary>
    constexpr std::string_view PackCampaignsFolder = "campaigns";
    constexpr std::string_view UnmadeFile = "hd-unmade.txt";
    constexpr char UnmadeNote = '#';
    /// <summary>The longest line and the most lines an unmade list is read to (the import writes far fewer).</summary>
    constexpr size_t UnmadeLineBytes = 512;
    constexpr size_t UnmadeLines = 100'000;
    /// <summary>
    /// The pack's zstd dictionaries, at its root (SPEC-pack-v2.md's <c>dicts.hdd</c>, about 1 MB), and the longest one
    /// read (a longer file is another's).
    /// </summary>
    constexpr std::string_view DictionariesFile = "dicts.hdd";
    constexpr uintmax_t MostDictionariesFileBytes = 64u << 20;
    /// <summary>How the sprite files are written in pack.cfg: <c>name=size</c>, separated by <c>;</c>.</summary>
    constexpr char SpriteFileSeparator = ';';
    constexpr char SpriteSizeSeparator = '=';

    /// <summary>
    /// The most archive files kept open at once: the HD art's share of the files the process may hold open, read at the
    /// first ask, after the game raised its limit (MCFastFile::OpenFileSharesOf: 128 but at a low limit).
    /// </summary>
    size_t MaxOpenArchiveFiles()
    {
        static const size_t most = MCFastFile::OpenFileSharesOf(MCFileSystem::OpenFileLimit()).HdArt;
        return most;
    }

    /// <summary>Port-only: the frame log's part for an archive looked for or opened by the game's thread (ArchiveFor).</summary>
    constexpr std::string_view FrameLogOpen = "hd.open";

    /// <summary>What separates an in-between's step from its frame's number in its name (<c>&lt;frame&gt;_&lt;step&gt;</c>).</summary>
    constexpr std::string_view InBetweenSeparator = "_";
    /// <summary>What a turn middle's name has in place of a step (sprite/MCInBetween.h's TurnStep, TurnMirroredStep).</summary>
    constexpr std::string_view TurnName = "turn";
    constexpr std::string_view TurnMirroredName = "turnm";
    /// <summary>What a loop's wrap in-between's name has before its step (sprite/MCInBetween.h's WrapStep).</summary>
    constexpr std::string_view WrapName = "wrap";
    /// <summary>
    /// The most frames a packet's folder is taken to hold (ArchivedFrames): a number past it is a damaged archive's (the
    /// pack's packets hold at most 151).
    /// </summary>
    constexpr int32_t MostArchivedFrames = 1024;
    /// <summary>
    /// The most packets a type's archive is taken to hold (TypePackets): a number past it is a damaged archive's (the
    /// pack's highest is 735).
    /// </summary>
    constexpr int32_t MostArchivedPackets = 1024;
}

namespace MCHdArtParts
{
    std::string Upper(std::string_view text)
    {
        std::string upper(text);
        // Through unsigned char: a name from a pack may hold any byte, and toupper takes only those and EOF.
        std::ranges::transform(upper, upper.begin(),
                               [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return upper;
    }

    PathKey KeyOfPath(const std::filesystem::path& path)
    {
        return path.lexically_normal().native();
    }

    /// <summary>Logs <paramref name="problem"/> with frames from <paramref name="folder"/>, once per folder.</summary>
    void LogOnce(const std::filesystem::path& folder, const std::string& problem)
    {
        if (TheState().Logged.insert(folder).second)
        {
            SDL_Log("HD art: %s (%s)", problem.c_str(), MCFileSystem::ToUtf8(folder).c_str());
        }
    }

    /// <summary>
    /// Closes the least recently read of the archives' files kept open past MaxOpenArchiveFiles, the readers' own
    /// counted among them. Call with State::ArchiveFiles held.
    /// </summary>
    void TrimOpenFiles(State& state)
    {
        while (!state.OpenFiles.empty() && state.OpenFiles.size() + state.ReaderFiles > MaxOpenArchiveFiles())
        {
            const std::weak_ptr<MCFastFile> oldest = state.OpenFiles.back();

            if (const std::shared_ptr<MCFastFile> kept = oldest.lock())
            {
                kept->Release();
            }

            state.OpenAt.erase(oldest);
            state.OpenFiles.pop_back();
        }
    }

    /// <summary>
    /// Notes that <paramref name="file"/> was just opened or read, closing the least recently read of the archives' files
    /// past MaxOpenArchiveFiles. Call with State::ArchiveFiles held.
    /// </summary>
    void KeepOpen(const std::shared_ptr<MCFastFile>& file)
    {
        State& state = TheState();

        if (const auto found = state.OpenAt.find(file); found != state.OpenAt.end())
        {
            state.OpenFiles.splice(state.OpenFiles.begin(), state.OpenFiles, found->second);
        }
        else
        {
            state.OpenFiles.push_front(file);
            state.OpenAt.emplace(file, state.OpenFiles.begin());
        }

        TrimOpenFiles(state);
    }
}

namespace
{
    /// <summary>Whether <paramref name="rest"/> is a frame file's extension (.hdf), in either case as Find compares.</summary>
    bool IsHdfExtension(std::string_view rest)
    {
        return rest.size() == HdfExtension.size() && Upper(rest) == Upper(HdfExtension);
    }

    /// <summary>
    /// Port-only: <paramref name="path"/> as the pack's listing names it (State::Listed): in the generic form, upper-cased,
    /// a folder's with a trailing separator, so that every way of writing a path finds it (the systems compare names
    /// without regard to case).
    /// </summary>
    std::string ListedName(const std::filesystem::path& path, bool folder)
    {
        std::string name = Upper(MCFileSystem::ToUtf8(path.lexically_normal()));
        std::ranges::replace(name, '\\', '/');

        while (name.size() > 1 && name.back() == '/')
        {
            name.pop_back();
        }

        return folder ? name + '/' : name;
    }

    void ReadCampaign(State& state);
    std::vector<std::filesystem::path> CampaignPacks(const State& state, bool defaults);

    /// <summary>Adds <paramref name="pack"/>'s folder, each folder in it and each file to <paramref name="listed"/>.</summary>
    void ListInto(std::unordered_set<std::string>& listed, const std::filesystem::path& pack)
    {
        std::error_code error;

        if (!std::filesystem::is_directory(pack, error))
        {
            return;
        }

        listed.insert(ListedName(pack, true));

        for (auto at = std::filesystem::recursive_directory_iterator(
                 pack, std::filesystem::directory_options::skip_permission_denied, error);
             !error && at != std::filesystem::recursive_directory_iterator(); at.increment(error))
        {
            std::error_code kind;
            listed.insert(ListedName(at->path(), at->is_directory(kind)));
        }

        if (error)
        {
            LogOnce(pack, std::format("listing the pack stopped: {}", error.message()));
        }
    }

    /// <summary>
    /// Port-only: the pack's listing (State::Listed), made the first time it's asked for: the pack's folder, each folder
    /// in it and each file, and a fan campaign's HD's and the shared HD's likewise (SPEC-campaigns.md's "HD"). A pack set
    /// again is listed again (MCHdArt::SetPackFolder).
    /// </summary>
    const std::unordered_set<std::string>& ListPack()
    {
        State& state = TheState();

        if (state.Listed.has_value())
        {
            return *state.Listed;
        }

        ReadCampaign(state);
        std::unordered_set<std::string>& listed = state.Listed.emplace();
        ListInto(listed, MCHdArt::PackFolder());

        for (const std::filesystem::path& campaign : CampaignPacks(state, false))
        {
            ListInto(listed, campaign);
        }

        return listed;
    }

    /// <summary>Port-only: whether the pack holds <paramref name="folder"/>'s archive (its <c>.hda</c>), as IsDirectory.</summary>
    bool IsArchive(const std::filesystem::path& folder)
    {
        return ListPack().contains(ListedName(std::filesystem::path(folder).concat(ArchiveExtension), false));
    }

    /// <summary>
    /// Port-only (MCHdArt::OpenArchivesAhead): the archive the readers opened for <paramref name="folder"/>, taken from
    /// them, waiting while they open it; none when they weren't asked to. Never with ReadAhead::Lock held.
    /// </summary>
    std::optional<std::expected<std::shared_ptr<MCHdArchive>, std::string>> TakeOpened(
        const std::filesystem::path& folder)
    {
        ReadAhead& ahead = TheState().Ahead;
        std::unique_lock lock(ahead.Lock);

        // Port-only (lib/MCFirstUse.h): an archive the game's thread waits on the readers to open in play.
        if (ahead.Opening.contains(folder))
        {
            const MCFirstUseScope use(
                MCFirstUseKind::Wait,
                [&] { return std::format("an archive being opened: {}", MCFileSystem::ToUtf8(folder)); }, 0);
            ahead.Changed.wait(lock, [&] { return !ahead.Opening.contains(folder); });
        }

        auto opened = ahead.Opened.extract(folder);

        if (opened.empty())
        {
            return std::nullopt;
        }

        return std::move(opened.mapped().Archive);
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only: whether <paramref name="path"/>, in the pack, is a folder: from the pack's listing (ListPack), so
    /// without a look at the disk (a look is tens of microseconds, more with Windows' file scanning, and the game's
    /// thread asks of each folder it finds frames in). The game's thread's.
    /// </summary>
    bool IsDirectory(const std::filesystem::path& path)
    {
        return ListPack().contains(ListedName(path, true));
    }

    /// <summary>
    /// The pack's dictionaries (its dicts.hdd), read the first time the game's thread asks after the pack is set and
    /// held while it's in use: null when it has none, or they can't be read (logged once), so that its archives packed
    /// against one are refused and their art drawn from the original.
    /// </summary>
    std::shared_ptr<const MCZstd::Dictionaries> PackDictionaries()
    {
        State& state = TheState();

        if (state.DictionariesLooked)
        {
            return state.Dictionaries;
        }

        state.DictionariesLooked = true;
        const std::filesystem::path path = MCHdArt::PackFolder() / DictionariesFile;
        std::error_code error;

        if (!std::filesystem::is_regular_file(path, error))
        {
            return nullptr;
        }

        const uintmax_t length = std::filesystem::file_size(path, error);

        if (error || length > MostDictionariesFileBytes)
        {
            LogOnce(path,
                    std::format("{} can't be sized, or is over {} bytes ({}): the archives packed against it are "
                                "left out",
                                DictionariesFile, MostDictionariesFileBytes, error ? error.message() : "too long"));
            return nullptr;
        }

        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        std::ifstream in(path, std::ios::binary);

        if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        {
            LogOnce(path,
                    std::format("{} couldn't be read: the archives packed against it are left out", DictionariesFile));
            return nullptr;
        }

        std::expected<std::shared_ptr<const MCZstd::Dictionaries>, std::string> read =
            MCZstd::Dictionaries::Read(bytes);

        if (!read)
        {
            LogOnce(path,
                    std::format("{}: {}; the archives packed against it are left out", DictionariesFile, read.error()));
            return nullptr;
        }

        state.Dictionaries = std::move(*read);
        return state.Dictionaries;
    }

    /// <summary>
    /// The archive standing for <paramref name="folder"/> (its <c>.hda</c>) opened, its directory read, its streams
    /// unpacking against <paramref name="dictionaries"/> (PackDictionaries, which the game's thread reads): null when
    /// there's none, what's wrong when it can't be read. Touches nothing shared, so a reader opens archives ahead with it
    /// (MCHdArt::OpenArchivesAhead).
    /// </summary>
    std::expected<std::shared_ptr<MCHdArchive>, std::string> OpenArchive(
        const std::filesystem::path& folder, std::shared_ptr<const MCZstd::Dictionaries> dictionaries)
    {
        // The archive goes by the path it's asked for by, as the hold's requests are kept (QueueHold): the disk's own
        // spelling of it is for the disk alone.
        const std::filesystem::path path = std::filesystem::path(folder).concat(ArchiveExtension);
        const std::filesystem::path onDisk = MCFileSystem::AsOnDisk(path);
        std::error_code error;

        if (!std::filesystem::is_regular_file(onDisk, error))
        {
            return nullptr;
        }

        auto file = MCFastFile::CreateAt(onDisk, MCFileSystem::ToUtf8(path), std::move(dictionaries));

        if (!file)
        {
            return std::unexpected(std::move(file.error()));
        }

        auto archive = std::make_shared<MCHdArchive>();
        archive->File = std::move(*file);
        archive->Path = path;
        // The last numbered entry's folder and its count (in FrameCounts, whose values stay put): a folder's entries
        // come together.
        std::string_view lastFolder;
        MCOptionalRef<int32_t> lastFrames;

        for (const MCFileEntry& entry : archive->File->GetEntries())
        {
            const std::string_view name = entry.GetName();
            archive->Folders.insert(Upper(name.substr(0, name.find(ArchiveSeparator))));

            // A numbered frame's entry, <folder>\<frame>.hdf: its folder holds at least the frames up to it.
            const size_t split = name.rfind(ArchiveSeparator);
            const std::string_view folder =
                split == std::string_view::npos ? std::string_view() : name.substr(0, split + 1);
            const std::string_view leaf = name.substr(folder.size());
            int32_t frame = 0;
            const auto [end, error] = std::from_chars(leaf.data(), leaf.data() + leaf.size(), frame);

            if (error == std::errc() && end != leaf.data() && frame >= 0 && frame < MostArchivedFrames &&
                IsHdfExtension(leaf.substr(static_cast<size_t>(end - leaf.data()))))
            {
                if (!lastFrames.has_value() || folder != lastFolder)
                {
                    lastFolder = folder;
                    lastFrames = archive->FrameCounts[Upper(folder)];
                }

                lastFrames->get() = std::max(lastFrames->get(), frame + 1);
            }
        }

        // Port-only (QueueHold): a version 2 archive's packets' or heads' streams; a version 1 archive's entries when
        // they're numbered frames (a mech part's or an object's), not the ground's, the pictures' or the shapes' named by
        // their hashes.
        if (const MCFastFile& opened = *archive->File; opened.IsVersion2() || !archive->FrameCounts.empty())
        {
            for (uint32_t piece = 0; piece < opened.HoldPieceCount(); ++piece)
            {
                const MCFastFile::HoldPiece facts = opened.HoldPieceAt(piece);
                archive->HoldBytes += facts.Kept ? facts.Stored : 0;
            }
        }

        return archive;
    }
}

namespace
{
    /// <summary>
    /// Port-only: hands the game's thread <paramref name="archive"/>, just opened: while a mission's art is held it's held
    /// too (MCHdArt::StartHold), and it's the manifest's.
    /// </summary>
    void Adopt(const std::shared_ptr<MCHdArchive>& archive)
    {
        ++TheState().ManifestGeneration;
        ReadAhead& ahead = TheState().Ahead;
        std::scoped_lock lock(ahead.Lock);
        QueueHold(ahead, archive);
    }

    /// <summary>
    /// The archive standing for <paramref name="folder"/> (its <c>.hda</c>), opened once (by the readers when asked
    /// ahead: TakeOpened); null when none. Never with ReadAhead::Lock held.
    /// </summary>
    std::shared_ptr<MCHdArchive> ArchiveFor(const std::filesystem::path& folder)
    {
        auto [found, fresh] = TheState().Archives.try_emplace(KeyOfPath(folder));

        if (!fresh)
        {
            return found->second;
        }

        // Port-only: the game's thread's wait for a reader's open, or its own (the frame log's).
        const MCFrameLog::Scope part(FrameLogOpen);
        // None when the pack's listing has none (a packet's folder, its frames in its part's archive).
        std::optional<std::expected<std::shared_ptr<MCHdArchive>, std::string>> opened = TakeOpened(folder);
        std::expected<std::shared_ptr<MCHdArchive>, std::string> archive =
            opened.has_value()  ? std::move(*opened)
            : IsArchive(folder) ? OpenArchive(folder, PackDictionaries())
                                : std::expected<std::shared_ptr<MCHdArchive>, std::string>(nullptr);

        if (!archive)
        {
            LogOnce(std::filesystem::path(folder).concat(ArchiveExtension), archive.error());
            return nullptr;
        }

        // One the readers opened is among the files kept open since (OpenAhead), or closed since as read longest ago.
        if (*archive != nullptr && opened.has_value())
        {
            ++TheState().OpenedAhead;
        }
        else if (*archive != nullptr)
        {
            std::scoped_lock lock(TheState().ArchiveFiles);
            KeepOpen((*archive)->File);
        }

        found->second = std::move(*archive);

        if (found->second != nullptr)
        {
            Adopt(found->second);
        }

        return found->second;
    }

    /// <summary>
    /// Port-only (SPEC-pack-v2.md's facts): the shape table record (record 1) of the folder <paramref name="archived"/>
    /// stands for in its version 2 archive; none when it holds none (or the archive is version 1's).
    /// </summary>
    std::optional<std::span<const uint8_t>> ShapeRecordOf(const FrameFolder::InArchive& archived)
    {
        // The folder in its archive: the start of its frames' names without the separator after it.
        const std::string_view inArchive =
            std::string_view(archived.Prefix).substr(0, archived.Prefix.empty() ? 0 : archived.Prefix.size() - 1);

        for (const auto& [type, data] : archived.Archive->File->Facts(inArchive))
        {
            if (type == static_cast<uint16_t>(MCPackRecords::Type::ShapeTable))
            {
                return data;
            }
        }

        return std::nullopt;
    }
}

namespace MCHdArtParts
{
    /// <summary>Whether <paramref name="folder"/> is <paramref name="archive"/>'s folder or lies under it.</summary>
    bool Under(std::string_view folder, std::string_view archive)
    {
        return folder == archive ||
               (folder.size() > archive.size() && folder.starts_with(archive) && folder[archive.size()] == '/');
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): where the pack's <paramref name="folder"/> (relative to it) has its frames
    /// found, as far as State::Folders knows it (never opening anything: callable with ReadAhead::Lock held); one it
    /// doesn't know is the pack's.
    /// </summary>
    ResolvedFrames KnownFolder(const State& state, const std::filesystem::path& folder)
    {
        const std::filesystem::path path = MCHdArt::PackFolder() / folder;

        if (const auto known = state.FolderIndices.find(KeyOfPath(path)); known != state.FolderIndices.end())
        {
            const FrameFolder& found = state.Folders.at(known->second);
            return {found.Path, found.Root, found.Unmade};
        }

        return {path, MCHdArt::PackFolder(), false};
    }

    /// <summary>
    /// The archive standing for the nearest of <paramref name="folder"/>'s folders (up to its pack's) that has one, and
    /// the start of its frames' entries' names there (the rest of the folder's path), found the first time: frames are
    /// read without walking the folders' paths. None for a folder of unmade art (FrameFolder::Unmade).
    /// </summary>
    const FrameFolder::InArchive& ArchiveOf(FrameFolder& folder)
    {
        if (folder.Archived.has_value())
        {
            return *folder.Archived;
        }

        FrameFolder::InArchive& found = folder.Archived.emplace();

        if (folder.Unmade)
        {
            return found;
        }

        const std::filesystem::path pack = folder.Root;

        for (std::filesystem::path at = folder.Path; at.has_relative_path() && at != pack; at = at.parent_path())
        {
            if (std::shared_ptr<MCHdArchive> archive = ArchiveFor(at); archive != nullptr)
            {
                // Port-only (MCHdArt::LoadFolders): a folder of frames the load draws or reads ahead, its archive held; one
                // named by a hash as its archive's folder, which any of them opens (each shape's hash names one of
                // shapes').
                if (HoldsArchive(*archive))
                {
                    const bool hashed = at != folder.Path && IsHashName(folder.Path.filename().generic_string());
                    NoteLoadFolder((hashed ? at : folder.Path).lexically_relative(pack));
                }

                found.Archive = std::move(archive);

                if (at != folder.Path)
                {
                    // In UTF-8 with the system's separators ('\' on Windows already), then the archive's.
                    found.Prefix = MCFileSystem::ToUtf8(folder.Path.lexically_relative(at));
                    std::ranges::replace(found.Prefix, '/', ArchiveSeparator);
                    found.Prefix += ArchiveSeparator;
                }

                break;
            }
        }

        return found;
    }

    /// <summary>
    /// The frames <paramref name="folder"/>'s archive holds: one past the highest numbered frame (not an in-between or
    /// turn middle) among its entries (a packet may skip a number: an empty frame of the original's), as the archive
    /// found them when it opened (MCHdArchive::FrameCounts); a version 2 archive's, its shape table's count, which none
    /// lies past. Counted once a folder (FrameFolder::InArchive::Frames). 0 outside an archive.
    /// </summary>
    int32_t ArchivedFrames(FrameFolder& folder)
    {
        ArchiveOf(folder);
        FrameFolder::InArchive& archived = *folder.Archived;

        if (archived.Archive == nullptr)
        {
            return 0;
        }

        if (archived.Frames.has_value())
        {
            return *archived.Frames;
        }

        // A version 2 archive keeps no names. Port-only: a packet's folder holds its shape table (record 1), whose count
        // none of its frames lies past (every folder of pack v2's, 21 Nov), so the count is read: trying each name took
        // 58 us a folder, on the game's thread as the fill asks (mission 1's briefing: 3,115 folders, 180 ms in one
        // frame). A folder without one (a mod's pack's) is found by its keys.
        if (archived.Archive->File->IsVersion2())
        {
            if (const std::optional<std::span<const uint8_t>> record = ShapeRecordOf(archived); record.has_value())
            {
                const std::span<const uint8_t> table =
                    record->subspan(std::min(MCShape::TableStart(*record), record->size()));
                archived.Frames = std::clamp(VfxShapeCount(table), 0, MostArchivedFrames);
                return *archived.Frames;
            }

            int32_t count = 0;

            for (int32_t frame = 0; frame < MostArchivedFrames; ++frame)
            {
                if (archived.Archive->File->Find(std::format("{}{}{}", archived.Prefix, frame, HdfExtension)))
                {
                    count = frame + 1;
                }
            }

            archived.Frames = count;
            return count;
        }

        const auto found = archived.Archive->FrameCounts.find(Upper(archived.Prefix));
        archived.Frames = found == archived.Archive->FrameCounts.end() ? 0 : found->second;
        return *archived.Frames;
    }

    /// <summary>
    /// Port-only (SPEC-memory.md's "The GPU from the briefing"): the folders of the packets of <paramref name="folder"/>'s
    /// archive but its own, each named from <paramref name="name"/> (its folder, relative to the pack), when the folder
    /// names a type as the lists do (MCScenario::HoldList: its packet 0's, which opens its archive whether or not the type
    /// has a packet 0) and its archive is opened already and holds the type's packets at its top (a mech's part's, an
    /// object's); none otherwise. A type's packets may skip numbers: they are looked for by number, up to as many as the
    /// archive has folders.
    /// </summary>
    std::vector<std::filesystem::path> TypePackets(const FrameFolder& folder, const std::filesystem::path& name)
    {
        constexpr std::string_view FirstPacket = "0";
        std::vector<std::filesystem::path> packets;

        if (!folder.Archived.has_value() || folder.Archived->Archive == nullptr || name.filename() != FirstPacket ||
            folder.Archived->Prefix != std::format("{}{}", FirstPacket, ArchiveSeparator))
        {
            return packets;
        }

        const MCHdArchive& archive = *folder.Archived->Archive;
        const bool version2 = archive.File->IsVersion2();
        // Version 2's rows: each packet's and the archive's own folder's (the empty path); version 1's first folders: each
        // packet's.
        const size_t rows = archive.File->FolderCount();
        const size_t count = version2 ? rows - (rows > 0 && archive.File->HasFolder(std::string_view()) ? 1 : 0)
                                      : archive.Folders.size();
        size_t found = 0;

        for (int32_t packet = 0; packet < MostArchivedPackets && found < count; ++packet)
        {
            const std::string number = std::to_string(packet);

            if (version2 ? archive.File->HasFolder(number) : archive.Folders.contains(number))
            {
                ++found;

                if (number != FirstPacket)
                {
                    packets.push_back(name.parent_path() / number);
                }
            }
        }

        return packets;
    }

    /// <summary>
    /// Port-only: whether <paramref name="folder"/> holds frame <paramref name="frame"/> (its frame file or PNG pair, else
    /// its archive's entry), looked for by name, without a read.
    /// </summary>
    bool HoldsFrame(FrameFolder& folder, std::string_view frame)
    {
        std::error_code error;

        if (folder.Unmade)
        {
            return false;
        }

        if (!folder.Loose.has_value())
        {
            folder.Loose = std::filesystem::is_directory(folder.Path, error);
        }

        if (const std::filesystem::path path = folder.Path / frame;
            *folder.Loose &&
            (std::filesystem::is_regular_file(std::filesystem::path(path).concat(HdfExtension), error) ||
             std::filesystem::is_regular_file(std::filesystem::path(path).concat(PngExtension), error)))
        {
            return true;
        }

        const FrameFolder::InArchive& archived = ArchiveOf(folder);
        return archived.Archive != nullptr &&
               archived.Archive->File->Find(archived.Prefix + std::string(frame) + std::string(HdfExtension))
                   .has_value();
    }

    /// <summary>
    /// Whether the pack <paramref name="pack"/> (the one in use's folder, or a fan campaign's HD) has
    /// <paramref name="folder"/>'s frames: the folder, or an archive holding it.
    /// </summary>
    bool HasFolder(const std::filesystem::path& folder, const std::filesystem::path& pack)
    {
        std::error_code error;

        if (std::filesystem::is_directory(folder, error))
        {
            return true;
        }

        // As ReadArchived looks: the nearest archive standing for one of the folder's (up to the pack's), holding the
        // first folder on the way down.
        for (std::filesystem::path ancestor = folder.parent_path(); ancestor.has_relative_path() && ancestor != pack;
             ancestor = ancestor.parent_path())
        {
            if (const std::shared_ptr<MCHdArchive> archive = ArchiveFor(ancestor); archive != nullptr)
            {
                const std::filesystem::path rest = folder.lexically_relative(ancestor);
                // A version 2 archive keeps no names: its folders are found by their keys.
                const std::string first = rest.empty() ? std::string() : MCFileSystem::ToUtf8(*rest.begin());
                return !rest.empty() && (archive->File->IsVersion2() ? archive->File->HasFolder(first)
                                                                     : archive->Folders.contains(Upper(first)));
            }
        }

        return false;
    }
}

namespace
{
    /// <summary>The base of the digits of the name a hash gives a frame (HashNameDigits).</summary>
    constexpr int HashNameBase = 16;
}

namespace MCHdArtParts
{
    /// <summary>The family <paramref name="step"/> (a numbered frame key's, NumberedKey) is of, and its member.</summary>
    StepFamily FamilyOf(uint64_t step)
    {
        const bool wrap = (step & static_cast<uint64_t>(WrapStep)) != 0;
        step &= ~static_cast<uint64_t>(WrapStep);

        if (step < static_cast<uint64_t>(TurnStep))
        {
            return {0, static_cast<int32_t>(step), wrap ? LegsInBetweenSteps : MaxInBetweenSteps, wrap};
        }

        constexpr uint64_t BetweenMask = (uint64_t{1} << TurnBetweenShift) - 1;
        return {static_cast<int32_t>(step & ~(BetweenMask << TurnBetweenShift)),
                static_cast<int32_t>(step >> TurnBetweenShift & BetweenMask), LegsInBetweenSteps, wrap};
    }

    /// <summary>
    /// The name of a numbered folder's frame <paramref name="key"/> (<see cref="NumberedKey"/>): its number, and an
    /// in-between's step (a turn middle's name) after <see cref="InBetweenSeparator"/>.
    /// </summary>
    std::string NumberedName(uint64_t key)
    {
        const uint64_t step = key >> InBetweenNameShift;
        const std::string frame = std::to_string(key & FrameNumberMask);

        if (step == 0)
        {
            return frame;
        }

        // A turn middle, or (HD art's walk in-betweens) a turn middle's in-between toward the next frame's, or round
        // the loop's wrap (<frame>_turn_wrap_<step>).
        const StepFamily family = FamilyOf(step);
        const std::string wrap = family.Wrap ? std::format("{}{}", WrapName, InBetweenSeparator) : std::string();

        if (family.Turn != 0)
        {
            const std::string_view turnName = family.Turn == TurnMirroredStep ? TurnMirroredName : TurnName;
            return family.Member == 0 ? std::format("{}{}{}", frame, InBetweenSeparator, turnName)
                                      : std::format("{}{}{}{}{}{}", frame, InBetweenSeparator, turnName,
                                                    InBetweenSeparator, wrap, family.Member);
        }

        return std::format("{}{}{}{}", frame, InBetweenSeparator, wrap, family.Member);
    }

    /// <summary>The name a hash gives a frame: 16 hex digits.</summary>
    std::string HashName(uint64_t hash)
    {
        return std::format("{:016x}", hash);
    }

    /// <summary>Port-only: <paramref name="name"/>'s hash when it's one a hash gives (HashName); none otherwise.</summary>
    std::optional<uint64_t> HashOfName(std::string_view name)
    {
        uint64_t hash = 0;

        if (name.size() != HashNameDigits)
        {
            return std::nullopt;
        }

        const std::from_chars_result parsed =
            std::from_chars(name.data(), name.data() + name.size(), hash, HashNameBase);
        return parsed.ec == std::errc() && parsed.ptr == name.data() + name.size() ? std::optional(hash) : std::nullopt;
    }

    /// <summary>Port-only: whether <paramref name="name"/> is one a hash gives (HashName).</summary>
    bool IsHashName(std::string_view name)
    {
        return HashOfName(name).has_value();
    }
}

namespace
{
    /// <summary>A folder of the pack as the unmade list keys it: in UTF-8, lower case, '/' between folders.</summary>
    std::string UnmadeKey(const std::filesystem::path& folder)
    {
        std::string key = MCFileSystem::ToUtf8(folder.lexically_normal());
        std::ranges::replace(key, '\\', '/');
        std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        while (!key.empty() && key.back() == '/')
        {
            key.pop_back();
        }

        return key;
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): a fan campaign's package's art in its folder <paramref name="root"/> (the one
    /// played, or one it sits on): its HD folder when it has one, and its list of the pack's folders of art it changed
    /// (UnmadeFile).
    /// </summary>
    CampaignLayer ReadCampaignLayer(const std::filesystem::path& root)
    {
        CampaignLayer layer;
        std::error_code error;

        if (const std::filesystem::path hd = root / CampaignHdFolder; std::filesystem::is_directory(hd, error))
        {
            layer.Hd = hd;
        }

        const std::filesystem::path list = root / UnmadeFile;
        std::ifstream file(list, std::ios::binary);

        if (!file)
        {
            return layer;
        }

        layer.Listed = true;
        size_t lines = 0;

        for (std::string line; std::getline(file, line); ++lines)
        {
            if (lines == UnmadeLines)
            {
                LogOnce(list, std::format("lists over {} lines; the rest are left out", UnmadeLines));
                break;
            }

            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }

            if (line.empty() || line.front() == UnmadeNote)
            {
                continue;
            }

            // A package's own file: only folders under a pack.
            const std::filesystem::path folder = MCFileSystem::FromUtf8(line);

            if (line.size() > UnmadeLineBytes || line.contains("..") || folder.has_root_name() ||
                folder.has_root_directory())
            {
                LogOnce(list, std::format("line {} isn't a folder of the pack; it is left out", lines + 1));
                continue;
            }

            layer.Unmade.insert(UnmadeKey(folder));
        }

        return layer;
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): finds the fan campaign's art the first time it's asked for
    /// (MCFileSystem::CampaignRoot, set before the game opens its data): its package's (ReadCampaignLayer), then that of
    /// each package it sits on, top down (MCFileSystem::CampaignBaseRoots: "Over other packages"). Looked for again after
    /// MCHdArt::SetPackFolder, which a change of campaign calls (MCHdArt::NextFrame).
    /// </summary>
    void ReadCampaign(State& state)
    {
        if (state.CampaignRead.has_value())
        {
            return;
        }

        const std::filesystem::path root = MCFileSystem::CampaignRoot();
        state.CampaignRead = root;
        std::error_code error;

        // The default packages' shared HD, in the pack: looked for whether or not one plays (CAMPAIGNS shows theirs).
        if (const std::filesystem::path pack = MCHdArt::PackFolder(); !pack.empty())
        {
            if (const std::filesystem::path shared = pack / PackCampaignsFolder / CampaignHdFolder;
                std::filesystem::is_directory(shared, error))
            {
                state.PackCampaignsHd = shared;
            }
        }

        if (root.empty())
        {
            return;
        }

        state.CampaignLayers.push_back(ReadCampaignLayer(root));

        for (const std::filesystem::path& base : MCFileSystem::CampaignBaseRoots())
        {
            state.CampaignLayers.push_back(ReadCampaignLayer(base));
        }

        // The fan campaigns' shared HD sits beside the packages, named as a package's own.
        if (const std::filesystem::path shared = root.parent_path() / CampaignHdFolder;
            std::filesystem::is_directory(shared, error))
        {
            state.SharedHd = shared;
        }

        const size_t baseHds =
            static_cast<size_t>(std::ranges::count_if(state.CampaignLayers | std::views::drop(1),
                                                      [](const CampaignLayer& layer) { return layer.Hd.has_value(); }));
        size_t unmade = 0;

        for (const CampaignLayer& layer : state.CampaignLayers)
        {
            unmade += layer.Unmade.size();
        }

        SDL_Log("HD art: the fan campaign's art from %s%s%s%s%s, %zu folders of it unmade (%s, over %zu packages)",
                state.CampaignLayers.front().Hd.has_value() ? "its HD, then " : "",
                baseHds > 0 ? "the HD of the packages it sits on, then " : "",
                state.SharedHd.has_value() ? "the fan campaigns' shared HD (pictures), then " : "",
                state.PackCampaignsHd.has_value() ? "the default packages' shared HD (pictures), then " : "",
                "the pack", unmade, MCFileSystem::ToUtf8(root).c_str(), state.CampaignLayers.size() - 1);
    }

    /// <summary>
    /// Port-only: whether the fan campaign's art lists the art it changed throughout (SPEC-campaigns.md's "HD"): its
    /// package and every package it sits on has an UnmadeFile; false while none plays.
    /// </summary>
    bool UnmadeListed(const State& state)
    {
        return !state.CampaignLayers.empty() && std::ranges::all_of(state.CampaignLayers, &CampaignLayer::Listed);
    }

    /// <summary>
    /// Port-only: whether the pack's folder <paramref name="inPack"/> (relative to it) stands for art
    /// <paramref name="layer"/>'s package changed (it, or a folder above it, listed in its UnmadeFile).
    /// </summary>
    bool IsUnmade(const CampaignLayer& layer, const std::filesystem::path& inPack)
    {
        if (layer.Unmade.empty())
        {
            return false;
        }

        for (std::string key = UnmadeKey(inPack); !key.empty();)
        {
            if (layer.Unmade.contains(key))
            {
                return true;
            }

            const size_t slash = key.rfind('/');
            key.resize(slash == std::string::npos ? 0 : slash);
        }

        return false;
    }

    /// <summary>Whether <paramref name="path"/> lies under <paramref name="root"/>, and where in it.</summary>
    std::optional<std::filesystem::path> InsideOf(const std::filesystem::path& path, const std::filesystem::path& root)
    {
        std::filesystem::path inside = path.lexically_relative(root);

        if (inside.empty() || *inside.begin() == "..")
        {
            return std::nullopt;
        }

        return inside;
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): the fan campaigns' packs searched before the pack in use, in turn: while one
    /// plays, its HD, the HD of each package it sits on, top down, and the fan campaigns' shared HD; then, with
    /// <paramref name="defaults"/>, the default packages' shared HD (which lies inside the pack in use).
    /// </summary>
    std::vector<std::filesystem::path> CampaignPacks(const State& state, bool defaults)
    {
        std::vector<std::filesystem::path> packs;

        for (const CampaignLayer& layer : state.CampaignLayers)
        {
            if (layer.Hd.has_value())
            {
                packs.push_back(*layer.Hd);
            }
        }

        for (const std::optional<std::filesystem::path>& shared :
             {state.SharedHd, defaults ? state.PackCampaignsHd : std::nullopt})
        {
            if (shared.has_value())
            {
                packs.push_back(*shared);
            }
        }

        return packs;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): the fan campaign's HD (its package's or a base's), or a fan campaigns'
    /// shared HD, that <paramref name="path"/> lies in; none for the pack in use's.
    /// </summary>
    std::optional<std::filesystem::path> CampaignPackOf(const State& state, const std::filesystem::path& path)
    {
        for (std::filesystem::path& campaign : CampaignPacks(state, true))
        {
            if (InsideOf(path, campaign).has_value())
            {
                return std::move(campaign);
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): the packs a picture (a menu picture, a map) is looked for in, in turn: while a
    /// fan campaign plays, its HD's and its bases', the fan campaigns' shared HD's, then the pack in use.
    /// </summary>
    std::vector<std::filesystem::path> PicturePacks(State& state)
    {
        ReadCampaign(state);
        std::vector<std::filesystem::path> packs = CampaignPacks(state, true);
        packs.push_back(MCHdArt::PackFolder());
        return packs;
    }
}

namespace
{
    /// <summary>
    /// Port-only (the Astra review's a8-8): fan campaign HD <paramref name="hd"/>'s index (CampaignHdIndex): each folder
    /// in it, and each archive in it opened against <paramref name="dictionaries"/>, its file among those kept open (as
    /// OpenAhead's). A reader's.
    /// </summary>
    CampaignHdIndex IndexHd(const std::filesystem::path& hd,
                            const std::shared_ptr<const MCZstd::Dictionaries>& dictionaries)
    {
        CampaignHdIndex index;
        std::error_code error;

        for (auto at = std::filesystem::recursive_directory_iterator(
                 hd, std::filesystem::directory_options::skip_permission_denied, error);
             !error && at != std::filesystem::recursive_directory_iterator(); at.increment(error))
        {
            std::error_code kind;
            std::filesystem::path inside = at->path().lexically_relative(hd);

            if (at->is_directory(kind))
            {
                index.Folders.insert(UnmadeKey(inside));
                continue;
            }

            if (Upper(MCFileSystem::ToUtf8(inside.extension())) != Upper(ArchiveExtension))
            {
                continue;
            }

            std::expected<std::shared_ptr<MCHdArchive>, std::string> archive =
                OpenArchive(std::filesystem::path(at->path()).replace_extension(), dictionaries);

            if (archive.has_value() && *archive != nullptr)
            {
                std::scoped_lock files(TheState().ArchiveFiles);
                KeepOpen((*archive)->File);
            }

            index.Archives.insert_or_assign(UnmadeKey(inside.replace_extension()), std::move(archive));
        }

        if (error)
        {
            index.Stopped = error.message();
        }

        return index;
    }

    /// <summary>
    /// Port-only (the Astra review's a8-8): the archive standing for <paramref name="folder"/> that a fan campaign's HD's
    /// index opened (<paramref name="indexed"/>), handed to State::Archives the first time, as ArchiveFor would have
    /// opened it: null when it couldn't be (logged once).
    /// </summary>
    std::shared_ptr<MCHdArchive> TakeIndexed(State& state, const std::filesystem::path& folder,
                                             const std::expected<std::shared_ptr<MCHdArchive>, std::string>& indexed)
    {
        auto [found, fresh] = state.Archives.try_emplace(KeyOfPath(folder));

        if (!fresh)
        {
            return found->second;
        }

        if (!indexed)
        {
            LogOnce(std::filesystem::path(folder).concat(ArchiveExtension), indexed.error());
            return nullptr;
        }

        found->second = *indexed;

        if (found->second != nullptr)
        {
            ++state.OpenedAhead;
            Adopt(found->second);
        }

        return found->second;
    }

    /// <summary>
    /// Port-only (the Astra review's a8-8): whether fan campaign HD <paramref name="hd"/> has the pack's folder
    /// <paramref name="inPack"/>'s frames, as its index (<paramref name="index"/>) has them: the folder, or the nearest
    /// archive standing for one of its folders, holding the first folder on the way down (HasFolder's look, without the
    /// disk; the archive looked in taken, TakeIndexed).
    /// </summary>
    bool IndexHas(State& state, const CampaignHdIndex& index, const std::filesystem::path& hd,
                  const std::filesystem::path& inPack)
    {
        if (index.Folders.contains(UnmadeKey(inPack)))
        {
            return true;
        }

        for (std::filesystem::path ancestor = inPack.parent_path(); !ancestor.empty();
             ancestor = ancestor.parent_path())
        {
            const auto found = index.Archives.find(UnmadeKey(ancestor));

            if (found == index.Archives.end())
            {
                continue;
            }

            if (const std::shared_ptr<MCHdArchive> archive = TakeIndexed(state, hd / ancestor, found->second);
                archive != nullptr)
            {
                // A version 2 archive keeps no names: its folders are found by their keys.
                const std::string first = MCFileSystem::ToUtf8(*inPack.lexically_relative(ancestor).begin());
                return archive->File->IsVersion2() ? archive->File->HasFolder(first)
                                                   : archive->Folders.contains(Upper(first));
            }
        }

        return false;
    }
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only (the Astra review's a8-8): indexes <paramref name="ask"/>'s HDs (IndexHd), without ReadAhead::Lock
    /// (<paramref name="lock"/>), and hands the game's thread their index (ReadAhead::Indexed) unless the pack was set
    /// meanwhile.
    /// </summary>
    void IndexCampaign(ReadAhead& ahead, std::unique_lock<std::mutex>& lock, const CampaignIndexAsk& ask)
    {
        lock.unlock();
        std::vector<CampaignHdIndex> layers(ask.Hds.size());

        for (size_t layer = 0; layer < ask.Hds.size(); ++layer)
        {
            if (ask.Hds[layer].has_value())
            {
                layers[layer] = IndexHd(*ask.Hds[layer], ask.Dictionaries);
            }
        }

        lock.lock();

        if (ask.Generation == ahead.Generation)
        {
            ahead.Indexed = std::move(layers);
        }
    }

    /// <summary>
    /// Port-only (the Astra review's a8-8): whether the fan campaign in play has an HD of its own or a base's
    /// (State::CampaignLayers'), whose folders FolderAt finds in their index (CampaignIndexOf).
    /// </summary>
    bool CampaignHasHd(State& state)
    {
        ReadCampaign(state);
        return std::ranges::any_of(state.CampaignLayers,
                                   [](const CampaignLayer& layer) { return layer.Hd.has_value(); });
    }

    /// <summary>
    /// Port-only (the Astra review's a8-8): asks the readers, once, to index the fan campaign's HDs (IndexCampaign) when
    /// it has any. Never with ReadAhead::Lock held.
    /// </summary>
    void AskCampaignIndex(State& state)
    {
        if (state.IndexAsked || !CampaignHasHd(state))
        {
            return;
        }

        state.IndexAsked = true;
        // Read before the readers' lock: the first time, it reads the file.
        CampaignIndexAsk ask{.Hds = {}, .Dictionaries = PackDictionaries(), .Generation = 0};
        std::ranges::transform(state.CampaignLayers, std::back_inserter(ask.Hds), &CampaignLayer::Hd);
        ReadAhead& ahead = state.Ahead;
        std::scoped_lock lock(ahead.Lock);
        ask.Generation = ahead.Generation;
        ahead.IndexAsk = std::move(ask);
        StartReaders(ahead);
        ahead.Changed.notify_all();
    }

    /// <summary>
    /// Port-only (the Astra review's a8-8): the fan campaign's HDs' index (State::CampaignIndex), asked of the readers
    /// (AskCampaignIndex) and taken from them once built; with <paramref name="wait"/>, waited for (a first use's wait),
    /// else none until it's in. With the readers stopped for good (the quit's), built here. Never with ReadAhead::Lock
    /// held.
    /// </summary>
    const std::vector<CampaignHdIndex>* CampaignIndexOf(State& state, bool wait)
    {
        if (state.CampaignIndex.has_value())
        {
            return &*state.CampaignIndex;
        }

        AskCampaignIndex(state);
        ReadAhead& ahead = state.Ahead;
        std::unique_lock lock(ahead.Lock);

        if (!ahead.Indexed.has_value() && !wait)
        {
            return nullptr;
        }

        if (!ahead.Indexed.has_value())
        {
            const MCFirstUseScope use(
                MCFirstUseKind::Wait, [] { return std::string("the fan campaign's HD being indexed"); }, 0);
            ahead.Changed.wait(lock, [&ahead] { return ahead.Indexed.has_value() || ahead.Stopped; });

            if (!ahead.Indexed.has_value() && ahead.IndexAsk.has_value())
            {
                const CampaignIndexAsk ask = std::move(*ahead.IndexAsk);
                ahead.IndexAsk.reset();
                IndexCampaign(ahead, lock, ask);
            }
        }

        std::optional<std::vector<CampaignHdIndex>> indexed = std::exchange(ahead.Indexed, std::nullopt);
        lock.unlock();
        std::vector<CampaignHdIndex>& index = state.CampaignIndex.emplace(
            std::move(indexed).value_or(std::vector<CampaignHdIndex>(state.CampaignLayers.size())));

        for (size_t layer = 0; layer < index.size() && layer < state.CampaignLayers.size(); ++layer)
        {
            if (!index[layer].Stopped.empty() && state.CampaignLayers[layer].Hd.has_value())
            {
                LogOnce(*state.CampaignLayers[layer].Hd,
                        std::format("listing the fan campaign's HD stopped: {}", index[layer].Stopped));
            }
        }

        return &index;
    }
}

namespace
{
    /// <summary>
    /// The folder whose frames are looked up at <paramref name="path"/>. Port-only (SPEC-campaigns.md's "HD"): while a fan
    /// campaign is in play, a numbered folder of the pack in use (a mech packet's, an appearance's, a crater's, an icon
    /// file's, a shape table's) is its HD's when that has it, else none when it stands for art the package changed (the
    /// original's pixels draw), else as the packages it sits on find it, top down, each the same way; else the pack's. A
    /// picture's folder is looked for in each pack in turn (PictureFolderOf).
    /// </summary>
    FrameFolder FolderAt(State& state, const std::filesystem::path& path, Naming names)
    {
        ReadCampaign(state);
        const std::filesystem::path pack = MCHdArt::PackFolder();
        FrameFolder folder{.Path = path, .Names = names, .Root = pack};
        std::optional<std::filesystem::path> inPack;

        // A campaign's packs first: the default packages' shared HD lies inside the pack.
        if (const std::optional<std::filesystem::path> root = CampaignPackOf(state, path); root.has_value())
        {
            inPack = InsideOf(path, *root);
            folder.Root = *root;
        }
        else if (inPack = InsideOf(path, pack); inPack.has_value() && names == Naming::Number)
        {
            // Port-only (the Astra review's a8-8): each HD as its index has it, built on a reader (CampaignIndexOf):
            // looking here read the disk, and opened its archives, on the game's thread.
            const std::vector<CampaignHdIndex>* const index =
                CampaignHasHd(state) ? CampaignIndexOf(state, true) : nullptr;

            // The package's art over its bases', theirs top down: the first that made it, or changed it unmade.
            for (size_t at = 0; at < state.CampaignLayers.size(); ++at)
            {
                const CampaignLayer& layer = state.CampaignLayers[at];

                if (layer.Hd.has_value() && index != nullptr && at < index->size() &&
                    IndexHas(state, (*index)[at], *layer.Hd, *inPack))
                {
                    folder.Path = *layer.Hd / *inPack;
                    folder.Root = *layer.Hd;
                    folder.Indexed = true;
                    break;
                }

                if (IsUnmade(layer, *inPack))
                {
                    folder.Unmade = true;
                    break;
                }
            }
        }

        folder.BakedShadows = inPack.has_value() && *inPack->begin() == ObjectFolder;
        return folder;
    }

    /// <summary>
    /// Port-only: the archive standing for the pack's <paramref name="folder"/> itself (relative to it: FolderOf's,
    /// MechArchiveFolder's, the ground's) as its frames are found (ResolvedFolder): a fan campaign's HD's first; none for
    /// art its package changed and its HD hasn't made.
    /// </summary>
    std::shared_ptr<MCHdArchive> ArchiveStandingFor(const std::filesystem::path& folder)
    {
        const auto [path, root, unmade] = ResolvedFolder(TheState(), folder);
        return unmade ? nullptr : ArchiveFor(path);
    }
}

namespace MCHdArtParts
{
    /// <summary>The index of the folder at <paramref name="path"/> in State::Folders (added the first time: FolderAt).</summary>
    uint32_t FolderIndex(const std::filesystem::path& path, Naming names)
    {
        State& state = TheState();

        if (const auto found = state.FolderIndices.find(KeyOfPath(path)); found != state.FolderIndices.end())
        {
            return found->second;
        }

        FrameFolder folder = FolderAt(state, path, names);
        const auto index = static_cast<uint32_t>(state.Folders.size());
        state.Folders.push_back(std::move(folder));
        state.FolderIndices.emplace(KeyOfPath(path), index);
        return index;
    }

    /// <summary>
    /// Port-only (SPEC-campaigns.md's "HD"): where the pack's <paramref name="folder"/> (relative to it) has its frames
    /// found, as its lookups find them (FolderAt): a folder of pictures or the ground, named by hashes, is the pack's (a
    /// picture is looked for in each pack in turn); a numbered one, added to State::Folders so that KnownFolder knows it,
    /// may be a fan campaign's HD's or unmade. Never with ReadAhead::Lock held (it may open an archive).
    /// </summary>
    ResolvedFrames ResolvedFolder(State& state, const std::filesystem::path& folder)
    {
        const std::string first = folder.empty() ? std::string() : MCFileSystem::ToUtf8(*folder.begin());

        if (!std::ranges::contains(HashedFolders, first))
        {
            FolderIndex(MCHdArt::PackFolder() / folder, Naming::Number);
        }

        return KnownFolder(state, folder);
    }

    /// <summary>
    /// Port-only: the folder (State::Folders' index) of PictureFolders that holds picture <paramref name="hash"/>, else the
    /// menus', where its lack is noted as any frame's.
    /// </summary>
    uint32_t PictureFolderOf(uint64_t hash)
    {
        const std::string name = HashName(hash);
        State& state = TheState();
        // Port-only (SPEC-campaigns.md's "HD"): a fan campaign's HD first, the shared HD, then the pack in use. A picture
        // its package changed has other pixels, so another hash, which the pack in use never holds: no list needed.
        const std::vector<std::filesystem::path> packs = PicturePacks(state);

        for (const std::filesystem::path& pack : packs)
        {
            for (const std::string_view folder : PictureFolders)
            {
                const uint32_t index = FolderIndex(pack / folder, Naming::Hash);

                if (HoldsFrame(TheState().Folders.at(index), name))
                {
                    return index;
                }
            }
        }

        return FolderIndex(MCHdArt::PackFolder() / PictureFolder, Naming::Hash);
    }
}

std::filesystem::path MCHdArt::PackFolder()
{
    State& state = TheState();

    if (!state.Folder.empty())
    {
        return state.Folder;
    }

    // The user folder's, else the game folder's (a pack unzipped into the game's folder, as mods are).
    if (!state.FoundFolder.has_value())
    {
        const std::filesystem::path user = MCFileSystem::UserRoot() / MCHdArt::DefaultFolder;
        const std::filesystem::path game = MCFileSystem::GameRoot() / MCHdArt::DefaultFolder;
        std::error_code error;
        state.FoundFolder =
            std::filesystem::is_directory(user, error) || !std::filesystem::is_directory(game, error) ? user : game;
    }

    return *state.FoundFolder;
}

void MCHdArt::SetPackFolder(const std::filesystem::path& folder)
{
    // First, so nothing read ahead from the old pack is taken for the new one's frames of the same keys.
    ForgetAhead();
    State& state = TheState();
    state.Folder = folder;
    state.FoundFolder.reset();
    state.FolderExists.reset();
    state.CampaignRead.reset();
    state.CampaignLayers.clear();
    state.SharedHd.reset();
    state.PackCampaignsHd.reset();
    state.IndexAsked = false;
    state.CampaignIndex.reset();
    state.IndexWaitingOpens.clear();
    state.Sharp.reset();
    state.PackFileLooked = false;
    state.PackFormatReadable = true;
    state.PackFormatRead = 1;
    state.PackSprites.reset();
    state.DictionariesLooked = false;
    state.Dictionaries.reset();
    state.SpritesMatch.reset();
    state.Listed.reset();
    state.Sequences.clear();
    ++state.Changes;

    for (const auto& kept : state.Frames)
    {
        CountLetGo(state, kept.second.Frame);
    }

    state.Frames.clear();
    state.Order.clear();
    state.Uploaded.clear();
    state.Folders.clear();
    state.FolderIndices.clear();
    state.KeyedFolders.clear();
    ClearOpening(state);
    state.ShapeTableFolders.clear();
    state.Bytes = 0;
    state.AllocatedBytes = 0;
    state.ColorBytes = 0;
    state.ColorAllocatedBytes = 0;
    state.ById.clear();
    state.Logged.clear();
    state.MadeWith.reset();
    state.PaletteLooked = false;

    {
        std::scoped_lock lock(state.ArchiveFiles);
        state.OpenFiles.clear();
        state.OpenAt.clear();
    }

    state.Archives.clear();
    state.KeptPictures.clear();
    state.MapPicturesKept.clear();
    // Waited for: a map picture's read takes a few milliseconds. Its file stays noted, read again at its draw.
    state.MapPicturesReading.clear();
    // Port-only: their frames went with the cache's (MCHdArt::KeepForMission).
    state.ForMission.clear();
    state.Neighbours.clear();
    ++state.Version;

    Trace& trace = TheTrace();
    std::scoped_lock lock(trace.Lock);
    trace.Pack = PackFolder();
}

const std::optional<std::array<uint8_t, MCHdArt::PaletteBytes>>& MCHdArt::MadeWith()
{
    State& state = TheState();

    if (!state.PaletteLooked)
    {
        state.PaletteLooked = true;
        const std::filesystem::path path = PackFolder() / PaletteFile;
        std::error_code error;

        if (std::filesystem::is_regular_file(path, error))
        {
            std::array<uint8_t, PaletteBytes> colors{};
            std::ifstream in(path, std::ios::binary);

            if (in.read(reinterpret_cast<char*>(colors.data()), static_cast<std::streamsize>(colors.size())) &&
                in.peek() == std::char_traits<char>::eof())
            {
                state.MadeWith = colors;
            }
            else
            {
                LogOnce(path, std::format("{} isn't {} bytes of colours", PaletteFile, PaletteBytes));
            }
        }
    }

    return state.MadeWith;
}

uint64_t MCHdArt::PackVersion()
{
    return TheState().Version;
}

namespace
{
    /// <summary>The sizes <paramref name="text"/> (MCHdArt::SpriteFiles' form, <c>name=size;...</c>) gives, by name.</summary>
    std::map<std::string, std::string> SpriteSizes(std::string_view text)
    {
        std::map<std::string, std::string> sizes;

        for (const auto part : std::views::split(text, SpriteFileSeparator))
        {
            const std::string_view file(part.begin(), part.end());

            if (const size_t at = file.find(SpriteSizeSeparator); at != std::string_view::npos)
            {
                sizes.emplace(file.substr(0, at), file.substr(at + 1));
            }
        }

        return sizes;
    }
}

std::optional<std::filesystem::path> MCHdArt::SharpArchive()
{
    State& state = TheState();

    if (!state.Sharp.has_value())
    {
        const std::filesystem::path path = PackFolder() / SharpArchiveName;
        std::error_code error;
        state.Sharp = PackReadable() && std::filesystem::is_regular_file(path, error)
                          ? std::optional<std::filesystem::path>(path)
                          : std::nullopt;
    }

    return *state.Sharp;
}

namespace MCHdArtParts
{
    /// <summary>
    /// Port-only: whether a display is shown and the software renderer draws its battlefield (no display, as the tools
    /// and most tests: not known, so no).
    /// </summary>
    bool SoftwareDraws()
    {
        return MCRenderer::GpuDrawing() == MCGpuDrawing::Off && MCInput::Display() != nullptr;
    }
}

bool MCHdArt::BattlefieldDrawn()
{
    return !SoftwareDraws() && NumberedFolders();
}

bool MCHdArt::NumberedFolders()
{
    if (!Active())
    {
        return false;
    }

    State& state = TheState();

    if (!state.PackSprites.has_value() || state.SpriteFiles.empty())
    {
        return true;
    }

    if (state.SpritesMatch.has_value())
    {
        return *state.SpritesMatch;
    }

    // Only the files both opened count: the 90-pixel parts are opened only when the player's preference asks.
    const std::map<std::string, std::string> made = SpriteSizes(*state.PackSprites);
    const std::map<std::string, std::string> here = SpriteSizes(state.SpriteFiles);
    const bool same = std::ranges::all_of(made,
                                          [&here](const auto& file)
                                          {
                                              const auto found = here.find(file.first);
                                              return found == here.end() || found->second == file.second;
                                          });

    // Port-only (SPEC-campaigns.md's "HD"): a fan campaign's package that lists the art it changed (its sprite files'
    // packets it changed or added, compared with the game's) leaves the rest the game's, so the pack's.
    ReadCampaign(state);

    if (!same && UnmadeListed(state))
    {
        SDL_Log("HD art: the fan campaign's sprite files aren't the pack's; the art its package changed is drawn from "
                "the original's pixels, the rest from the pack");
    }
    else if (!same)
    {
        LogOnce(PackFolder() / PackFile,
                "the pack was made from another release of the game's sprites; its mechs and objects are left out");
    }

    state.SpritesMatch = same || UnmadeListed(state);
    return *state.SpritesMatch;
}

void MCHdArt::SetSpriteFiles(std::span<const std::pair<std::string, uint32_t>> files)
{
    std::string text;

    for (const auto& [name, size] : files)
    {
        text += std::format("{}{}{}{}", text.empty() ? "" : std::string(1, SpriteFileSeparator), Upper(name),
                            SpriteSizeSeparator, size);
    }

    TheState().SpriteFiles = std::move(text);
    TheState().SpritesMatch.reset();
}

const std::string& MCHdArt::SpriteFiles()
{
    return TheState().SpriteFiles;
}

std::expected<void, std::string> MCHdArt::WritePackFile(const std::filesystem::path& folder)
{
    const std::filesystem::path path = folder / PackFile;
    MCFitIniFile file;

    if (file.Create(MCFileSystem::ToUtf8(path)) != 0)
    {
        return std::unexpected(std::format("{} can't be written", MCFileSystem::ToUtf8(path)));
    }

    file.WriteBlock(PackBlock);
    file.WriteIdLong(PackFormatKey, PackFormat);
    file.WriteIdString(PackSpritesKey, SpriteFiles());
    file.Close();
    return {};
}

std::filesystem::path MCHdArt::FolderOf(const MechShapeKey& key)
{
    return MechArchiveFolder(key.PartFile, key.MechNum) / std::to_string(key.Packet);
}

std::filesystem::path MCHdArt::MechArchiveFolder(std::string_view partFile, uint32_t mechNum)
{
    return std::filesystem::path(MechFolder) / MCFileSystem::FromUtf8(partFile) / std::to_string(mechNum);
}

auto MCHdArt::ArchiveFacts(const std::filesystem::path& folder, uint16_t type) -> std::optional<std::vector<uint8_t>>
{
    if (!Active())
    {
        return std::nullopt;
    }

    const std::shared_ptr<MCHdArchive> archive = ArchiveStandingFor(folder);

    if (archive == nullptr || !archive->File->IsVersion2())
    {
        return std::nullopt;
    }

    for (const auto& [recordType, data] : archive->File->Facts({}))
    {
        if (recordType == type)
        {
            return std::vector<uint8_t>(data.begin(), data.end());
        }
    }

    return std::nullopt;
}

bool MCHdArt::MarksOriginalPixels(const std::filesystem::path& folder)
{
    if (!Active())
    {
        return false;
    }

    const std::shared_ptr<MCHdArchive> archive = ArchiveStandingFor(folder);
    return archive != nullptr && archive->File->IsVersion2();
}

bool MCHdArt::DrawsStrippedTables()
{
    return NumberedFolders() && MCRenderer::GpuDrawing() == MCGpuDrawing::On;
}

namespace
{
    /// <summary>Why a folder's shape table record isn't found (FolderShapeRecord): its archive isn't of version 2.</summary>
    constexpr std::string_view NotVersion2 = "its folder isn't in a version 2 archive";
    /// <summary>Why a folder's shape table record isn't found: its folder holds none.</summary>
    constexpr std::string_view NoRecord = "its folder has no shape table record";

    /// <summary>A folder of the pack's shape table record (record 1), with its archive's view of the folder.</summary>
    struct FolderShapeTable
    {
        std::span<const uint8_t> Record;
        std::reference_wrapper<const FrameFolder::InArchive> Archived;
    };

    /// <summary>
    /// The shape table record of the pack's <paramref name="folder"/> (relative to the pack), held by its version 2
    /// archive; else why not (NotVersion2, NoRecord).
    /// </summary>
    auto FolderShapeRecord(const std::filesystem::path& folder) -> std::expected<FolderShapeTable, std::string_view>
    {
        State& state = TheState();
        const FrameFolder::InArchive& archived =
            ArchiveOf(state.Folders[FolderIndex(MCHdArt::PackFolder() / folder, Naming::Number)]);

        if (archived.Archive == nullptr || !archived.Archive->File->IsVersion2())
        {
            return std::unexpected(NotVersion2);
        }

        if (const std::optional<std::span<const uint8_t>> record = ShapeRecordOf(archived); record.has_value())
        {
            return FolderShapeTable{.Record = *record, .Archived = std::cref(archived)};
        }

        return std::unexpected(NoRecord);
    }
}

auto MCHdArt::StrippedShapeTable(const std::filesystem::path& folder) -> std::expected<PackShapeTable, std::string_view>
{
    constexpr std::string_view NotDrawn = "HD art doesn't draw stripped tables now";
    constexpr std::string_view LacksFrame = "its archive lacks a frame the table holds with a box";

    // Each refusal reads the packet from its PAK (the guard's, with why).
    const auto refuse = [&folder](std::string_view why)
    {
        NoteOriginalRead(std::format("a shape table read from its PAK: {}", why), MCFileSystem::ToUtf8(folder));
        return std::unexpected(why);
    };

    if (!DrawsStrippedTables())
    {
        return refuse(NotDrawn);
    }

    const std::expected<FolderShapeTable, std::string_view> found = FolderShapeRecord(folder);

    if (!found.has_value())
    {
        return refuse(found.error());
    }

    const std::span<const uint8_t> data = found->Record;
    const FrameFolder::InArchive& archived = found->Archived.get();
    const std::span<const uint8_t> table = data.subspan(std::min(MCShape::TableStart(data), data.size()));

    // The original's packet whole (stripping it would take its rows): its frames drawn from its rows where the
    // pack lacks them, as without a pack.
    if (const std::expected<std::vector<uint8_t>, std::string> rowless = MCPackRecords::ShapeTable(data);
        rowless.has_value() && rowless->size() < data.size())
    {
        return PackShapeTable{.Bytes = std::vector<uint8_t>(data.begin(), data.end()), .Stripped = false};
    }

    // Each frame it holds with a box is drawn from the pack, which must hold it: the table has no rows to draw.
    for (int32_t frame = 0; frame < VfxShapeCount(table); ++frame)
    {
        const MCFrameBounds bounds = MCShapeFrameBounds(table, frame);

        if (MCVfxHasShape(table, frame) && bounds.Width > 0.0f && bounds.Height > 0.0f &&
            !archived.Archive->File->Find(std::format("{}{}{}", archived.Prefix, frame, HdfExtension)))
        {
            return refuse(LacksFrame);
        }
    }

    return PackShapeTable{.Bytes = std::vector<uint8_t>(data.begin(), data.end())};
}

auto MCHdArt::PackShapeFile(std::string_view gamePath, std::optional<int32_t> packet, uint32_t size)
    -> std::optional<std::vector<uint8_t>>
{
    if (!NumberedFolders())
    {
        return std::nullopt;
    }

    const std::expected<FolderShapeTable, std::string_view> found =
        FolderShapeRecord(ShapeFileFolder(gamePath, packet));

    // Another size is another file than the pack was made from (a mod's): the loader reads it.
    if (!found.has_value() || found->Record.size() != size)
    {
        return std::nullopt;
    }

    return std::vector<uint8_t>(found->Record.begin(), found->Record.end());
}

std::filesystem::path MCHdArt::ShapeFileFolder(std::string_view gamePath, std::optional<int32_t> packet)
{
    std::string name(gamePath);
    std::ranges::replace(name, '\\', '/');
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::filesystem::path folder = std::filesystem::path(ShapeFolder) / MCFileSystem::FromUtf8(name);
    return packet.has_value() ? folder / std::to_string(*packet) : folder;
}

std::filesystem::path MCHdArt::FolderOf(const ObjectShapeKey& key)
{
    return std::filesystem::path(ObjectFolder) / MCFileSystem::FromUtf8(key.ShapeFile) /
           std::to_string(key.Appearance) / std::to_string(key.Packet);
}

std::filesystem::path MCHdArt::FolderOf(const CraterShapeKey& key)
{
    return std::filesystem::path(CraterFolder) / MCFileSystem::FromUtf8(key.CraterFile) / std::to_string(key.Packet);
}

std::filesystem::path MCHdArt::FolderOf(const IconShapeKey& key)
{
    return std::filesystem::path(IconFolder) / MCFileSystem::FromUtf8(key.File);
}

std::optional<std::filesystem::path> MCHdArt::FindMovie(std::string_view movie)
{
    if (!Active())
    {
        return std::nullopt;
    }

    // The file's name without its folders (a game path may use either separator) or extension.
    const std::string_view file = movie.substr(movie.find_last_of("/\\") + 1);
    const std::string name = Upper(file.substr(0, file.find_last_of('.')));

    if (name.empty())
    {
        return std::nullopt;
    }

    const std::filesystem::path inPack =
        std::filesystem::path(MovieFolder) / MCFileSystem::FromUtf8(name + std::string(MovieExtension));
    State& state = TheState();
    ReadCampaign(state);
    std::error_code error;

    // Port-only (SPEC-campaigns.md's "HD"): a fan campaign's HD first, then its bases', top down; a movie a package
    // changed and its HD hasn't made plays as the original.
    for (const CampaignLayer& layer : state.CampaignLayers)
    {
        if (layer.Hd.has_value() && std::filesystem::is_regular_file(*layer.Hd / inPack, error))
        {
            return *layer.Hd / inPack;
        }

        if (IsUnmade(layer, inPack))
        {
            return std::nullopt;
        }
    }

    if (const std::filesystem::path path = PackFolder() / inPack; std::filesystem::is_regular_file(path, error))
    {
        return path;
    }

    return std::nullopt;
}
