// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCAddedMaps.h"

#include "abl/MCAblIncludes.h"
#include "lib/MCFitText.h"
#include "lib/MCJsonText.h"
#include "logistics/MCCampaignFiles.h"
#include "mission/MCOrdersScript.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <iterator>
#include <mutex>
#include <random>
#include <system_error>
#include <tuple>
#include <utility>

using namespace MCAddedMaps;
using MCMapPackage::MCKind;
using MCMapPackage::MCList;
using MCMapPackage::MCListedFile;
using MCMapPackage::MCMapFile;
using MCMapPackage::MCPackage;
using MCMapPackage::MCResult;
using MCMapPackage::WriteBytes;

namespace
{
    /// <summary>The folder a copy of the game its updates manage has (MCContentList::UpdateFolder).</summary>
    constexpr std::string_view ManagedFolder = "Redux update";
    /// <summary>The folder of the game's own fan campaigns, each by its id (MCFanCampaign::Folder).</summary>
    constexpr std::string_view CampaignsFolder = "Campaigns";
    constexpr std::string_view ArchiveExtension = ".fst";
    /// <summary>1998's archives, which every copy of the game has.</summary>
    constexpr std::array<std::string_view, 5> GameArchives = {"art.fst", "misc.fst", "mission.fst", "shapes.fst",
                                                              "terrain.fst"};
    /// <summary>
    /// In the managed folder, what its release put in the copy (MCInstalled::RecordPath, which only the game links): a
    /// list of files, each with its path in the game's folder.
    /// </summary>
    constexpr std::string_view InstalledRecord = "installed.json";
    constexpr std::string_view InstalledFilesMember = "files";
    constexpr std::string_view InstalledPathMember = "path";
    constexpr std::string_view SaveFolder = "data/savegame/";
    constexpr std::string_view WarriorFolder = "data/missions/warriors/";
    constexpr std::string_view ScriptExtension = ".abl";
    constexpr std::string_view FitExtension = ".fit";
    /// <summary>The block of a mission's FIT that counts its units and names the file of their orders.</summary>
    constexpr std::string_view WarriorsBlock = "Warriors";
    /// <summary>What an unpacked map's folder says of the package it was unpacked from.</summary>
    constexpr std::string_view RecordName = "unpacked.json";
    constexpr std::string_view FromMember = "from";
    constexpr std::string_view BytesMember = "bytes";
    constexpr std::string_view WrittenMember = "written";
    constexpr std::string_view OldMember = "old";
    /// <summary>What a file or folder is called until it's whole.</summary>
    constexpr std::string_view UnfinishedSuffix = ".new";
    /// <summary>The digits of a list's hash in its unpacked folder's name.</summary>
    constexpr size_t FolderDigits = 16;

    std::string NameOf(const std::filesystem::path& path)
    {
        return MCFileSystem::ToUtf8(path.filename());
    }

    /// <summary>The entries of <paramref name="folder"/>, in name order; none without it.</summary>
    std::vector<std::filesystem::path> EntriesOf(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> entries;
        std::error_code error;

        for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end;
             entry.increment(error))
        {
            entries.push_back(entry->path());
        }

        std::ranges::sort(entries, {},
                          [](const std::filesystem::path& entry) { return MCMapPackage::Lowered(NameOf(entry)); });
        return entries;
    }

    /// <summary>
    /// The folder <paramref name="path"/> (<c>data/missions/</c>) in <paramref name="root"/>, whatever the case of its
    /// parts on a disk that tells it.
    /// </summary>
    std::optional<std::filesystem::path> FolderIn(std::filesystem::path root, std::string_view path)
    {
        while (!path.empty())
        {
            const size_t end = path.find('/');
            const std::string_view part = path.substr(0, end);
            path.remove_prefix((std::min)(end, path.size() - 1) + 1);
            const std::vector<std::filesystem::path> entries = EntriesOf(root);
            const auto found = std::ranges::find_if(entries, [part](const std::filesystem::path& entry)
                                                    { return MCMapPackage::Lowered(NameOf(entry)) == part; });

            if (found == entries.end())
            {
                return std::nullopt;
            }

            root = *found;
        }

        return root;
    }

    /// <summary>What <paramref name="path"/> in <paramref name="root"/> holds (<see cref="FolderIn"/>).</summary>
    std::vector<std::filesystem::path> EntriesIn(const std::filesystem::path& root, std::string_view path)
    {
        const std::optional<std::filesystem::path> folder = FolderIn(root, path);
        return folder.has_value() ? EntriesOf(*folder) : std::vector<std::filesystem::path>();
    }

    bool IsSame(const std::filesystem::path& file, const MCListedFile& listed)
    {
        std::error_code error;
        return std::filesystem::file_size(file, error) == listed.Bytes && !error &&
               MCSha256::OfFile(file) == listed.Sha256;
    }

    /// <summary>Where <paramref name="path"/>'s name goes by in the game's folders: "data/terrain/swamp"; empty for none.</summary>
    std::string PlaceOf(std::string_view path)
    {
        const std::string_view name = MCMapPackage::NameIn(path);
        return name.empty() ? std::string() : std::string(path.substr(0, path.rfind('/') + 1)) + std::string(name);
    }

    /// <summary>What a map is called in a message: its name, and who made it.</summary>
    std::string Called(const MCList& list)
    {
        const std::string authors = MCMapPackage::AuthorsOf(list.Facts);
        return authors.empty() ? list.Facts.Name : std::format("{} by {}", list.Facts.Name, authors);
    }

    /// <summary>The files and names of the maps in the game, which another can't have others of.</summary>
    class MCFilesIn
    {
    public:
        /// <summary>Counts in the files of <paramref name="list"/>'s map, a list that outlives this.</summary>
        void Add(const MCList& list)
        {
            // A campaign's files are there while it plays, and no other map's then.
            if (list.Facts.Kind == MCKind::Campaign)
            {
                return;
            }

            for (const MCListedFile& file : list.Files)
            {
                _files.try_emplace(file.Path, file.Sha256, list);

                if (std::string place = PlaceOf(file.Path); !place.empty())
                {
                    _names.try_emplace(std::move(place), list);
                }
            }
        }

        /// <summary>Why <paramref name="list"/>'s map, which is none of them, can't be added beside them.</summary>
        std::optional<std::string> WhyNot(const MCList& list) const
        {
            if (list.Facts.Kind == MCKind::Campaign)
            {
                return std::nullopt;
            }

            for (const MCListedFile& file : list.Files)
            {
                if (const auto named = _names.find(PlaceOf(file.Path)); named != _names.end())
                {
                    return std::format("Another map called {} is added already: {}.", MCMapPackage::NameIn(file.Path),
                                       Called(named->second));
                }

                if (const auto same = _files.find(file.Path); same != _files.end() && same->second.first != file.Sha256)
                {
                    return std::format("{} has another {}.", Called(same->second.second), file.Path);
                }
            }

            return std::nullopt;
        }

    private:
        /// <summary>By their paths, and by <see cref="PlaceOf"/>: each with the map it's of.</summary>
        std::map<std::string_view, std::pair<MCSha256::MCDigest, std::reference_wrapper<const MCList>>> _files;
        std::map<std::string, std::reference_wrapper<const MCList>> _names;
    };

    /// <summary>Whether they are packages of one map or one campaign: a map with a campaign's id is another.</summary>
    bool IsSameMap(const MCList& a, const MCList& b)
    {
        return a.Facts.Id == b.Facts.Id && (a.Facts.Kind == MCKind::Campaign) == (b.Facts.Kind == MCKind::Campaign);
    }

    std::filesystem::file_time_type WrittenAt(const std::filesystem::path& package)
    {
        std::error_code error;
        const auto written = std::filesystem::last_write_time(
            std::filesystem::is_directory(package, error) ? package / MCMapPackage::ListName : package, error);
        return error ? std::filesystem::file_time_type() : written;
    }

    /// <summary>Whether <paramref name="a"/>'s package comes before <paramref name="b"/>'s, two of the same map.</summary>
    bool IsOlder(const MCMap& a, const MCMap& b)
    {
        const std::string& versionA = a.List.Facts.Version;
        const std::string& versionB = b.List.Facts.Version;
        return MCMapPackage::IsEarlier(versionA, versionB) ||
               (!MCMapPackage::IsEarlier(versionB, versionA) && WrittenAt(a.From) < WrittenAt(b.From));
    }

    /// <summary>
    /// Says of each of <paramref name="maps"/> why it's left out: of a map's packages all but the newest that can be in
    /// the game, and of two maps in each other's way the one that comes second here. <paramref name="whyNotReady"/> has
    /// the last word on each that would be in: a sentence, or nothing.
    /// </summary>
    void Judge(std::vector<MCMap>& maps, const MCMapsThere& there,
               const std::function<std::string(const MCMap&)>& whyNotReady)
    {
        // Each map's packages, in the place of the first of them: a map in the game keeps its place with a new version.
        std::vector<std::vector<size_t>> packages;
        std::map<std::pair<bool, std::string_view>, size_t> places;

        for (size_t i = 0; i < maps.size(); i++)
        {
            if (!maps[i].Why.empty())
            {
                continue;
            }

            const MCMapPackage::MCFacts& facts = maps[i].List.Facts;
            const auto [place, isNew] =
                places.try_emplace({facts.Kind == MCKind::Campaign, std::string_view(facts.Id)}, packages.size());

            if (isNew)
            {
                packages.emplace_back();
            }

            packages[place->second].push_back(i);
        }

        MCFilesIn in;

        for (std::vector<size_t>& versions : packages)
        {
            std::ranges::stable_sort(versions, [&maps](size_t a, size_t b) { return IsOlder(maps[b], maps[a]); });
            std::optional<size_t> taken;

            for (const size_t version : versions)
            {
                MCMap& map = maps[version];

                if (taken.has_value())
                {
                    map.Why =
                        std::format("Another package of the same map takes its place: {}.", maps[*taken].FileName());
                    continue;
                }

                map.Why = there.WhyNot(map.List).value_or("");
                map.Why = map.Why.empty() ? in.WhyNot(map.List).value_or("") : map.Why;
                map.Why = map.Why.empty() ? whyNotReady(map) : map.Why;

                if (map.Why.empty())
                {
                    taken = version;
                    in.Add(map.List);
                }
            }
        }
    }

    std::span<const uint8_t> BytesIn(std::string_view text)
    {
        return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
    }

    /// <summary>A path beside <paramref name="path"/> for what isn't whole yet, no other copy of the game's.</summary>
    std::filesystem::path Unfinished(std::filesystem::path path)
    {
        path += std::format(".{:08x}{}", std::random_device()(), UnfinishedSuffix);
        return path;
    }

    /// <summary>A package file as it was when it was unpacked: one that is still so needn't be read again.</summary>
    struct MCStamp
    {
        /// <summary>Its path: two copies of the game may keep their maps' copies in one player's folder.</summary>
        std::string From;
        uint64_t Bytes = 0;
        int64_t Written = 0;

        bool operator==(const MCStamp&) const = default;

        /// <summary>The stamp of a package; none of a folder, any file in which may have changed.</summary>
        static std::optional<MCStamp> Of(const std::filesystem::path& package)
        {
            std::error_code error;
            const uintmax_t bytes = std::filesystem::file_size(package, error);
            return error || !std::filesystem::is_regular_file(package, error)
                       ? std::nullopt
                       : std::optional(
                             MCStamp{.From = MCFileSystem::ToUtf8(package),
                                     .Bytes = bytes,
                                     .Written = static_cast<int64_t>(WrittenAt(package).time_since_epoch().count())});
        }
    };

    /// <summary>A map unpacked at an earlier start.</summary>
    struct MCUnpacked
    {
        std::filesystem::path Folder;
        MCStamp Stamp;
        MCList List;
    };

    std::optional<std::string> TextAt(const std::filesystem::path& path)
    {
        const std::optional<std::vector<uint8_t>> bytes = MCMapPackage::BytesOf(path);
        return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt;
    }

    bool IsStart(const MCList& list, std::string_view path)
    {
        return list.Facts.Kind == MCKind::Campaign && path == MCMapPackage::StartOf(list.Facts);
    }

    /// <summary>Where in its folder file <paramref name="path"/> of <paramref name="list"/> is unpacked to.</summary>
    std::vector<std::string_view> PathsUnpacked(const MCList& list, std::string_view path)
    {
        if (!IsStart(list, path))
        {
            return {path};
        }

        const std::span<const std::string_view> starts = MCCampaignFiles::StartPaths();
        return {starts.begin(), starts.end()};
    }

    /// <summary>The files the game makes of <paramref name="list"/> itself: a campaign's.</summary>
    std::vector<MCCampaignFiles::MCTextFile> MadeOf(const MCList& list)
    {
        return list.Facts.Kind == MCKind::Campaign ? MCCampaignFiles::MadeOf(list)
                                                   : std::vector<MCCampaignFiles::MCTextFile>();
    }

    /// <summary>
    /// Whether <paramref name="folder"/> has every file of <paramref name="list"/>, by their sizes, and those made of it as
    /// this game makes them. A campaign's start may have been written again (MCCampaignFiles::StartFor), in a size of its
    /// own.
    /// </summary>
    bool IsWhole(const std::filesystem::path& folder, const MCList& list)
    {
        const auto isThere = [&folder, &list](const MCListedFile& file)
        {
            const bool isStart = IsStart(list, file.Path);
            return std::ranges::all_of(PathsUnpacked(list, file.Path),
                                       [&](std::string_view path)
                                       {
                                           std::error_code error;
                                           const uintmax_t bytes = std::filesystem::file_size(folder / path, error);
                                           return !error && (bytes == file.Bytes || (isStart && bytes != 0));
                                       });
        };

        return std::ranges::all_of(list.Files, isThere) &&
               std::ranges::all_of(MadeOf(list), [&folder](const MCCampaignFiles::MCTextFile& made)
                                   { return TextAt(folder / made.Path) == made.Text; });
    }

    /// <summary>The name of the folder a map is unpacked to: other files, another folder.</summary>
    std::string FolderNameOf(const MCList& list)
    {
        const std::string hash = MCSha256::Hex(MCSha256::Of(MCMapPackage::TextOf(list)));
        return std::format("{}-{}", list.Facts.File, std::string_view(hash).substr(0, FolderDigits));
    }

    /// <summary>What the unpacked map in <paramref name="folder"/> was unpacked from.</summary>
    struct MCRecord
    {
        MCStamp Stamp;
        /// <summary>Whether it was a .dpk.</summary>
        bool Old = false;
    };

    std::optional<MCRecord> RecordIn(const std::filesystem::path& folder)
    {
        const MCOrderedJson json =
            MCOrderedJson::parse(TextAt(folder / RecordName).value_or(std::string()), nullptr, false);

        if (!json.is_object() || !json.contains(FromMember) || !json[FromMember].is_string() ||
            !json.contains(BytesMember) || !json[BytesMember].is_number_unsigned() || !json.contains(WrittenMember) ||
            !json[WrittenMember].is_number_integer() || !json.contains(OldMember) || !json[OldMember].is_boolean())
        {
            return std::nullopt;
        }

        return MCRecord{.Stamp = {.From = json[FromMember].get<std::string>(),
                                  .Bytes = json[BytesMember].get<uint64_t>(),
                                  .Written = json[WrittenMember].get<int64_t>()},
                        .Old = json[OldMember].get<bool>()};
    }

    /// <summary>
    /// Whether the folder <paramref name="folder"/> of unpacked maps is a map's that <paramref name="maps"/>, a game's
    /// Maps folder, no longer has, or one whose package is gone with its game; never another game's, nor one this didn't
    /// make.
    /// </summary>
    bool IsLeftOver(const std::filesystem::path& folder, const std::filesystem::path& maps)
    {
        std::error_code error;

        if (std::filesystem::is_symlink(folder, error))
        {
            return false;
        }

        if (!std::filesystem::is_regular_file(folder / RecordName, error))
        {
            return NameOf(folder).ends_with(UnfinishedSuffix);
        }

        const std::optional<MCRecord> record = RecordIn(folder);

        if (!record.has_value())
        {
            return true;
        }

        const std::string& from = record->Stamp.From;
        const std::filesystem::path package(std::u8string(from.begin(), from.end()));
        return package.parent_path() == maps || !std::filesystem::exists(package, error);
    }

    /// <summary>The unpacked map in <paramref name="folder"/>; none when it isn't whole.</summary>
    std::optional<MCUnpacked> UnpackedIn(const std::filesystem::path& folder)
    {
        const std::optional<std::string> list = TextAt(folder / MCMapPackage::ListName);
        std::optional<MCRecord> record = RecordIn(folder);

        if (!list.has_value() || !record.has_value())
        {
            return std::nullopt;
        }

        MCResult<MCList> read = MCMapPackage::ListOf(*list, record->Old);

        if (!read.has_value() || !IsWhole(folder, *read) || NameOf(folder) != FolderNameOf(*read))
        {
            return std::nullopt;
        }

        return MCUnpacked{.Folder = folder, .Stamp = std::move(record->Stamp), .List = std::move(*read)};
    }

    /// <summary>Writes what the unpacked map in <paramref name="folder"/> was unpacked from.</summary>
    bool WriteRecord(const std::filesystem::path& folder, const MCStamp& stamp, bool old)
    {
        const MCOrderedJson record = {
            {FromMember, stamp.From}, {BytesMember, stamp.Bytes}, {WrittenMember, stamp.Written}, {OldMember, old}};
        return WriteBytes(folder / RecordName,
                          BytesIn(record.dump(-1, ' ', false, MCOrderedJson::error_handler_t::replace)));
    }

    /// <summary>Unpacks <paramref name="package"/> to <paramref name="folder"/>, which is there only once it's whole.</summary>
    /// <returns>Whether it is.</returns>
    bool Unpack(const MCPackage& package, const MCStamp& stamp, const std::filesystem::path& folder)
    {
        const std::filesystem::path unfinished = Unfinished(folder);
        std::error_code error;
        std::filesystem::create_directories(unfinished, error);
        bool written = !error && WriteBytes(unfinished / MCMapPackage::ListName, BytesIn(TextOf(package.List))) &&
                       WriteRecord(unfinished, stamp, package.List.Old);

        const auto write = [&](std::string_view to, std::span<const uint8_t> bytes)
        {
            const std::filesystem::path path = unfinished / to;
            std::filesystem::create_directories(path.parent_path(), error);
            written = written && !error && WriteBytes(path, bytes);
        };

        for (const MCMapFile& file : package.Files)
        {
            const std::optional<std::vector<uint8_t>> start =
                IsStart(package.List, file.Path)
                    ? MCCampaignFiles::StartFor(file.Bytes, package.List.Facts.Campaign.Expansion)
                    : std::nullopt;

            for (const std::string_view to : PathsUnpacked(package.List, file.Path))
            {
                write(to, start.has_value() ? *start : file.Bytes);
            }
        }

        for (const MCCampaignFiles::MCTextFile& made : MadeOf(package.List))
        {
            write(made.Path, BytesIn(made.Text));
        }

        // Another copy of the game may have put the same there first, and be playing it.
        if (written && !UnpackedIn(folder).has_value())
        {
            std::filesystem::remove_all(folder, error);
            std::filesystem::rename(unfinished, folder, error);
        }

        std::error_code ignored;
        std::filesystem::remove_all(unfinished, ignored);
        return written && IsWhole(folder, package.List);
    }

    /// <summary>Takes a package out of the Maps folder; of a folder's, only what its list has.</summary>
    bool TakeOut(const MCMap& map)
    {
        std::error_code error;

        // A link to a folder goes by itself: what it leads to is elsewhere, and stays.
        if (std::filesystem::symlink_status(map.From, error).type() != std::filesystem::file_type::directory)
        {
            return std::filesystem::remove(map.From, error);
        }

        bool gone = std::filesystem::remove(map.From / MCMapPackage::ListName, error);

        for (const MCListedFile& file : map.List.Files)
        {
            gone = std::filesystem::remove(map.From / file.Path, error) && gone;
        }

        // The deepest first: a folder with something else in it stays.
        for (const std::string_view folder : {"data/missions/warriors", "data/missions/profiles", "data/missions",
                                              "data/savegame", "data/terrain", "data", ""})
        {
            if (std::filesystem::is_directory(map.From / folder, error) &&
                std::filesystem::is_empty(map.From / folder, error))
            {
                std::filesystem::remove(map.From / folder, error);
            }
        }

        return gone;
    }

    std::vector<MCMap>& Played()
    {
        static std::vector<MCMap> maps;
        return maps;
    }

    /// <summary>
    /// The archives in <paramref name="game"/> that every player's copy has, by their names in small letters: 1998's, and
    /// those a release brought (its maps'). Without a record of the release, 1998's alone.
    /// </summary>
    std::set<std::string, std::less<>> GameArchivesIn(const std::filesystem::path& game)
    {
        std::set<std::string, std::less<>> archives(GameArchives.begin(), GameArchives.end());
        const std::vector<uint8_t> record =
            MCMapPackage::BytesOf(game / ManagedFolder / InstalledRecord).value_or(std::vector<uint8_t>());
        const nlohmann::json json = nlohmann::json::parse(record, nullptr, false);

        if (!json.is_object() || !json.contains(InstalledFilesMember))
        {
            return archives;
        }

        for (const nlohmann::json& file : json[InstalledFilesMember])
        {
            if (file.is_object() && file.contains(InstalledPathMember) && file[InstalledPathMember].is_string())
            {
                archives.insert(MCMapPackage::Lowered(file[InstalledPathMember].get<std::string>()));
            }
        }

        return archives;
    }

    /// <summary>
    /// The scripts that the units of <paramref name="mission"/>, a mission's FIT, run, as it names them: the files'
    /// names without extensions.
    /// </summary>
    std::vector<std::string> UnitScriptsIn(const MCFitText& mission)
    {
        const double units = mission.Number(WarriorsBlock, "NumWarriors").value_or(0);
        std::vector<std::string> scripts;

        for (int32_t unit = 1; unit <= units && mission.HasBlock(std::format("Warrior{}", unit)); unit++)
        {
            if (std::optional<std::string> script = mission.Value(std::format("Warrior{}", unit), "Brain");
                script.has_value() && !script->empty())
            {
                scripts.push_back(std::move(*script));
            }
        }

        return scripts;
    }

    std::string UnitScriptPath(std::string_view script)
    {
        return std::format("{}{}{}", WarriorFolder, MCMapPackage::Lowered(script), ScriptExtension);
    }

    std::string LacksUnitScript(std::string_view script)
    {
        return std::format("A unit runs the script \"{}\", which isn't in Data\\Missions\\Warriors. If another map "
                           "brought it, copy it there first.",
                           script);
    }

    std::string LacksSavedFile(std::string_view name, std::string_view extension)
    {
        return std::format("Its save's {}{} is missing. Save it again.", name, extension);
    }
}

std::string MCMap::FileName() const
{
    return NameOf(From);
}

MCMapsThere::MCMapsThere(const MCPlaces& places)
    : _Game(places.Game)
    , _Loose(LooseIn(places.Game))
    , _Players(places.User.empty() ? MCLooseFiles() : LooseIn(places.User))
{
    AddArchives(places.Game);

    for (const std::filesystem::path& campaign : EntriesOf(places.Game / CampaignsFolder))
    {
        _Campaigns.insert(MCMapPackage::Lowered(NameOf(campaign)));
    }

    // A launcher's maps are archives, with their room files loose.
    if (!places.Launcher.empty())
    {
        AddArchives(places.Launcher);

        for (const std::filesystem::path& file : EntriesIn(places.Launcher, SaveFolder))
        {
            _Names.insert(PlaceOf(std::string(SaveFolder) + MCMapPackage::Lowered(NameOf(file))));
        }
    }
}

MCMapsThere::MCLooseFiles MCMapsThere::LooseIn(const std::filesystem::path& folder)
{
    MCLooseFiles files;

    for (const std::string_view path : MCMapPackage::Folders())
    {
        for (const std::filesystem::path& file : EntriesIn(folder, path))
        {
            files.emplace(std::string(path) + MCMapPackage::Lowered(NameOf(file)), file);
        }
    }

    return files;
}

void MCMapsThere::AddArchives(const std::filesystem::path& folder)
{
    for (const std::filesystem::path& archive : EntriesOf(folder))
    {
        if (!MCMapPackage::Lowered(NameOf(archive)).ends_with(ArchiveExtension))
        {
            continue;
        }

        for (std::string& path : MCMapPackage::ArchivedIn(archive))
        {
            if (std::string place = PlaceOf(path); !place.empty())
            {
                _Names.insert(std::move(place));
            }

            _Archived.insert(std::move(path));
        }
    }
}

MCMapsThere::MCPaths MCMapsThere::GamesOwn() const
{
    const MCPaths archives = GameArchivesIn(_Game);
    MCPaths files;

    for (const std::filesystem::path& archive : EntriesOf(_Game))
    {
        if (archives.contains(MCMapPackage::Lowered(NameOf(archive))))
        {
            std::ranges::move(MCMapPackage::ArchivedIn(archive), std::inserter(files, files.end()));
        }
    }

    return files;
}

std::optional<std::string> MCMapsThere::WhyNot(const MCList& list) const
{
    const bool isCampaign = list.Facts.Kind == MCKind::Campaign;

    if (isCampaign && _Campaigns.contains(list.Facts.Id))
    {
        return std::format("The game has a campaign of its own by its id, {}.", list.Facts.Id);
    }

    for (const MCListedFile& file : list.Files)
    {
        const std::string place = PlaceOf(file.Path);
        const bool isTaken = !place.empty() && _Names.contains(place);

        // A .dpk's files go by a made-up name, which says nothing to a player, and a campaign's by its missions'.
        if (isTaken && !list.Old && !isCampaign)
        {
            return std::format("The game has a map called {} already.", list.Facts.File);
        }

        if (isTaken || _Archived.contains(file.Path))
        {
            return std::format("The game has its own {} already.", file.Path);
        }
    }

    // It plays its own files, whatever maps are loose in the game's folder.
    if (isCampaign)
    {
        return std::nullopt;
    }

    for (const MCListedFile& file : list.Files)
    {
        if (const auto loose = _Loose.find(file.Path); loose != _Loose.end() && !IsSame(loose->second, file))
        {
            return std::format("The game's folder has another {} already.", file.Path);
        }

        if (const auto loose = _Players.find(file.Path); loose != _Players.end() && !IsSame(loose->second, file))
        {
            return std::format("The saves folder has another {} already.", file.Path);
        }
    }

    return std::nullopt;
}

std::optional<std::string> MCMapsThere::AddIncluded(std::vector<MCMapFile>& files,
                                                    const std::vector<std::string>& roots, const MCPaths& games) const
{
    // Each script with its module's folder, which its includes go by: one that two modules have is read for both.
    std::vector<std::pair<std::string, std::string>> scripts;
    std::set<std::pair<std::string, std::string>> read;

    for (const std::string& root : roots)
    {
        scripts.emplace_back(root, root.substr(0, root.rfind('/') + 1));
    }

    for (size_t i = 0; i < scripts.size(); i++)
    {
        // Copied: more are added on the way.
        const auto [script, folder] = scripts[i];
        const auto file = std::ranges::find(files, script, &MCMapFile::Path);

        if (file == files.end() || !read.emplace(script, folder).second)
        {
            continue;
        }

        const std::string text(file->Bytes.begin(), file->Bytes.end());

        for (const std::string& included : MCAblIncludes(text, folder))
        {
            std::string path = MCMapPackage::Lowered(included);
            std::ranges::replace(path, '\\', '/');

            if (games.contains(path))
            {
                continue;
            }

            if (!std::ranges::contains(files, path, &MCMapFile::Path))
            {
                const auto loose = _Loose.find(path);
                std::optional<std::vector<uint8_t>> bytes =
                    loose != _Loose.end() ? MCMapPackage::BytesOf(loose->second) : std::nullopt;

                if (!bytes.has_value())
                {
                    return std::format("{} includes {}, which isn't there.", script, path);
                }

                if (!path.starts_with(WarriorFolder))
                {
                    return std::format(
                        "{} includes {}, which can't go in a package: a map's scripts may include files in "
                        "{}.",
                        script, path, WarriorFolder);
                }

                files.push_back({.Path = path, .Bytes = std::move(*bytes)});
            }

            scripts.emplace_back(std::move(path), folder);
        }
    }

    return std::nullopt;
}

MCResult<std::vector<MCMapFile>> MCMapsThere::FilesOf(std::string_view file, MCKind kind,
                                                      std::set<std::string, std::less<>> named) const
{
    const std::string lowered = MCMapPackage::Lowered(file);
    std::vector<MCMapFile> files;
    std::optional<std::string> unread;
    const auto take = [&files, &unread](const auto& loose)
    {
        if (std::optional<std::vector<uint8_t>> bytes = MCMapPackage::BytesOf(loose.second); bytes.has_value())
        {
            files.push_back({.Path = loose.first, .Bytes = std::move(*bytes)});
        }
        else if (!unread.has_value())
        {
            unread = std::format("{} can't be read.", MCFileSystem::ToUtf8(loose.second));
        }
    };

    for (const std::string& path : MCMapPackage::OwnPathsOf(lowered, kind))
    {
        if (const auto loose = _Loose.find(path); loose != _Loose.end())
        {
            take(*loose);
        }
    }

    const auto mission = std::ranges::find(files, std::format("data/missions/{}.fit", lowered), &MCMapFile::Path);

    if (unread.has_value())
    {
        return std::unexpected(std::move(*unread));
    }

    if (mission == files.end())
    {
        return files;
    }

    // Every text its mission has, any of which may name one: st Profile = "x00xkrif".
    const std::string text(mission->Bytes.begin(), mission->Bytes.end());

    for (size_t start = text.find('"'); start != std::string::npos;)
    {
        const size_t end = text.find_first_of("\"\n", start + 1);

        if (end == std::string::npos)
        {
            break;
        }

        named.insert(MCMapPackage::Lowered(std::string_view(text).substr(start + 1, end - start - 1)));
        start = text.find('"', end + 1);
    }

    const MCPaths games = GamesOwn();

    for (const auto& loose : _Loose)
    {
        // The folders whose files aren't called after a map: units and pilots, their values and scripts.
        const std::string_view name = std::string_view(loose.first).substr(loose.first.rfind('/') + 1);

        // A script's own name may have a dot in it.
        if (MCMapPackage::NameIn(loose.first).empty() && !games.contains(loose.first) &&
            (named.contains(name.substr(0, name.find('.'))) || named.contains(name.substr(0, name.rfind('.')))))
        {
            take(loose);
        }
    }

    std::vector<std::string> roots;

    for (const MCMapFile& taken : files)
    {
        if (taken.Path.ends_with(ScriptExtension))
        {
            roots.push_back(taken.Path);
        }
    }

    // The game can't start a mission with a unit whose script isn't there, nor without the file it names for its units'
    // orders, and whoever gets the map has these files and the game's own alone.
    const auto lacks = [&unread, &games, &files](const std::string& path)
    { return !unread.has_value() && !games.contains(path) && !std::ranges::contains(files, path, &MCMapFile::Path); };
    const MCFitText fit(text);

    for (const std::string& script : UnitScriptsIn(fit))
    {
        if (lacks(UnitScriptPath(script)))
        {
            const bool isSaves = MCMapPackage::Lowered(script) == lowered + MCMapPackage::Lowered(MCOrdersScriptSuffix);
            unread = isSaves ? LacksSavedFile(script, ScriptExtension) : LacksUnitScript(script);
        }
    }

    if (const std::optional<std::string> orders = fit.Value(WarriorsBlock, "BrainParameterFile");
        orders.has_value() && !orders->empty() &&
        lacks(std::format("{}{}{}", WarriorFolder, MCMapPackage::Lowered(*orders), FitExtension)))
    {
        unread = LacksSavedFile(*orders, FitExtension);
    }

    unread = unread.has_value() ? unread : AddIncluded(files, roots, games);
    return unread.has_value() ? MCResult<std::vector<MCMapFile>>(std::unexpected(std::move(*unread)))
                              : std::move(files);
}

MCResult<std::vector<MCMapFile>> MCMapsThere::ScriptsOf(const std::set<std::string>& units,
                                                        const std::string& missions) const
{
    const MCPaths games = GamesOwn();
    std::vector<std::string> paths;

    for (const std::string& script : units)
    {
        const std::string path = UnitScriptPath(script);

        if (!games.contains(path) && !_Loose.contains(path))
        {
            return std::unexpected(LacksUnitScript(script));
        }

        // Two units may have it in other letters, and a map with a file twice doesn't open.
        if (!std::ranges::contains(paths, path))
        {
            paths.push_back(path);
        }
    }

    paths.push_back(missions);
    std::vector<MCMapFile> files;

    for (const std::string& path : paths)
    {
        const auto loose = _Loose.find(path);

        if (loose == _Loose.end())
        {
            continue;
        }

        std::optional<std::vector<uint8_t>> bytes = MCMapPackage::BytesOf(loose->second);

        if (!bytes.has_value())
        {
            return std::unexpected(std::format("{} can't be read.", MCFileSystem::ToUtf8(loose->second)));
        }

        files.push_back({.Path = path, .Bytes = std::move(*bytes)});
    }

    std::optional<std::string> why = AddIncluded(files, paths, games);
    return why.has_value() ? MCResult<std::vector<MCMapFile>>(std::unexpected(std::move(*why))) : std::move(files);
}

namespace
{
    /// <summary>The maps unpacked in <paramref name="entries"/>, the folder's of those unpacked before.</summary>
    std::vector<MCUnpacked> UnpackedAmong(const std::vector<std::filesystem::path>& entries)
    {
        std::vector<MCUnpacked> before;

        for (const std::filesystem::path& entry : entries)
        {
            if (std::optional<MCUnpacked> unpacked = UnpackedIn(entry); unpacked.has_value())
            {
                before.push_back(std::move(*unpacked));
            }
        }

        return before;
    }

    /// <summary>A package as it was last read, and the file it was read from.</summary>
    struct MCReadPackage
    {
        std::filesystem::file_time_type Written;
        uintmax_t Bytes = 0;
        MCMap Map;
    };

    /// <summary>The package at <paramref name="path"/> read and checked: its list, or why it can't be read.</summary>
    MCMap MapAt(const std::filesystem::path& path)
    {
        MCResult<MCPackage> package = MCMapPackage::Read(path);
        return {.From = path,
                .List = package.has_value() ? std::move(package->List) : MCList(),
                .Why = package.has_value() ? std::string() : package.error()};
    }

    /// <summary>
    /// <see cref="MapAt"/>, kept while the file stays as it is: the map editor asks for the added maps with every map it
    /// opens or shows, and each takes a few hundredths of a second to check. A folder is read each time: its files change
    /// without it.
    /// </summary>
    MCMap KeptMapAt(const std::filesystem::path& path)
    {
        static std::mutex lock;
        static std::map<std::filesystem::path, MCReadPackage> kept;
        std::error_code error;
        const uintmax_t bytes =
            std::filesystem::is_directory(path, error) ? 0 : std::filesystem::file_size(path, error);
        const std::filesystem::file_time_type written = WrittenAt(path);

        if (error || bytes == 0)
        {
            return MapAt(path);
        }

        const std::scoped_lock held(lock);
        const auto found = kept.find(path);

        if (found != kept.end() && found->second.Written == written && found->second.Bytes == bytes)
        {
            return found->second.Map;
        }

        return kept.insert_or_assign(path, MCReadPackage{.Written = written, .Bytes = bytes, .Map = MapAt(path)})
            .first->second.Map;
    }

    bool WasUnpacked(const std::vector<MCUnpacked>& before, const MCMap& map)
    {
        return std::ranges::contains(before, map.List, &MCUnpacked::List);
    }

    /// <summary>
    /// Puts <paramref name="maps"/> in the order they're judged in: a map that was in the game stays, in a new version too,
    /// so it's the new one that gives way, and of those the later.
    /// </summary>
    void PutInOrder(std::vector<MCMap>& maps, const std::vector<MCUnpacked>& before)
    {
        std::ranges::stable_sort(maps, {}, [](const MCMap& map) { return WrittenAt(map.From); });
        std::ranges::stable_partition(maps,
                                      [&before](const MCMap& map)
                                      {
                                          return std::ranges::any_of(before, [&map](const MCUnpacked& unpacked)
                                                                     { return IsSameMap(unpacked.List, map.List); });
                                      });
    }
}

std::vector<MCMap> MCAddedMaps::In(const MCPlaces& places)
{
    std::vector<MCMap> maps;

    for (const std::filesystem::path& entry : EntriesOf(places.Game / Folder))
    {
        if (MCMapPackage::IsPackage(entry))
        {
            maps.push_back(KeptMapAt(entry));
        }
    }

    if (!maps.empty())
    {
        PutInOrder(maps, UnpackedAmong(EntriesOf(places.User / UnpackedFolder)));
        Judge(maps, MCMapsThere(places), [](const MCMap&) { return std::string(); });
    }

    return maps;
}

MCResult<MCAdded> MCAddedMaps::Add(const MCPlaces& places, const std::filesystem::path& from)
{
    MCResult<MCPackage> package = MCMapPackage::Read(from);

    if (!package.has_value())
    {
        return std::unexpected(package.error());
    }

    const MCList& list = package->List;
    const std::vector<MCMap> maps = In(places);
    MCAdded added{.List = list};
    std::vector<MCMap> replaced;

    for (const MCMap& map : maps)
    {
        if (!IsSameMap(map.List, list))
        {
            continue;
        }

        if (map.List == list)
        {
            added.At = map.From;
            added.WasThere = true;
            return added;
        }

        if (MCMapPackage::IsEarlier(list.Facts.Version, map.List.Facts.Version))
        {
            return std::unexpected(std::format("The game has version {} of it already, a newer one: {}.",
                                               map.List.Facts.Version, map.FileName()));
        }

        added.Replaced = map.List.Facts.Version;
        replaced.push_back(map);
    }

    MCFilesIn others;

    for (const MCMap& map : maps)
    {
        if (map.Why.empty() && !IsSameMap(map.List, list))
        {
            others.Add(map.List);
        }
    }

    std::optional<std::string> why = MCMapsThere(places).WhyNot(list);
    why = why.has_value() ? why : others.WhyNot(list);

    if (why.has_value())
    {
        return std::unexpected(std::move(*why));
    }

    // What was checked is what's written: the file may have changed since.
    const MCResult<std::vector<uint8_t>> bytes =
        package->Whole.empty() ? MCMapPackage::Zip(list.Facts, std::move(package->Files)) : std::move(package->Whole);

    if (!bytes.has_value())
    {
        return std::unexpected(bytes.error());
    }

    const std::filesystem::path folder = places.Game / Folder;
    added.At =
        folder / std::format("{}{}", list.Facts.File, list.Old ? MCMapPackage::OldExtension : MCMapPackage::Extension);
    std::error_code error;

    if (std::filesystem::exists(added.At, error) &&
        std::ranges::none_of(replaced, [&added, &error](const MCMap& map)
                             { return std::filesystem::equivalent(map.From, added.At, error); }))
    {
        return std::unexpected(std::format("{} has another {} already.", Folder, NameOf(added.At)));
    }

    std::filesystem::create_directories(folder, error);
    const std::filesystem::path unfinished = Unfinished(added.At);

    if (WriteBytes(unfinished, *bytes))
    {
        std::filesystem::rename(unfinished, added.At, error);
    }
    else
    {
        error = std::make_error_code(std::errc::io_error);
    }

    if (error)
    {
        std::error_code ignored;
        std::filesystem::remove(unfinished, ignored);
        return std::unexpected(std::format("{} can't be written.", MCFileSystem::ToUtf8(added.At)));
    }

    for (const MCMap& map : replaced)
    {
        if (!std::filesystem::equivalent(map.From, added.At, error) && !TakeOut(map))
        {
            added.Stayed.push_back(map.From);
        }
    }

    return added;
}

MCResult<MCMap> MCAddedMaps::Remove(const MCPlaces& places, std::string_view name)
{
    const std::string lowered = MCMapPackage::Lowered(name);
    std::vector<MCMap> maps = In(places);
    const auto isPackages = [&lowered](const MCMap& map) { return MCMapPackage::Lowered(map.FileName()) == lowered; };
    const auto isMaps = [&lowered](const MCMap& map) { return map.List.Facts.File == lowered; };
    auto found = std::ranges::find_if(maps, isPackages);

    if (found == maps.end())
    {
        if (std::ranges::count_if(maps, isMaps) > 1)
        {
            return std::unexpected(std::format("{} has more than one package called {}: name its file, as {}.", Folder,
                                               name, std::ranges::find_if(maps, isMaps)->FileName()));
        }

        found = std::ranges::find_if(maps, isMaps);
    }
    else if (const auto map = std::ranges::find_if(maps, isMaps);
             map != maps.end() && !found->List.Facts.File.empty() && !isMaps(*found))
    {
        // An unpacked map's folder may be called as another map is.
        return std::unexpected(std::format("{} has the map {} in {}, and {} in the folder {}: remove {}, or {}.",
                                           Folder, lowered, map->FileName(), found->List.Facts.File, found->FileName(),
                                           found->List.Facts.File, map->FileName()));
    }

    if (found == maps.end())
    {
        return std::unexpected(std::format("No map called {} is added.", name));
    }

    if (!TakeOut(*found))
    {
        return std::unexpected(std::format("{} can't be removed.", MCFileSystem::ToUtf8(found->From)));
    }

    return std::move(*found);
}

bool MCAddedMaps::HasAny(const MCPlaces& places)
{
    return std::ranges::any_of(EntriesOf(places.Game / Folder), MCMapPackage::IsPackage) ||
           !EntriesOf(places.User / UnpackedFolder).empty();
}

MCStarted MCAddedMaps::Start(const MCPlaces& places, bool isAlone, MCWhich which)
{
    MCStarted started;
    std::error_code error;
    const std::filesystem::path folder = places.Game / Folder;
    const std::filesystem::path unpackedFolder = places.User / UnpackedFolder;

    if (std::filesystem::is_directory(places.Game / ManagedFolder, error) && !std::filesystem::exists(folder, error))
    {
        std::filesystem::create_directory(folder, error);

        if (error)
        {
            started.Notes.push_back(
                std::format("{} can't be made: {}.", MCFileSystem::ToUtf8(folder), error.message()));
        }
    }

    const std::vector<std::filesystem::path> unpackedFolders = EntriesOf(unpackedFolder);
    const std::vector<MCUnpacked> before = UnpackedAmong(unpackedFolders);

    for (std::filesystem::path& entry : EntriesOf(folder))
    {
        if (!MCMapPackage::IsPackage(entry))
        {
            continue;
        }

        // One unpacked before, and as it was then, isn't read again.
        const std::optional<MCStamp> stamp = MCStamp::Of(entry);
        const auto known = stamp.has_value() ? std::ranges::find(before, *stamp, &MCUnpacked::Stamp) : before.end();
        MCMap map{.From = std::move(entry)};

        if (known != before.end())
        {
            map.List = known->List;
        }
        else if (MCResult<MCPackage> package = MCMapPackage::Read(map.From); package.has_value())
        {
            map.List = std::move(package->List);
        }
        else
        {
            map.Why = package.error();
        }

        if (which == MCWhich::NoCampaigns && map.List.Facts.Kind == MCKind::Campaign)
        {
            continue;
        }

        started.Maps.push_back(std::move(map));
    }

    // Unpacks a map that isn't yet, so that one that can't be leaves its place to the version before it.
    const auto whyNotUnpacked = [&](const MCMap& map) -> std::string
    {
        const std::filesystem::path to = unpackedFolder / FolderNameOf(map.List);
        const MCStamp stamp = MCStamp::Of(map.From).value_or(MCStamp{.From = MCFileSystem::ToUtf8(map.From)});

        if (!WasUnpacked(before, map))
        {
            // Read again, and only now: one whole map in memory at a time.
            const MCResult<MCPackage> package = MCMapPackage::Read(map.From);
            return package.has_value() && package->List == map.List && Unpack(*package, stamp, to)
                       ? std::string()
                       : std::format("It can't be unpacked to {}.", MCFileSystem::ToUtf8(to));
        }

        // The same map in another file: read again at each start until its record can be written.
        if (!std::ranges::contains(before, stamp, &MCUnpacked::Stamp) && !WriteRecord(to, stamp, map.List.Old))
        {
            started.Notes.push_back(std::format("{} can't be written to.", MCFileSystem::ToUtf8(to)));
        }

        return {};
    };

    if (!started.Maps.empty())
    {
        PutInOrder(started.Maps, before);
        Judge(started.Maps, MCMapsThere(places), whyNotUnpacked);
    }

    std::set<std::string> kept;

    for (const MCMap& map : started.Maps)
    {
        if (!map.Why.empty())
        {
            started.Notes.push_back(std::format("{} is left out. {}", map.FileName(), map.Why));

            // An older version left beside the new one stays unpacked with its package, which each start would read again.
            if (WasUnpacked(before, map) &&
                std::ranges::any_of(started.Maps, [&map](const MCMap& other)
                                    { return other.Why.empty() && IsSameMap(other.List, map.List); }))
            {
                kept.insert(FolderNameOf(map.List));
            }

            continue;
        }

        const std::string name = FolderNameOf(map.List);
        const std::filesystem::path to = unpackedFolder / name;
        kept.insert(name);
        started.Notes.push_back(std::format("{} is in the game: {}{}{}", map.FileName(), Called(map.List),
                                            map.List.Facts.Version.empty() ? "" : ", version ",
                                            map.List.Facts.Version));

        if (map.List.Facts.Kind == MCKind::Campaign)
        {
            started.Campaigns.push_back({.Id = map.List.Facts.Id, .Folder = to});
            continue;
        }

        for (const MCListedFile& file : map.List.Files)
        {
            // One its map maker has loose too, the same or the map wouldn't be here: the map's all the same, as it is for a
            // match's other player, who has the package alone.
            std::string path = file.Path;
            std::ranges::replace(path, '/', '\\');
            started.Files.emplace(std::move(path), to / file.Path);
        }
    }

    for (const std::filesystem::path& entry : unpackedFolders)
    {
        if (isAlone && !kept.contains(NameOf(entry)) && IsLeftOver(entry, folder))
        {
            std::filesystem::remove_all(entry, error);

            if (error)
            {
                started.Notes.push_back(
                    std::format("{} can't be cleared: {}.", MCFileSystem::ToUtf8(entry), error.message()));
            }
        }
    }

    return started;
}

void MCAddedMaps::SetPlayed(std::vector<MCMap> maps)
{
    Played() = std::move(maps);
}

std::string MCAddedMaps::AuthorsOf(std::string_view file)
{
    const std::string lowered = MCMapPackage::Lowered(file);
    const auto map = std::ranges::find_if(
        Played(), [&lowered](const MCMap& map)
        { return map.Why.empty() && map.List.Facts.Kind != MCKind::Campaign && map.List.Facts.File == lowered; });
    return map == Played().end() ? std::string() : MCMapPackage::AuthorsOf(map->List.Facts);
}
