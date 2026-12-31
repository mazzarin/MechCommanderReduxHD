#include "stdafx.h"
#include "network/MCGameDataHash.h"
#include "abl/MCAblIncludes.h"
#include "lib/MCReleaseData.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCLogisticsShared.h"
#include "platform/MCFileSystem.h"
#include <chrono>
#include <deque>
#include <filesystem>
#include <limits>
// xxHash, header-only: its functions inline in this file alone.
#define XXH_INLINE_ALL
#include "xxhash.h"

/// <summary>
/// Port-only (Redux HD): a context's kept parts (network/MCGameDataHash.h), for a match (the release's copy read, when
/// the game has one) and outside one.
/// </summary>
struct MCKeptDataHashes
{
    /// <summary>
    /// Where a file is read from, for telling a kept part is still its files': a loose file's size and time; an
    /// archive's entry or no file, nothing more (the game's archives and the release's copy are read as they were
    /// opened, OpenGameFastFiles, until the game's session ends).
    /// </summary>
    struct MCFileStamp
    {
        bool Loose = false;
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Time;

        bool operator==(const MCFileStamp&) const = default;
    };

    /// <summary>
    /// Port-only (Redux HD): a file named by a part's rule, and the hash versions (MCDataHashVersion, as bits: VersionBit)
    /// whose rule names it.
    /// </summary>
    struct MCNamed
    {
        std::string Path;
        uint8_t Versions = 0;

        bool operator==(const MCNamed&) const = default;
    };

    /// <summary>Port-only (Redux HD): a file as it was hashed, for the log: its game path, the versions it counts in, its digest.</summary>
    struct MCFileLine
    {
        std::string Path;
        uint8_t Versions = 0;
        /// <summary>Its length and XXH3-64; none: the game hasn't it.</summary>
        std::optional<std::pair<uint64_t, uint64_t>> Digest;
        MCDataFrom From = MCDataFrom::Missing;
    };

    /// <summary>The hash versions a part is laid out at (MCDataHashVersion::V2, V2Stock, V3).</summary>
    static constexpr size_t Versions = 3;

    /// <summary>A part's files as they were hashed.</summary>
    struct MCPart
    {
        /// <summary>The files the part's rule named, in order.</summary>
        std::vector<MCNamed> Named;
        /// <summary>Every file hashed (those named and what they include): its game path and stamp, by key.</summary>
        std::vector<std::pair<std::string, MCFileStamp>> Stamps;
        /// <summary>The files laid out to be hashed (MCDataFiles::AppendTo), at each version (VersionIndex).</summary>
        std::array<std::vector<uint8_t>, Versions> Appended;
        /// <summary>Port-only (Redux HD): every file hashed, by key, for the log (MCKeptDataHashes::Listed).</summary>
        std::vector<MCFileLine> Files;
    };

    /// <summary>Every match's part, by whether the release's copy is read.</summary>
    std::array<std::shared_ptr<const MCPart>, 2> Shared;
    /// <summary>Each mission's own part, by whether the release's copy is read, then the mission file's key.</summary>
    std::array<std::map<std::string, std::shared_ptr<const MCPart>>, 2> Missions;
    /// <summary>
    /// Port-only (Redux HD): the parts whose files the log has listed (their names in the log), each once a session, so
    /// two players' logs name the file that differs.
    /// </summary>
    std::set<std::string> Listed;
    /// <summary>
    /// Port-only (SPEC-campaigns.md): the fan campaign whose data the parts are of (none: the game's own). An archived
    /// file's stamp says only that it's archived, so parts of other data would be taken for these.
    /// </summary>
    std::optional<std::string> Campaign;
};

namespace
{
    using MCFileStamp = MCKeptDataHashes::MCFileStamp;
    using MCKeptPart = MCKeptDataHashes::MCPart;
    using MCNamed = MCKeptDataHashes::MCNamed;
    using MCFileLine = MCKeptDataHashes::MCFileLine;

    /// <summary>Port-only (Redux HD): the versions a part is laid out at, in order (VersionIndex).</summary>
    constexpr std::array<MCDataHashVersion, MCKeptDataHashes::Versions> HashVersions = {
        MCDataHashVersion::V2, MCDataHashVersion::V2Stock, MCDataHashVersion::V3};

    /// <summary>Port-only (Redux HD): <paramref name="version"/>'s place in HashVersions.</summary>
    constexpr size_t VersionIndex(MCDataHashVersion version)
    {
        return static_cast<size_t>(std::ranges::find(HashVersions, version) - HashVersions.begin());
    }

    /// <summary>Port-only (Redux HD): <paramref name="version"/> as a bit of a file's versions (MCNamed::Versions).</summary>
    constexpr uint8_t VersionBit(MCDataHashVersion version)
    {
        return static_cast<uint8_t>(1u << VersionIndex(version));
    }

    /// <summary>Port-only (Redux HD): a file every version counts.</summary>
    constexpr uint8_t AllVersions =
        VersionBit(MCDataHashVersion::V2) | VersionBit(MCDataHashVersion::V2Stock) | VersionBit(MCDataHashVersion::V3);
    /// <summary>Port-only (Redux HD): a file counted from version 3 on (MCDataHashVersion::V3).</summary>
    constexpr uint8_t FromV3 = VersionBit(MCDataHashVersion::V3);
    /// <summary>Port-only (Redux HD): a file version 2 counts, either way it's worked out.</summary>
    constexpr uint8_t InV2 = VersionBit(MCDataHashVersion::V2) | VersionBit(MCDataHashVersion::V2Stock);
    /// <summary>
    /// Port-only (Redux HD): a file of every match's that only a map's or a mod's archive holds: version 2 as released
    /// alone (MCDataHashVersion::V2).
    /// </summary>
    constexpr uint8_t InV2AsReleased = VersionBit(MCDataHashVersion::V2);

    /// <summary>
    /// Port-only (Redux HD): the game's own archives (the stock install's, which the release's copy holds too), by file
    /// name upper-cased: every other (a fan map's, a mod's) is a map's or a mod's own.
    /// </summary>
    constexpr std::array<std::string_view, 5> StockArchives = {"ART.FST", "MISC.FST", "MISSION.FST", "SHAPES.FST",
                                                               "TERRAIN.FST"};

    /// <summary>Port-only (Redux HD): whether <paramref name="archive"/> is one of the game's own (StockArchives).</summary>
    bool IsStockArchive(const MCFastFile& archive)
    {
        std::string name = MCFileSystem::ToUtf8(archive.DiskPath().filename());
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return std::ranges::contains(StockArchives, name);
    }

    /// <summary>
    /// Port-only (Redux HD): a sliced hash's share of a frame (MCDataHashSlice), a quarter, and its least and most: a
    /// 240 Hz frame's share (a fixed slice's millisecond) and a 30 Hz frame's.
    /// </summary>
    constexpr int32_t SliceShare = 4;
    constexpr std::chrono::microseconds LeastSlice{1000};
    constexpr std::chrono::microseconds MostSlice{8000};

    /// <summary>The kind of the editors' backups, which the game never reads.</summary>
    constexpr std::array<std::string_view, 1> BackupKinds = {".BAK"};
    /// <summary>The kinds of a map's pictures (the tactical map's and the briefing's), which only show it.</summary>
    constexpr std::array<std::string_view, 2> PictureKinds = {".TGA", ".GIF"};
    /// <summary>
    /// Port-only (Redux HD): the kind of the map's Redux HD pictures the map editor draws (terrain/MCMapPictures.h's
    /// <c>NAME.tga.hd</c> and <c>NAME.log.hd</c>), which only show it: from version 3 (MCDataHashVersion::V3) not the
    /// map's files, so copies of a map with and without them share a room; version 2 counts them.
    /// </summary>
    constexpr std::array<std::string_view, 1> HdPictureKinds = {".HD"};
    /// <summary>
    /// Port-only (Redux HD): the kinds of a map's files the game reads from TerrainPath besides its pictures (MCTerrain,
    /// MCTerrainTiles, MCMapBlockManager, MCObjectBlockManager, MCScenario's load).
    /// </summary>
    constexpr std::array<std::string_view, 7> ReadMapKinds = {".FIT", ".DAT", ".GMM", ".ELV", ".OBJ", ".BDG", ".PRE"};
    /// <summary>
    /// The mechs' shape data their types read (MCBattleMechType): the hot spots their weapons fire from and how many
    /// a gesture has, their jumps' and falls' heights, their jump jets.
    /// </summary>
    constexpr std::array<std::string_view, 4> ShapeDataKinds = {".HSP", ".INF", ".OUT", ".JMP"};
    /// <summary>The ABL libraries' kind (the scenarios' ABLibraries).</summary>
    constexpr std::array<std::string_view, 1> LibraryKinds = {".ABX"};
    /// <summary>The kinds of ABL's sources: a script, a library, an include; what each includes counts with it.</summary>
    constexpr std::array<std::string_view, 3> ScriptKinds = {".ABL", ".ABX", ".ABI"};
    /// <summary>The game system (MCScenario::LoadGameSystem), under MissionPath.</summary>
    constexpr std::string_view GameSystemFile = "gamesys";
    /// <summary>The multiplayer shop's lists: the Inner Sphere's and the Clans'.</summary>
    constexpr std::array<std::string_view, 2> ShopFiles = {"ispur", "clanpur"};
    /// <summary>The extension of the scenarios and purchase lists, under MissionPath.</summary>
    constexpr std::string_view FitExtension = ".fit";
    /// <summary>The extension of a scenario's script, under MissionPath, and of a pilot's brain, under WarriorPath.</summary>
    constexpr std::string_view ScriptExtension = ".abl";
    /// <summary>
    /// Port-only (Redux HD): a scenario's warriors' block, their count, a warrior's block and its profile's and brain's
    /// keys (MCScenario::LoadWarriors').
    /// </summary>
    constexpr std::string_view WarriorsBlock = "Warriors";
    constexpr std::string_view NumWarriorsKey = "NumWarriors";
    constexpr std::string_view WarriorBlockFormat = "Warrior{}";
    constexpr std::string_view ProfileKey = "Profile";
    constexpr std::string_view BrainKey = "Brain";
    /// <summary>A mission's parts: their block, count and each one's (Part n is its file's Part{n}, MCScenarioPart).</summary>
    constexpr std::string_view PartsBlock = "Parts";
    constexpr std::string_view NumPartsKey = "NumParts";
    constexpr std::string_view PartBlockFormat = "Part{}";
    constexpr std::string_view ObjectProfileKey = "ObjectProfile";
    constexpr std::string_view PlayerPartKey = "PlayerPart";
    /// <summary>A part's profile when it has none (MCScenario's load).</summary>
    constexpr std::string_view NoProfile = "NONE";
    /// <summary>The length hashed for a file the game hasn't (no file is that long).</summary>
    constexpr uint64_t MissingLength = std::numeric_limits<uint64_t>::max();
    /// <summary>What a report says of a file the game hasn't (the original's report too).</summary>
    constexpr uint32_t NoFile = 0;
    /// <summary>What a report says in place of a hash that folds to <see cref="NoFile"/>.</summary>
    constexpr uint32_t ZeroFolded = 1;
    /// <summary>How far a 64-bit hash's top half is shifted onto its bottom half to fold it to 32 bits.</summary>
    constexpr uint32_t FoldShift = std::numeric_limits<uint32_t>::digits;

    /// <summary>Appends <paramref name="word"/> to <paramref name="bytes"/>, little-endian (the same on every machine).</summary>
    void PutWord(std::vector<uint8_t>& bytes, uint64_t word)
    {
        for (size_t i = 0; i < sizeof(word); i++)
        {
            bytes.push_back(static_cast<uint8_t>(word >> (CHAR_BIT * i)));
        }
    }

    /// <summary>
    /// A game path as names compare: <c>\</c> separators, a-z upper-cased (the game ignores their case; as the archives'
    /// index, not the locale's toupper, so every machine makes the same key).
    /// </summary>
    std::string Key(std::string_view gamePath)
    {
        std::string key(gamePath);

        for (char& c : key)
        {
            c = c == '/' ? '\\' : c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        }

        return key;
    }

    /// <summary>Whether <paramref name="key"/> (upper case) ends in one of <paramref name="kinds"/>.</summary>
    bool OfKind(std::string_view key, std::span<const std::string_view> kinds)
    {
        return std::ranges::any_of(kinds, [key](std::string_view kind) { return key.ends_with(kind); });
    }

    /// <summary>
    /// Whose files a folder's listing finds: every match's (the release's own copy's alone in a match, as the match
    /// reads them there), or a mission's own (its map's, which the copy doesn't hold: as the game finds them).
    /// </summary>
    enum class MCListed : uint8_t
    {
        Shared,
        Mission,
    };

    /// <summary>The paths of <paramref name="files"/>, in their keys' order.</summary>
    std::vector<std::string> PathsOf(std::map<std::string, std::string>&& files)
    {
        std::vector<std::string> paths;
        paths.reserve(files.size());

        for (auto& [key, path] : files)
        {
            paths.push_back(std::move(path));
        }

        return paths;
    }

    /// <summary>
    /// The files in game folder <paramref name="folder"/> (ending in <c>\</c>) whose names (upper case, no folder)
    /// <paramref name="wanted"/> takes, as the game finds them: the loose ones (the user folder's and the install's)
    /// and every open archive's. By key, each once.
    /// </summary>
    /// Port-only (Redux HD): of the archives, those <paramref name="archives"/> takes (none given: every one).
    std::vector<std::string> FolderFiles(std::string_view folder, const std::function<bool(std::string_view)>& wanted,
                                         MCListed listed = MCListed::Shared,
                                         const std::function<bool(const MCFastFile&)>& archives = nullptr)
    {
        const std::string folderKey = Key(folder);
        std::map<std::string, std::string> files;

        const auto add = [&](std::string_view name)
        {
            if (const std::string nameKey = Key(name); wanted(nameKey))
            {
                files.try_emplace(folderKey + nameKey, GamePath(folder, name, ""));
            }
        };

        // Port-only (Redux HD): a match plays the release's own copy (lib/MCReleaseData.h), whatever the game folder
        // holds beside it.
        if (listed == MCListed::Shared && MCReleaseData::Playing())
        {
            for (const std::string& name : MCReleaseData::NamesIn(folder, archives))
            {
                add(name);
            }

            return PathsOf(std::move(files));
        }

        for (const std::string& name : MCFileSystem::FindFiles(GamePath(folder, "*", "")))
        {
            // Port-only (Redux HD): an added map's units and pilots are its own, as a map's archive's are.
            if (listed == MCListed::Mission || !MCFileSystem::IsAddedFile(GamePath(folder, name, "")))
            {
                add(name);
            }
        }

        for (const std::unique_ptr<MCFastFile>& fastFile : MCGameContext::Current().FastFiles().Files())
        {
            if (archives != nullptr && !archives(*fastFile))
            {
                continue;
            }

            for (const MCFileEntry& entry : fastFile->GetEntries())
            {
                if (const std::string key = Key(entry.GetName()); key.size() > folderKey.size() &&
                                                                  key.starts_with(folderKey) &&
                                                                  key.find('\\', folderKey.size()) == std::string::npos)
                {
                    add(entry.GetName().substr(folderKey.size()));
                }
            }
        }

        return PathsOf(std::move(files));
    }

    /// <summary>The folder of <paramref name="gamePath"/> with its <c>\</c> (none: empty), as ABL takes a module's.</summary>
    std::string_view Folder(std::string_view gamePath)
    {
        const size_t slash = gamePath.rfind('\\');
        return slash == std::string_view::npos ? std::string_view() : gamePath.substr(0, slash + 1);
    }

    /// <summary>A file's length and XXH3-64 of its contents.</summary>
    struct MCFileDigest
    {
        uint64_t Length = 0;
        uint64_t Hash = 0;
    };

    /// <summary>
    /// <paramref name="gamePath"/>'s stamp as MCFile::Open would find it now; none when it's held in memory (a file the
    /// game put, a test's), which has no time.
    /// </summary>
    std::optional<MCFileStamp> StampOf(std::string_view gamePath)
    {
        if (MCFileSystem::PutsImage(gamePath))
        {
            return std::nullopt;
        }

        const MCReleaseData::MCHeld held = MCReleaseData::Find(gamePath);

        if (held.InArchive)
        {
            return MCFileStamp{};
        }

        std::error_code error;
        const std::filesystem::directory_entry entry(
            held.Loose.has_value() ? *held.Loose : MCFileSystem::Resolve(gamePath), error);

        if (!error && entry.is_regular_file(error))
        {
            const std::uintmax_t size = entry.file_size(error);
            const std::filesystem::file_time_type time = entry.last_write_time(error);

            if (!error)
            {
                return MCFileStamp{.Loose = true, .Size = size, .Time = time};
            }
        }

        // The copy's loose file gone reads as none (MCFile::Open); otherwise a test's in memory, or an archive's.
        if (!held && MCFileSystem::FindImage(gamePath).has_value())
        {
            return std::nullopt;
        }

        return MCFileStamp{};
    }

    /// <summary>
    /// Port-only (Redux HD): where <paramref name="gamePath"/>, stamped <paramref name="stamp"/> (StampOf), is read from.
    /// </summary>
    MCDataFrom FromOf(std::string_view gamePath, const std::optional<MCFileStamp>& stamp)
    {
        if (!stamp.has_value())
        {
            return MCDataFrom::Made;
        }

        if (MCReleaseData::Find(gamePath))
        {
            return MCDataFrom::Release;
        }

        if (stamp->Loose)
        {
            return MCDataFrom::Loose;
        }

        const std::string key = Key(gamePath);

        for (const std::unique_ptr<MCFastFile>& archive : MCGameContext::Current().FastFiles().Files())
        {
            if (archive->Find(key).has_value())
            {
                return IsStockArchive(*archive) ? MCDataFrom::Stock : MCDataFrom::Added;
            }
        }

        return MCDataFrom::Missing;
    }

    /// <summary>Whether <paramref name="until"/> (none: never) has come.</summary>
    bool Late(std::optional<std::chrono::steady_clock::time_point> until)
    {
        return until.has_value() && std::chrono::steady_clock::now() >= *until;
    }

    /// <summary>
    /// A part's files, each counted once, by key: its game path and its digest (none: the game hasn't it). Added by
    /// name, then read (<see cref="Read"/>), a slice at a time if need be.
    /// </summary>
    class MCDataFiles
    {
    public:
        /// <summary>
        /// Adds <paramref name="gamePath"/> (not a backup), to be read as the game finds it then, and for a script what
        /// it includes, its own folder the module's.
        /// </summary>
        /// Port-only (Redux HD): in the hash at <paramref name="versions"/> (VersionBit's), and what it includes with it.
        void Add(std::string_view gamePath, uint8_t versions = AllVersions)
        {
            _Named.push_back({.Path = std::string(gamePath), .Versions = versions});
            _ToRead.push_back(
                {.Path = std::string(gamePath), .ModuleFolder = std::string(Folder(gamePath)), .Versions = versions});
        }

        /// <summary>The files added by name, in order (what their scripts include follows from them).</summary>
        [[nodiscard]] const std::vector<MCNamed>& Named() const { return _Named; }

        /// <summary>
        /// Reads the files added, and what their scripts include, a file at least, until <paramref name="until"/> (none:
        /// to the end); whether every one is read.
        /// </summary>
        bool Read(std::optional<std::chrono::steady_clock::time_point> until)
        {
            while (!_ToRead.empty())
            {
                const MCToRead next = std::move(_ToRead.front());
                _ToRead.pop_front();
                ReadFile(next);

                if (!_ToRead.empty() && Late(until))
                {
                    return false;
                }
            }

            return true;
        }

        /// <summary>How many files were read.</summary>
        [[nodiscard]] size_t FilesRead() const { return _FilesRead; }

        /// <summary>The number of files.</summary>
        [[nodiscard]] size_t Count() const { return _Files.size(); }

        /// <summary>The game paths of the files in the hash at <paramref name="version"/>, by key.</summary>
        [[nodiscard]] std::vector<std::string> Paths(MCDataHashVersion version) const
        {
            std::vector<std::string> paths;
            paths.reserve(_Files.size());

            for (const auto& [key, file] : _Files)
            {
                if ((file.Versions & VersionBit(version)) != 0)
                {
                    paths.push_back(file.Path);
                }
            }

            return paths;
        }

        /// <summary>Port-only (Redux HD): every file as it was hashed, by key, for the log.</summary>
        [[nodiscard]] std::vector<MCFileLine> Lines() const
        {
            std::vector<MCFileLine> lines;
            lines.reserve(_Files.size());

            for (const auto& [key, file] : _Files)
            {
                lines.push_back({.Path = file.Path,
                                 .Versions = file.Versions,
                                 .Digest = file.Digest.has_value()
                                               ? std::optional(std::pair(file.Digest->Length, file.Digest->Hash))
                                               : std::nullopt,
                                 .From = file.From});
            }

            return lines;
        }

        /// <summary>
        /// Port-only (Redux HD): every file's game path and stamp as it was read, by key; none when one is held in
        /// memory.
        /// </summary>
        [[nodiscard]] std::optional<std::vector<std::pair<std::string, MCFileStamp>>> Stamps() const
        {
            std::vector<std::pair<std::string, MCFileStamp>> stamps;
            stamps.reserve(_Files.size());

            for (const auto& [key, file] : _Files)
            {
                if (!file.Stamp.has_value())
                {
                    return std::nullopt;
                }

                stamps.emplace_back(file.Path, *file.Stamp);
            }

            return stamps;
        }

        /// <summary>The files' lengths together (for the log).</summary>
        [[nodiscard]] uint64_t Bytes() const
        {
            uint64_t bytes = 0;

            for (const auto& [key, file] : _Files)
            {
                bytes += file.Digest.has_value() ? file.Digest->Length : 0;
            }

            return bytes;
        }

        /// <summary>
        /// Appends the files in the hash at <paramref name="version"/> to <paramref name="hashed"/>, in key order: each
        /// key, a 0, then the length and hash of what the game finds (little-endian; <see cref="MissingLength"/> and 0
        /// for a file it hasn't).
        /// </summary>
        void AppendTo(std::vector<uint8_t>& hashed, MCDataHashVersion version) const
        {
            for (const auto& [key, file] : _Files)
            {
                if ((file.Versions & VersionBit(version)) == 0)
                {
                    continue;
                }

                hashed.insert(hashed.end(), key.begin(), key.end());
                hashed.push_back(0);
                PutWord(hashed, file.Digest.has_value() ? file.Digest->Length : MissingLength);
                PutWord(hashed, file.Digest.has_value() ? file.Digest->Hash : 0);
            }
        }

    private:
        /// <summary>A file of the part.</summary>
        struct MCDataFile
        {
            std::string Path;
            std::optional<MCFileDigest> Digest;
            /// <summary>Port-only (Redux HD): where it was read from (none: held in memory).</summary>
            std::optional<MCFileStamp> Stamp;
            /// <summary>Port-only (Redux HD): the hash versions it counts in (VersionBit's), every way it was reached.</summary>
            uint8_t Versions = 0;
            MCDataFrom From = MCDataFrom::Missing;
        };

        /// <summary>
        /// A file still to read: its game path, the folder of the module it's a source of, and (port-only, Redux HD) the
        /// versions that reach it.
        /// </summary>
        struct MCToRead
        {
            std::string Path;
            std::string ModuleFolder;
            uint8_t Versions = AllVersions;
            /// <summary>Whether a script includes it: ABL reads it as a source, whatever its ending.</summary>
            bool Included = false;
        };

        /// <summary>Reads <paramref name="toRead"/> into the hash at its versions.</summary>
        void ReadFile(const MCToRead& toRead)
        {
            const std::string& gamePath = toRead.Path;
            const std::string& moduleFolder = toRead.ModuleFolder;
            const uint8_t versions = toRead.Versions;
            const std::string key = Key(gamePath);
            const bool isSource = toRead.Included || OfKind(key, ScriptKinds);

            if (OfKind(key, BackupKinds))
            {
                return;
            }

            // A source is read for its includes once for each module folder it is a part of (#include_ follows it), and
            // the versions that reach it (its includes count in each).
            if (isSource && !_Scanned.insert(std::format("{}|{}|{}", key, Key(moduleFolder), versions)).second)
            {
                return;
            }

            auto [file, added] = _Files.try_emplace(key, MCDataFile{.Path = std::string(gamePath)});
            file->second.Versions |= versions;

            if (!added && !isSource)
            {
                return;
            }

            // Stamped before it's read, so a file changed meanwhile reads as changed the next time.
            file->second.Stamp = StampOf(gamePath);
            file->second.From = FromOf(gamePath, file->second.Stamp);
            _FilesRead++;
            MCFile reader;

            if (reader.Open(gamePath) != 0)
            {
                return;
            }

            std::vector<uint8_t> contents(reader.GetLength());
            contents.resize(static_cast<size_t>(std::max(reader.Read(contents), 0)));
            file->second.Digest =
                MCFileDigest{.Length = contents.size(), .Hash = XXH3_64bits(contents.data(), contents.size())};

            // Read next, in order, each with what it includes before the one after it (the order a file is first
            // found in names it in Paths).
            if (isSource)
            {
                std::vector<MCToRead> includes;

                const std::string_view source(reinterpret_cast<const char*>(contents.data()), contents.size());

                for (std::string& included : MCAblIncludes(source, moduleFolder))
                {
                    includes.push_back({.Path = std::move(included),
                                        .ModuleFolder = moduleFolder,
                                        .Versions = versions,
                                        .Included = true});
                }

                _ToRead.insert(_ToRead.begin(), std::make_move_iterator(includes.begin()),
                               std::make_move_iterator(includes.end()));
            }
        }

        /// <summary>The files by key (sorted, so every game hashes them in the same order).</summary>
        std::map<std::string, MCDataFile> _Files;
        /// <summary>The sources read for their includes: key and module folder.</summary>
        std::set<std::string> _Scanned;
        /// <summary>The files added by name.</summary>
        std::vector<MCNamed> _Named;
        /// <summary>The files still to read, first to last.</summary>
        std::deque<MCToRead> _ToRead;
        /// <summary>How many were read.</summary>
        size_t _FilesRead = 0;
    };

    /// <summary>Every match's gameplay files (the rule is in network/MCGameDataHash.h), added to be read.</summary>
    MCDataFiles SharedFiles()
    {
        MCDataFiles files;

        // Port-only (Redux HD): those only a map's or a mod's archive holds (not the game's own, StockArchives, nor a
        // loose file) in version 2 as released alone (0.8.2's Starbase brings pilots' brains): a map's archive changed
        // every match's data, so games with different maps differed on every map.
        const auto add = [&files](std::string_view folder, const std::function<bool(std::string_view)>& wanted)
        {
            std::set<std::string> stock;

            for (const std::string& path : FolderFiles(folder, wanted, MCListed::Shared, IsStockArchive))
            {
                stock.insert(Key(path));
            }

            for (const std::string& path : FolderFiles(folder, wanted))
            {
                files.Add(path, stock.contains(Key(path)) ? AllVersions : InV2AsReleased);
            }
        };

        const auto all = [](std::string_view) { return true; };
        const auto ofKinds = [](std::span<const std::string_view> kinds)
        { return [kinds](std::string_view name) { return OfKind(name, kinds); }; };

        for (const std::string& folder : {std::cref(ObjectPath), std::cref(WarriorPath), std::cref(ProfilePath)})
        {
            add(folder, all);
        }

        files.Add(GamePath(MissionPath, GameSystemFile, FitExtension));
        add(MissionPath, ofKinds(LibraryKinds));
        add(ShapesPath, ofKinds(ShapeDataKinds));
        return files;
    }

    /// <summary>The kinds of a map's files a report may name (the reports service's MAP_KIND is this list and the
    /// other).</summary>
    constexpr std::array<std::string_view, 11> MapFileKinds = {"bdg", "bin", "dat", "elv", "fit", "gmm",
                                                               "lst", "map", "new", "obj", "pre"};
    constexpr std::string_view OtherMapFileKind = "other";

    /// <summary>
    /// Port-only (Redux HD): the kind of <paramref name="path"/>, a file of the map <paramref name="map"/>, as a report may
    /// say it (MCScenarioDataHashes::MCMapFile).
    /// </summary>
    std::string MapFileKind(std::string_view path, std::string_view map)
    {
        const std::string key = Key(path);
        const auto found =
            std::ranges::find_if(MapFileKinds, [&](std::string_view kind)
                                 { return key == Key(GamePath(TerrainPath, map, std::format(".{}", kind))); });
        return std::string(found != MapFileKinds.end() ? *found : OtherMapFileKind);
    }

    /// <summary>
    /// The gameplay files of the map <paramref name="map"/> (a scenario's TerrainFileName): every file in TerrainPath
    /// named after it (the map's own name before the first dot), but its pictures; port-only (Redux HD): its Redux HD
    /// pictures in version 2 alone (HdPictureKinds), and on a map the release's copy holds, which a match reads there,
    /// a file the copy lacks only when it's of a kind the game reads (ReadMapKinds).
    /// </summary>
    void AddMapFiles(MCDataFiles& files, std::string_view map)
    {
        if (map.empty())
        {
            return;
        }

        const std::string prefix = Key(map) + '.';
        const std::vector<std::string> paths = FolderFiles(
            TerrainPath, [&prefix](std::string_view name)
            { return name.starts_with(prefix) && !OfKind(name, PictureKinds); }, MCListed::Mission);

        const auto ofTheCopy = [](const std::string& path) { return static_cast<bool>(MCReleaseData::Find(path)); };
        const bool mapOfTheCopy = std::ranges::any_of(paths, ofTheCopy);
        // As the game opens each: the map's name and the kind, nothing between ("m0101.old.fit" is never read).
        const auto isRead = [map](const std::string& key)
        {
            return std::ranges::any_of(ReadMapKinds, [&](std::string_view kind)
                                       { return key == Key(GamePath(TerrainPath, map, kind)); });
        };

        for (const std::string& path : paths)
        {
            const std::string key = Key(path);

            if (mapOfTheCopy && !ofTheCopy(path) && !isRead(key))
            {
                SDL_Log("Game data: %s isn't counted: it's not the release's, and the game never reads it",
                        path.c_str());
                continue;
            }

            files.Add(path, OfKind(key, HdPictureKinds) ? InV2 : AllVersions);
        }
    }

    /// <summary>
    /// The gameplay files of scenario <paramref name="scenarioName"/> (data\missions\&lt;name&gt;.fit), added to be read
    /// but for its map's: itself, its script, brain parameter file, pilots and computer units' profiles.
    /// </summary>
    /// <returns>Its map's name; empty for one that names none or doesn't open.</returns>
    std::string AddScenarioFiles(MCDataFiles& files, const std::string& scenarioName)
    {
        const std::string scenarioPath = GamePath(MissionPath, scenarioName, FitExtension);
        files.Add(scenarioPath);
        MCFitIniFile scenario;

        if (scenario.Open(scenarioPath) != 0)
        {
            return {};
        }

        if (scenario.SeekBlock("Script") == 0)
        {
            if (const MCFitResult<std::string> script = scenario.Read<std::string>("ScenarioScript"))
            {
                files.Add(GamePath(MissionPath, *script, ScriptExtension));
            }
        }

        // Port-only (Redux HD): its pilots' orders (the map editor's <mission>Params), which a match map's computer
        // units play (MCReadComputerUnits): a map's own file, which the release's copy doesn't hold. From version 3 on
        // (MCDataHashVersion::V3): a match played without them before.
        std::optional<uint32_t> numWarriors;

        if (scenario.SeekBlock(WarriorsBlock) == 0)
        {
            if (const MCFitResult<std::string> orders = scenario.Read<std::string>("BrainParameterFile"))
            {
                files.Add(GamePath(WarriorPath, *orders, FitExtension), FromV3);
            }

            numWarriors = scenario.Read<uint32_t>(NumWarriorsKey).value_or(0);
        }

        // Port-only (Redux HD): from version 3, its pilots' profiles and brains (MCScenario::LoadWarriors), which a
        // map's own archive may bring (the Starbase's): its own, every match's part holding the game's own alone. Up to
        // the first pilot the mission lacks, where its load stops (fatal there), so a NumWarriors past its blocks (a
        // damaged map's 4294967295) never holds the hash.
        for (uint32_t warrior = 1; warrior <= numWarriors.value_or(0); warrior++)
        {
            if (scenario.SeekBlock(std::format(WarriorBlockFormat, warrior)) != 0)
            {
                break;
            }

            if (const MCFitResult<std::string> profile = scenario.Read<std::string>(ProfileKey))
            {
                files.Add(GamePath(WarriorPath, *profile, FitExtension), FromV3);
            }

            if (const MCFitResult<std::string> brain = scenario.Read<std::string>(BrainKey))
            {
                files.Add(GamePath(WarriorPath, *brain, ScriptExtension), FromV3);
            }
        }

        // Port-only (Redux HD): from version 3, its computer units' profiles (each part's ObjectProfile, which
        // MCScenario loads from the profiles' folder), which a map's own archive may bring too; a player's part's unit
        // is the player's own. Up to the first part the mission lacks, as the pilots are.
        const uint32_t numParts =
            scenario.SeekBlock(PartsBlock) == 0 ? scenario.Read<uint32_t>(NumPartsKey).value_or(0) : 0;

        for (uint32_t part = 1; part <= numParts; part++)
        {
            if (scenario.SeekBlock(std::format(PartBlockFormat, part)) != 0)
            {
                break;
            }

            const MCFitResult<std::string> profile = scenario.Read<std::string>(ObjectProfileKey);

            if (profile && *profile != NoProfile && !scenario.Read<bool>(PlayerPartKey).value_or(false))
            {
                files.Add(GamePath(ProfilePath, *profile, FitExtension), FromV3);
            }
        }

        return scenario.SeekBlock("TerrainSystem") == 0 ? scenario.Read<std::string>("TerrainFileName").value_or("")
                                                        : std::string();
    }

    /// <summary>
    /// Mission file <paramref name="missionFile"/>'s gameplay files, by what it names as the game reads it
    /// (MCLogistics::LoadCampaign, MCScenario::Load): itself, its purchase list, its scenario, the scenario's script,
    /// brain parameter file (port-only, Redux HD: version 3's) and map, added to be read. A file that can't be read names
    /// nothing more.
    /// </summary>
    MCDataFiles MissionFiles(std::string_view missionFile)
    {
        MCDataFiles files;
        files.Add(missionFile);
        MCPacketFile packets;
        MCFitIniFile mission;

        if (packets.Open(missionFile) != 0 || packets.SeekPacket(0) != 0 ||
            mission.Open(packets, static_cast<uint32_t>(packets.GetPacketSize())) != 0)
        {
            return files;
        }

        if (mission.SeekBlock("General") == 0)
        {
            files.Add(GamePath(MissionPath, MPPurchaseFileName(mission), FitExtension));

            // The shop's lists, by the team's tech base (MCLogistics' multiplayer setup): the file above gives only the
            // pilots' prices.
            for (const std::string_view shop : ShopFiles)
            {
                files.Add(GamePath(MissionPath, shop, FitExtension));
            }
        }

        if (mission.SeekBlock("Multiplayer") != 0)
        {
            return files;
        }

        const MCFitResult<std::string> scenarioName = mission.Read<std::string>("MissionName");

        if (!scenarioName.has_value())
        {
            return files;
        }

        AddMapFiles(files, AddScenarioFiles(files, *scenarioName));
        return files;
    }

    /// <summary>
    /// Port-only (Redux HD): one part's hash worked out a slice at a time, or found kept: its files named, then each
    /// kept file's stamp checked (named as before), else every file read.
    /// </summary>
    class MCPartHash
    {
    public:
        /// <param name="kept">Where the part is kept (the store outlives the part's hash).</param>
        /// <param name="name">Names the part's files.</param>
        /// <param name="what">The part, for the log (and the key its files are listed by, MCKeptDataHashes::Listed).</param>
        MCPartHash(std::shared_ptr<const MCKeptPart>& kept, std::function<MCDataFiles()> name, std::string what)
            : _Kept(kept), _Name(std::move(name)), _What(std::move(what))
        {
        }

        /// <summary>
        /// Works on the part, a step at least, until <paramref name="until"/> (none: to the end); the part as hashed once
        /// it's worked out.
        /// </summary>
        std::shared_ptr<const MCKeptPart> Step(std::optional<std::chrono::steady_clock::time_point> until)
        {
            if (_Done != nullptr)
            {
                return _Done;
            }

            const auto start = std::chrono::steady_clock::now();
            _Steps++;
            std::shared_ptr<const MCKeptPart> done = Work(until);
            _Spent += std::chrono::steady_clock::now() - start;

            if (done == nullptr)
            {
                return nullptr;
            }

            if (_Files->FilesRead() != 0)
            {
                const std::chrono::duration<double, std::milli> spent = _Spent;
                SDL_Log("Game data: %s: %zu files (%llu bytes) hashed in %.1f ms over %d frames", _What.c_str(),
                        _Files->Count(), static_cast<unsigned long long>(_Files->Bytes()), spent.count(), _Steps);
            }

            _Done = std::move(done);
            return _Done;
        }

        /// <summary>How many files were read for it so far.</summary>
        [[nodiscard]] size_t FilesRead() const { return _Files.has_value() ? _Files->FilesRead() : 0; }

        /// <summary>The part, as the log names it.</summary>
        [[nodiscard]] const std::string& What() const { return _What; }

        /// <summary>Port-only (Redux HD): the part as hashed, once it's worked out.</summary>
        [[nodiscard]] const std::shared_ptr<const MCKeptPart>& Done() const { return _Done; }

    private:
        /// <summary><see cref="Step"/>'s work.</summary>
        std::shared_ptr<const MCKeptPart> Work(std::optional<std::chrono::steady_clock::time_point> until)
        {
            if (!_Files.has_value())
            {
                _Files = _Name();

                // Taken now, so a part kept by another's hash meanwhile is checked whole.
                if (_Kept != nullptr && _Kept->Named == _Files->Named())
                {
                    _Checking = _Kept;
                }

                if (Late(until))
                {
                    return nullptr;
                }
            }

            while (_Checking != nullptr && _Checked < _Checking->Stamps.size())
            {
                const auto& [path, stamp] = _Checking->Stamps[_Checked++];

                if (StampOf(path) != stamp)
                {
                    SDL_Log("Game data: %s: %s changed, hashed again", _What.c_str(), path.c_str());
                    _Checking.reset();
                    break;
                }

                if (_Checked < _Checking->Stamps.size() && Late(until))
                {
                    return nullptr;
                }
            }

            if (_Checking != nullptr)
            {
                return _Checking;
            }

            if (!_Files->Read(until))
            {
                return nullptr;
            }

            auto part = std::make_shared<MCKeptPart>();
            part->Named = _Files->Named();

            for (const MCDataHashVersion version : HashVersions)
            {
                _Files->AppendTo(part->Appended[VersionIndex(version)], version);
            }

            part->Files = _Files->Lines();

            // A file held in memory has no time to tell it's the same by: such a part is hashed again each time.
            if (std::optional stamps = _Files->Stamps(); stamps.has_value())
            {
                part->Stamps = std::move(*stamps);
                _Kept = part;
            }
            else
            {
                _Kept.reset();
            }

            return part;
        }

        std::shared_ptr<const MCKeptPart>& _Kept;
        std::function<MCDataFiles()> _Name;
        std::string _What;
        /// <summary>The files named, read if need be.</summary>
        std::optional<MCDataFiles> _Files;
        /// <summary>The kept part being checked, and how many of its files are.</summary>
        std::shared_ptr<const MCKeptPart> _Checking;
        size_t _Checked = 0;
        std::shared_ptr<const MCKeptPart> _Done;
        /// <summary>For the log: the time worked and the steps (frames) it took.</summary>
        std::chrono::steady_clock::duration _Spent{};
        int32_t _Steps = 0;
    };

    /// <summary>The current context's kept parts, made the first time, and again as the data changes to a fan campaign's or back.</summary>
    std::shared_ptr<MCKeptDataHashes> KeptHashes()
    {
        std::shared_ptr<MCKeptDataHashes>& kept = MCGameContext::Current().KeptDataHashes();

        if (std::optional<std::string> campaign = MCFanCampaign::InPlayId();
            kept == nullptr || kept->Campaign != campaign)
        {
            kept = std::make_shared<MCKeptDataHashes>();
            kept->Campaign = std::move(campaign);
        }

        return kept;
    }

    /// <summary>Every match's part's hash, kept in <paramref name="kept"/> as the release's copy is read or not.</summary>
    MCPartHash SharedPart(MCKeptDataHashes& kept, bool playing)
    {
        return MCPartHash(kept.Shared[playing ? 1 : 0], SharedFiles, "shared gameplay files");
    }

    /// <summary>XXH3-64 of a part's files as laid out at <paramref name="version"/>.</summary>
    uint64_t HashOf(const MCKeptPart& part, MCDataHashVersion version)
    {
        const std::vector<uint8_t>& appended = part.Appended[VersionIndex(version)];
        return XXH3_64bits(appended.data(), appended.size());
    }

    /// <summary>
    /// Port-only (Redux HD): what a report says at <paramref name="version"/> of the parts <paramref name="shared"/> and
    /// <paramref name="mission"/>: the shared part's hash, then the mission's files, hashed and folded to 32 bits, never
    /// <see cref="NoFile"/>.
    /// </summary>
    uint32_t ReportOf(const MCKeptPart& shared, const MCKeptPart& mission, MCDataHashVersion version)
    {
        const std::vector<uint8_t>& files = mission.Appended[VersionIndex(version)];
        std::vector<uint8_t> hashed;
        hashed.reserve(sizeof(uint64_t) + files.size());
        PutWord(hashed, HashOf(shared, version));
        hashed.insert(hashed.end(), files.begin(), files.end());
        const uint64_t hash = XXH3_64bits(hashed.data(), hashed.size());
        const auto folded = static_cast<uint32_t>(hash ^ (hash >> FoldShift));
        return folded != NoFile ? folded : ZeroFolded;
    }

    /// <summary>
    /// Port-only (Redux HD): logs part <paramref name="part"/>'s files (named <paramref name="what"/>), once a session
    /// each (<paramref name="kept"/>'s Listed), in one block: a line each of its game path, length (- for none) and
    /// XXH3-64, and the versions it counts in where not every one, so two players' logs name the file that differs.
    /// </summary>
    void ListFiles(MCKeptDataHashes& kept, const std::string& what, const MCKeptPart& part)
    {
        constexpr std::string_view MissingText = "-";

        if (!kept.Listed.insert(what).second)
        {
            return;
        }

        std::string block;

        for (const MCFileLine& file : part.Files)
        {
            const std::string_view only = file.Versions == AllVersions      ? ""
                                          : file.Versions == FromV3         ? " v3"
                                          : file.Versions == InV2AsReleased ? " v2 as released"
                                                                            : " v2";
            block += file.Digest.has_value()
                         ? std::format("\n  {} {} {:016x}{}", file.Path, file.Digest->first, file.Digest->second, only)
                         : std::format("\n  {} {} 0{}", file.Path, MissingText, only);
        }

        SDL_Log("Game data: %s: %zu files (path, length, XXH3):%s", what.c_str(), part.Files.size(), block.c_str());
    }
}

/// <summary>Port-only (Redux HD): a report's work: the mission file looked for, then the two parts.</summary>
struct MCDataHashJob::MCWork
{
    MCWork(std::string_view missionFile, std::shared_ptr<MCKeptDataHashes> kept, bool playing)
        : MissionFile(missionFile)
        , Playing(playing)
        , Kept(std::move(kept))
        , Shared(SharedPart(*Kept, playing))
        , Mission(
              Kept->Missions[playing ? 1 : 0][Key(missionFile)], [file = MissionFile] { return MissionFiles(file); },
              MissionFile)
    {
    }

    std::string MissionFile;
    /// <summary>Whether the release's copy is read for it.</summary>
    bool Playing = false;
    /// <summary>The context's kept parts, held while the job works on them.</summary>
    std::shared_ptr<MCKeptDataHashes> Kept;
    /// <summary>Whether the mission file is there (none: not looked for yet).</summary>
    std::optional<bool> Found;
    MCPartHash Shared;
    MCPartHash Mission;
    std::optional<MCDataHashes> Report;
};

MCDataHashJob::MCDataHashJob(std::string_view missionFile)
    : _Work(std::make_unique<MCWork>(missionFile, KeptHashes(), MCReleaseData::Playing()))
{
}

MCDataHashJob::~MCDataHashJob() = default;
MCDataHashJob::MCDataHashJob(MCDataHashJob&&) noexcept = default;
MCDataHashJob& MCDataHashJob::operator=(MCDataHashJob&&) noexcept = default;

const std::string& MCDataHashJob::MissionFile() const
{
    return _Work->MissionFile;
}

std::optional<MCDataHashes> MCDataHashJob::Step(std::chrono::steady_clock::duration budget)
{
    return Run(std::chrono::steady_clock::now() + budget);
}

MCDataHashes MCDataHashJob::Finish()
{
    // Worked to the end, every part is done, so the report is there.
    return Run(std::nullopt).value_or(MCDataHashes{});
}

std::optional<MCDataHashes> MCDataHashJob::Run(std::optional<std::chrono::steady_clock::time_point> until)
{
    MCWork& work = *_Work;

    if (work.Report.has_value())
    {
        return work.Report;
    }

    if (!work.Found.has_value())
    {
        MCFile file;
        work.Found = file.Open(work.MissionFile) == 0;

        if (!*work.Found)
        {
            work.Report = MCDataHashes{.V2 = NoFile, .V2Stock = NoFile, .V3 = NoFile};
            SDL_Log("Game data: %s: the game hasn't it", work.MissionFile.c_str());
            return work.Report;
        }
    }

    // The mission's part goes on in the same step (a file at least), so a step always gets somewhere.
    const std::shared_ptr<const MCKeptPart> shared = work.Shared.Step(until);

    if (shared == nullptr)
    {
        return std::nullopt;
    }

    const std::shared_ptr<const MCKeptPart> mission = work.Mission.Step(until);

    if (mission == nullptr)
    {
        return std::nullopt;
    }

    work.Report = MCDataHashes{.V2 = ReportOf(*shared, *mission, MCDataHashVersion::V2),
                               .V2Stock = ReportOf(*shared, *mission, MCDataHashVersion::V2Stock),
                               .V3 = ReportOf(*shared, *mission, MCDataHashVersion::V3)};
    // Port-only (Redux HD): each part's hash and the report's at each version, and once a session each part's files.
    SDL_Log("Game data: %s: shared %016llx (v2 as released %016llx), mission v2 %016llx v3 %016llx; report v2 %08x "
            "(as released %08x) v3 %08x",
            work.MissionFile.c_str(), static_cast<unsigned long long>(HashOf(*shared, MCDataHashVersion::V3)),
            static_cast<unsigned long long>(HashOf(*shared, MCDataHashVersion::V2)),
            static_cast<unsigned long long>(HashOf(*mission, MCDataHashVersion::V2)),
            static_cast<unsigned long long>(HashOf(*mission, MCDataHashVersion::V3)), work.Report->V2Stock,
            work.Report->V2, work.Report->V3);
    ListFiles(*work.Kept, work.Shared.What(), *shared);
    ListFiles(*work.Kept, work.Mission.What(), *mission);
    return work.Report;
}

MCDataSaid MCDataHashJob::Said() const
{
    const MCWork& work = *_Work;
    const std::shared_ptr<const MCKeptPart>& shared = work.Shared.Done();
    const std::shared_ptr<const MCKeptPart>& mission = work.Mission.Done();
    MCDataSaid said{.Release = static_cast<uint32_t>(MCReleaseData::Release()), .Copy = work.Playing};

    if (shared == nullptr || mission == nullptr)
    {
        return said;
    }

    said.Shared = HashOf(*shared, MCDataHashVersion::V3);
    said.Mission = HashOf(*mission, MCDataHashVersion::V3);
    said.Files.reserve(mission->Files.size() + shared->Files.size());
    // A file in both parts (a pilot the mission names) once.
    std::set<std::string> missions;
    // Nowhere in a match that reads the whole release: a file the release hasn't, as every game's scripts name some.
    const bool allThere = work.Playing && MCReleaseData::Whole();

    for (const std::shared_ptr<const MCKeptPart>& part : {mission, shared})
    {
        for (const MCFileLine& file : part->Files)
        {
            if ((file.Versions & FromV3) == 0 ||
                (part == mission ? !missions.insert(Key(file.Path)).second : missions.contains(Key(file.Path))))
            {
                continue;
            }

            if (allThere && !file.Digest.has_value())
            {
                continue;
            }

            const auto [length, hash] = file.Digest.value_or(std::pair<uint64_t, uint64_t>());
            said.Files.push_back({.Path = file.Path,
                                  .From = file.Digest.has_value() ? file.From : MCDataFrom::Missing,
                                  .Length = static_cast<uint32_t>(length),
                                  .Hash = static_cast<uint32_t>(hash)});
        }
    }

    return said;
}

size_t MCDataHashJob::FilesRead() const
{
    return _Work->Shared.FilesRead() + _Work->Mission.FilesRead();
}

/// <summary>Port-only (Redux HD): the shared part's work, the kept parts held while it works on them.</summary>
struct MCSharedDataHashJob::MCWork
{
    MCWork(std::shared_ptr<MCKeptDataHashes> kept, bool playing)
        : Kept(std::move(kept)), Shared(SharedPart(*Kept, playing))
    {
    }

    std::shared_ptr<MCKeptDataHashes> Kept;
    MCPartHash Shared;
};

MCSharedDataHashJob::MCSharedDataHashJob() : _Work(std::make_unique<MCWork>(KeptHashes(), MCReleaseData::Playing()))
{
}

MCSharedDataHashJob::~MCSharedDataHashJob() = default;
MCSharedDataHashJob::MCSharedDataHashJob(MCSharedDataHashJob&&) noexcept = default;
MCSharedDataHashJob& MCSharedDataHashJob::operator=(MCSharedDataHashJob&&) noexcept = default;

bool MCSharedDataHashJob::Step(std::chrono::steady_clock::duration budget)
{
    return _Work->Shared.Step(std::chrono::steady_clock::now() + budget) != nullptr;
}

void MCSharedDataHashJob::Finish()
{
    _Work->Shared.Step(std::nullopt);
}

bool MCInStockArchive(std::string_view gamePath)
{
    const std::string key = Key(gamePath);
    return std::ranges::any_of(MCGameContext::Current().FastFiles().Files(),
                               [&key](const std::unique_ptr<MCFastFile>& archive)
                               { return IsStockArchive(*archive) && archive->Find(key).has_value(); });
}

std::vector<std::string> MCSharedDataFiles()
{
    MCDataFiles files = SharedFiles();
    files.Read(std::nullopt);
    return files.Paths(MCDataHashVersion::V3);
}

std::vector<std::string> MCMissionDataFiles(std::string_view missionFile, MCDataHashVersion version)
{
    MCDataFiles files = MissionFiles(missionFile);
    files.Read(std::nullopt);
    return files.Paths(version);
}

std::string MCMapFileKindSaid(std::string_view kind)
{
    return std::string(std::ranges::contains(MapFileKinds, kind) ? kind : OtherMapFileKind);
}

MCScenarioDataHashes MCScenarioDataHash(const std::string& scenario)
{
    const auto hash = [](MCDataFiles& files)
    {
        files.Read(std::nullopt);
        std::vector<uint8_t> read;
        files.AppendTo(read, MCDataHashVersion::V3);
        return XXH3_64bits(read.data(), read.size());
    };

    MCDataFiles mission;
    MCDataFiles map;
    const std::string mapName = AddScenarioFiles(mission, scenario);
    AddMapFiles(map, mapName);
    MCScenarioDataHashes hashes{.Mission = hash(mission), .Map = hash(map), .MapFiles = {}};

    for (const MCFileLine& file : map.Lines())
    {
        if ((file.Versions & VersionBit(MCDataHashVersion::V3)) != 0)
        {
            hashes.MapFiles.push_back(
                {.Kind = MapFileKind(file.Path, mapName),
                 .Digest = file.Digest.has_value() ? std::format("{} {:016x}", file.Digest->first, file.Digest->second)
                                                   : std::string("none")});
        }
    }

    return hashes;
}

uint64_t MCSharedDataHash()
{
    const std::shared_ptr<MCKeptDataHashes> kept = KeptHashes();
    return HashOf(*SharedPart(*kept, MCReleaseData::Playing()).Step(std::nullopt), MCDataHashVersion::V3);
}

uint32_t MCMissionDataHash(std::string_view missionFile, MCDataHashVersion version)
{
    return MCDataHashJob(missionFile).Finish().Of(version);
}

std::chrono::steady_clock::duration MCDataHashSlice(std::chrono::steady_clock::duration frame)
{
    const std::chrono::steady_clock::duration share = frame / SliceShare;
    return std::clamp<std::chrono::steady_clock::duration>(share, LeastSlice, MostSlice);
}
