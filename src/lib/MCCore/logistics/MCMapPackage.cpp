// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCMapPackage.h"

#include "lib/MCJsonText.h"
#include "lib/MCLz.h"
#include "main/MCGamePaths.h"
#include "mission/MCMissionSource.h"
#include "network/MCMatchFeatures.h"
#include "platform/MCSafePath.h"

// miniz is built without stdio or time (MCCore.vcxproj, MCEditor.vcxproj, src/cmake/libraries.cmake); its header is
// read the same.
#define MINIZ_NO_STDIO
#define MINIZ_NO_TIME
#include "miniz.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <ranges>
#include <set>
#include <utility>

using namespace MCMapPackage;

namespace
{
    /// <summary>The one format there is so far: a game reads a map's of a later one only once it's updated.</summary>
    constexpr int64_t Format = 1;
    /// <summary>The most bytes of map.json: a list of <see cref="MostCampaignFiles"/> takes most of it.</summary>
    constexpr uint64_t MostListBytes = 1ull << 20;
    /// <summary>The most entries of a zip: its files, its list, and the folders some programs give entries of their own.</summary>
    constexpr uint32_t MostEntries = 2 * MostCampaignFiles;
    constexpr size_t MostAuthors = 8;
    constexpr size_t MostNeeds = 32;
    constexpr size_t LongestId = 48;
    /// <summary>A campaign's names the folder of its saves (MCFanCampaign::IsId).</summary>
    constexpr size_t LongestCampaignId = 32;
    /// <summary>The digits, in base 16, a new id ends in, after a dash.</summary>
    constexpr size_t IdDigits = 8;
    constexpr size_t LongestFile = 32;
    constexpr char Separator = '/';

    // map.json's members.
    constexpr std::string_view FormatMember = "format";
    constexpr std::string_view IdMember = "id";
    constexpr std::string_view VersionMember = "version";
    constexpr std::string_view NameMember = "name";
    constexpr std::string_view MadeMember = "made";
    constexpr std::string_view KindMember = "kind";
    constexpr std::string_view FileMember = "file";
    constexpr std::string_view AuthorsMember = "authors";
    constexpr std::string_view NeedsMember = "needs";
    constexpr std::string_view BytesMember = "bytes";
    constexpr std::string_view FilesMember = "files";
    constexpr std::string_view PathMember = "path";
    constexpr std::string_view Sha256Member = "sha256";
    // A campaign's; an operation's name and missions are members of it.
    constexpr std::string_view SummaryMember = "summary";
    constexpr std::string_view SlotMember = "slot";
    constexpr std::string_view OperationsMember = "operations";
    constexpr std::string_view MissionsMember = "missions";
    /// <summary>MechCommander's slot and Desperate Measures', as campaign.json has them (MCFanCampaign::OriginalSlot).</summary>
    constexpr std::array<std::string_view, 2> SlotWords = {"original", "expansion"};
    constexpr std::string_view CampaignWord = "campaign";

    constexpr std::string_view SaveFolder = "data/savegame/";
    constexpr std::string_view MissionFolder = "data/missions/";
    constexpr std::string_view WarriorFolder = "data/missions/warriors/";
    constexpr std::string_view ProfileFolder = "data/missions/profiles/";
    constexpr std::string_view TerrainFolder = "data/terrain/";
    constexpr std::array<std::string_view, 5> MapFolders = {SaveFolder, MissionFolder, WarriorFolder, ProfileFolder,
                                                            TerrainFolder};

    /// <summary>The room file and the single-player start, by <see cref="MCKind"/>; a campaign's is a mission's.</summary>
    constexpr std::array<std::string_view, 3> SaveTypes = {".mpk", ".sol", ".sol"};
    constexpr std::array<std::string_view, 6> MissionTypes = {".fit", ".abl", ".abi", ".txt", ".pur", ".mission.json"};
    constexpr std::array<std::string_view, 3> WarriorTypes = {".fit", ".abl", ".abi"};
    constexpr std::array<std::string_view, 1> ProfileTypes = {".fit"};
    constexpr std::array<std::string_view, 12> TerrainTypes = {
        ".fit", ".elv", ".dat", ".gmm", ".bdg", ".obj", ".pre", ".tga", ".log.tga", ".log24.tga", ".tga.hd", ".log.hd"};

    /// <summary>The kinds of file a map has in each of <see cref="MapFolders"/>, in its order.</summary>
    constexpr std::array<std::span<const std::string_view>, MapFolders.size()> FolderTypes = {
        SaveTypes, MissionTypes, WarriorTypes, ProfileTypes, TerrainTypes};

    /// <summary>A mission's briefing, which the game shows before each of a campaign's or a single-player one.</summary>
    constexpr std::string_view BriefingType = ".txt";
    /// <summary>What a single-player mission's campaign of one is called before its name (MCSaves::ReadSolo).</summary>
    constexpr std::string_view SoloMaster = "campaign";

    /// <summary>What comes before and after a map's name in a file of its in data/missions/.</summary>
    using MCAround = std::pair<std::string_view, std::string_view>;
    constexpr std::array<MCAround, 9> MissionNames = {{{"", ".fit"},
                                                       {"", ".abl"},
                                                       {"", "_mp.abi"},
                                                       {"", "_lop.abi"},
                                                       {"", "_init.abi"},
                                                       {"", "_str.abi"},
                                                       {"", "_var.abi"},
                                                       {"", "_own.abi"},
                                                       {"", ".mission.json"}}};
    /// <summary>
    /// Besides, a match's: each side's briefing. Only a match's: cridge.txt is mission cridge's briefing as well.
    /// </summary>
    constexpr std::array<MCAround, 2> MatchNames = {{{"is", BriefingType}, {"c", BriefingType}}};
    /// <summary>Or a single-player mission's, a campaign's too.</summary>
    constexpr std::array<MCAround, 3> SoloNames = {{{"", BriefingType}, {SoloMaster, ".fit"}, {"", ".pur"}}};

    /// <summary>What every map has besides its room file or start: the game stops on a map without one of them.</summary>
    constexpr std::array<std::pair<std::string_view, std::string_view>, 9> EveryMaps = {{{MissionFolder, ".fit"},
                                                                                         {MissionFolder, ".abl"},
                                                                                         {TerrainFolder, ".fit"},
                                                                                         {TerrainFolder, ".elv"},
                                                                                         {TerrainFolder, ".dat"},
                                                                                         {TerrainFolder, ".gmm"},
                                                                                         {TerrainFolder, ".bdg"},
                                                                                         {TerrainFolder, ".obj"},
                                                                                         {TerrainFolder, ".pre"}}};

    constexpr std::string_view NotAPackage = "It isn't a map package.";
    constexpr std::string_view TooLarge = "It holds more than a map can.";
    constexpr std::string_view TooLargeCampaign = "It holds more than a campaign can.";
    constexpr std::string_view Damaged = "It's damaged.";

#pragma pack(push, 1)
    /// <summary>An entry of the directory a .dpk starts with, after the number of them, as 1998's archives' (.fst).</summary>
    struct MCOldEntry
    {
        int32_t Offset;
        /// <summary>The bytes stored, and unpacked: the same when they aren't packed.</summary>
        int32_t Stored;
        int32_t Unpacked;
        std::array<char, 250> Name;
    };
#pragma pack(pop)

    static_assert(sizeof(MCOldEntry) == 0x106);
    constexpr std::string_view OldArchiveExtension = ".fst";

    /// <summary>A stranger's path as a message shows it: nothing in it but printable ASCII, and not too much.</summary>
    std::string Shown(std::string_view path)
    {
        constexpr size_t Longest = 80;
        std::string shown(path.substr(0, Longest));
        std::ranges::replace_if(shown, [](char c) { return c < ' ' || c > '~'; }, '?');
        return path.size() > Longest ? shown + "..." : shown;
    }

    /// <summary>The folder of <see cref="MapFolders"/> <paramref name="path"/> is in, by its place there.</summary>
    std::optional<size_t> FolderOf(std::string_view path)
    {
        const std::string_view folder = path.substr(0, path.rfind(Separator) + 1);
        const auto found = std::ranges::find(MapFolders, folder);
        return found == MapFolders.end() ? std::nullopt
                                         : std::optional(static_cast<size_t>(found - MapFolders.begin()));
    }

    bool IsDigit(char c)
    {
        return c >= '0' && c <= '9';
    }

    /// <summary>
    /// Whether a launch writes a file called <paramref name="name"/> for the mission to load, as if it were in
    /// <paramref name="folder"/> (main/MCGamePaths.h): a map's own there would be loaded in its place.
    /// </summary>
    bool IsLaunchs(std::string_view folder, std::string_view name)
    {
        const auto isNumbered = [name](std::string_view before)
        { return name.starts_with(before) && std::ranges::all_of(name.substr(before.size()), IsDigit); };

        return (folder == MissionFolder && name == MissionStartFile) ||
               (folder == SaveFolder && IsCampaignStateFile(name)) ||
               (folder == ProfileFolder && (isNumbered(LaunchedUnitFile) || isNumbered(LaunchedMatchUnitFile))) ||
               (folder == WarriorFolder && (isNumbered(LaunchedPilotFile) ||
                                            name == Lowered(std::format("{}{}", MissionStartFile, StartOrdersSuffix))));
    }

    /// <summary>What's wrong with <paramref name="path"/> as any map's file, a sentence.</summary>
    std::optional<std::string> PathMistake(std::string_view path)
    {
        if (const std::string problem = MCSafePath::Problem(path); !problem.empty())
        {
            return std::format("One of its files' names, \"{}\", {}.", Shown(path), problem);
        }

        if (path != Lowered(path))
        {
            return std::format("One of its files' names, {}, isn't in small letters.", path);
        }

        const std::optional<size_t> folder = FolderOf(path);

        if (!folder.has_value())
        {
            return std::format("{} isn't in a folder a map has files in.", path);
        }

        const std::string_view name = path.substr(MapFolders[*folder].size());
        // A script's own name may have a dot in it.
        const size_t dot = MapFolders[*folder] == WarriorFolder ? name.rfind('.') : name.find('.');
        const std::string_view type = name.substr((std::min)(dot, name.size()));

        if (type.size() == name.size() || !std::ranges::contains(FolderTypes[*folder], type))
        {
            return std::format("{} isn't a kind of file a map has there.", path);
        }

        if (IsLaunchs(MapFolders[*folder], name.substr(0, name.size() - type.size())))
        {
            return std::format("{} has a name the game keeps for itself.", path);
        }

        return std::nullopt;
    }

    /// <summary>
    /// The paths of what the game stops on without: a map's, or those of every mission of a campaign. Of a .dpk's
    /// (<paramref name="isOld"/>), those that go by its map's name: the others have one made up for them.
    /// </summary>
    std::vector<std::string> NeededBy(const MCFacts& facts, bool isOld)
    {
        const bool isCampaign = facts.Kind == MCKind::Campaign;
        std::vector<std::string> needed = {
            isCampaign ? StartOf(facts)
                       : std::format("{}{}{}", SaveFolder, facts.File, SaveTypes[static_cast<size_t>(facts.Kind)])};
        const std::vector<std::string> maps = isOld        ? std::vector<std::string>()
                                              : isCampaign ? MCCampaignMissions(facts.Campaign.Operations)
                                                           : std::vector<std::string>{facts.File};

        for (const std::string& map : maps)
        {
            std::ranges::transform(EveryMaps, std::back_inserter(needed), [&map](const auto& every)
                                   { return std::format("{}{}{}", every.first, map, every.second); });

            // A match plays without its briefings.
            if (facts.Kind != MCKind::Match)
            {
                needed.push_back(std::format("{}{}{}", MissionFolder, map, BriefingType));
            }
        }

        // The game plays one as a campaign of one mission, by this file.
        if (facts.Kind == MCKind::Solo)
        {
            needed.push_back(std::format("{}{}{}.fit", MissionFolder, SoloMaster, facts.File));
        }

        return needed;
    }

    /// <summary>The paths a package may have files of its map's or its campaign's missions' at.</summary>
    std::set<std::string, std::less<>> AllowedIn(const MCFacts& facts)
    {
        std::set<std::string, std::less<>> allowed;

        if (facts.Kind != MCKind::Campaign)
        {
            std::ranges::move(OwnPathsOf(facts.File, facts.Kind), std::inserter(allowed, allowed.end()));
            return allowed;
        }

        // Its first mission's start alone: another's would be a single-player mission of its own.
        allowed.insert(StartOf(facts));

        for (const std::string& map : MCCampaignMissions(facts.Campaign.Operations))
        {
            std::ranges::copy(OwnPathsOf(map, facts.Kind) | std::views::drop(1), std::inserter(allowed, allowed.end()));
        }

        return allowed;
    }

    bool IsWhole(std::string_view text, bool (*fits)(char))
    {
        return !text.empty() && std::ranges::all_of(text, fits);
    }

    bool IsId(std::string_view text)
    {
        return text.size() <= LongestId &&
               IsWhole(text, [](char c) { return IsDigit(c) || (c >= 'a' && c <= 'z') || c == '-'; });
    }

    /// <summary>
    /// Whether <paramref name="text"/> can be a campaign's id. It ends as a new one does, which none of the release's
    /// campaigns' does: its saves are kept by it, and theirs stay theirs, when the campaign is removed too.
    /// </summary>
    bool IsCampaignId(std::string_view text)
    {
        constexpr auto IsHex = [](char c) { return IsDigit(c) || (c >= 'a' && c <= 'f'); };
        return IsId(text) && text.size() <= LongestCampaignId && text.size() > IdDigits + 1 && !text.starts_with('-') &&
               text[text.size() - IdDigits - 1] == '-' && IsWhole(text.substr(text.size() - IdDigits), IsHex);
    }

    /// <summary>Whether <paramref name="text"/> is a day as 2026-12-25.</summary>
    bool IsDay(std::string_view text)
    {
        constexpr std::string_view Shape = "0000-00-00";
        return text.size() == Shape.size() && std::ranges::equal(text, Shape, [](char c, char shape)
                                                                 { return shape == '0' ? IsDigit(c) : c == shape; });
    }

    size_t MostFilesOf(MCKind kind)
    {
        return kind == MCKind::Campaign ? MostCampaignFiles : MostFiles;
    }

    /// <summary>What's wrong with a list, however it came: its files' names, number and sizes, and what it lacks.</summary>
    std::optional<std::string> ListMistake(const MCList& list)
    {
        const bool isCampaign = list.Facts.Kind == MCKind::Campaign;
        const std::string_view tooLarge = isCampaign ? TooLargeCampaign : TooLarge;

        if (list.Files.empty() || list.Files.size() > MostFilesOf(list.Facts.Kind))
        {
            return std::string(list.Files.empty() ? NotAPackage : tooLarge);
        }

        const std::string_view file = list.Facts.File;
        const std::set<std::string, std::less<>> allowed = AllowedIn(list.Facts);
        const uint64_t mostBytes = isCampaign ? MostCampaignBytes : MostBytes;
        std::set<std::string_view> paths;
        uint64_t bytes = 0;

        for (const MCListedFile& listed : list.Files)
        {
            if (std::optional<std::string> mistake = PathMistake(listed.Path); mistake.has_value())
            {
                return mistake;
            }

            if (!paths.insert(listed.Path).second)
            {
                return std::format("It lists {} twice.", listed.Path);
            }

            // Compared before it's added, as a size may be any number at all.
            if (listed.Bytes > mostBytes - bytes)
            {
                return std::string(tooLarge);
            }

            bytes += listed.Bytes;

            // A .dpk's files go by a made-up name, but for the one the game lists.
            const bool isMaps =
                list.Old ? !listed.Path.starts_with(SaveFolder) : NameIn(listed.Path).empty() && !file.empty();

            if (!isMaps && !allowed.contains(listed.Path))
            {
                return isCampaign ? std::format("{} isn't a file of the campaign {}'s missions.", listed.Path, file)
                                  : std::format("{} isn't a file of the map {}.", listed.Path, file);
            }
        }

        if (list.Old && std::ranges::none_of(paths, [](std::string_view path)
                                             { return path.starts_with(MissionFolder) && path.ends_with(".fit"); }))
        {
            return "It has no mission.";
        }

        const std::vector<std::string> needed = NeededBy(list.Facts, list.Old);
        const auto lacking =
            std::ranges::find_if(needed, [&paths](const std::string& path) { return !paths.contains(path); });
        return lacking == needed.end() ? std::nullopt
                                       : std::optional(std::format("It lacks {}, which the game needs.", *lacking));
    }

    /// <summary>The text of member <paramref name="name"/>; empty for another kind of value or none.</summary>
    std::string TextIn(const MCOrderedJson& json, std::string_view name)
    {
        const auto found = json.find(name);
        return found != json.end() && found->is_string() ? found->get<std::string>() : std::string();
    }

    std::optional<uint64_t> CountIn(const MCOrderedJson& json, std::string_view name)
    {
        const auto found = json.find(name);
        return found != json.end() && found->is_number_unsigned() ? std::optional(found->get<uint64_t>())
                                                                  : std::nullopt;
    }

    /// <summary>The texts of the list <paramref name="name"/>; none for something else or too many.</summary>
    std::optional<std::vector<std::string>> TextsIn(const MCOrderedJson& json, std::string_view name, size_t most)
    {
        const auto found = json.find(name);

        if (found == json.end())
        {
            return std::vector<std::string>();
        }

        if (!found->is_array() || found->size() > most ||
            !std::ranges::all_of(*found, [](const MCOrderedJson& text) { return text.is_string(); }))
        {
            return std::nullopt;
        }

        return found->get<std::vector<std::string>>();
    }

    std::string BadMember(std::string_view name)
    {
        return std::format("Its {} has a wrong \"{}\", or none.", ListName, name);
    }

    /// <summary>The kind <paramref name="word"/> is; none for a word this game doesn't know.</summary>
    std::optional<MCKind> KindOf(std::string_view word)
    {
        const auto kind = std::ranges::find(MCMissionWords::Kinds, word);
        return word == CampaignWord ? std::optional(MCKind::Campaign)
               : kind != MCMissionWords::Kinds.end()
                   ? std::optional(static_cast<MCKind>(kind - MCMissionWords::Kinds.begin()))
                   : std::nullopt;
    }

    std::string_view WordOf(MCKind kind)
    {
        return kind == MCKind::Campaign ? CampaignWord : MCMissionWords::Kinds[static_cast<size_t>(kind)];
    }

    /// <summary>The operations <paramref name="json"/> lists, each with a mission at least; none for anything else.</summary>
    std::optional<std::vector<MCCampaignOperation>> OperationsIn(const MCOrderedJson& json)
    {
        const auto listed = json.find(OperationsMember);

        if (listed == json.end() || !listed->is_array() || listed->empty() ||
            listed->size() > MCCampaignLimit::Missions)
        {
            return std::nullopt;
        }

        std::vector<MCCampaignOperation> operations;
        std::set<std::string> missions;

        for (const MCOrderedJson& entry : *listed)
        {
            std::optional<std::vector<std::string>> names =
                entry.is_object() ? TextsIn(entry, MissionsMember, MCCampaignLimit::Missions) : std::nullopt;
            const std::string name = entry.is_object() ? TextIn(entry, NameMember) : std::string();

            if (!names.has_value() || names->empty() || !MCCampaignLineMistake(name, MCCampaignLimit::Name).empty() ||
                !std::ranges::all_of(*names,
                                     [&missions](const std::string& mission)
                                     {
                                         return IsFileName(mission) && !IsCampaignStateFile(mission) &&
                                                missions.insert(mission).second;
                                     }))
            {
                return std::nullopt;
            }

            operations.push_back({.Name = name, .Missions = std::move(*names)});
        }

        return missions.size() <= MCCampaignLimit::Missions ? std::optional(std::move(operations)) : std::nullopt;
    }

    /// <summary>What <paramref name="json"/> says of a campaign besides what it says of any package.</summary>
    MCResult<MCCampaignFacts> CampaignFactsOf(const MCOrderedJson& json)
    {
        const auto slot = std::ranges::find(SlotWords, TextIn(json, SlotMember));
        std::optional<std::vector<MCCampaignOperation>> operations = OperationsIn(json);
        MCCampaignFacts facts{.Summary = TextIn(json, SummaryMember), .Expansion = slot == SlotWords.begin() + 1};
        const std::array<std::pair<std::string_view, bool>, 4> right = {
            {{NameMember, MCCampaignLineMistake(TextIn(json, NameMember), MCCampaignLimit::Name).empty()},
             {SummaryMember, MCCampaignLineMistake(facts.Summary, MCCampaignLimit::Summary).empty()},
             {SlotMember, slot != SlotWords.end()},
             {OperationsMember, operations.has_value()}}};

        if (const auto wrong = std::ranges::find(right, false, &std::pair<std::string_view, bool>::second);
            wrong != right.end())
        {
            return std::unexpected(BadMember(wrong->first));
        }

        facts.Operations = std::move(*operations);
        return facts;
    }

    /// <summary>What <paramref name="json"/> says of the map; a .dpk's has only its files' name and kind.</summary>
    MCResult<MCFacts> FactsOf(const MCOrderedJson& json, bool old)
    {
        MCFacts facts{.Id = TextIn(json, IdMember),
                      .Version = TextIn(json, VersionMember),
                      .Name = TextIn(json, NameMember),
                      .Made = TextIn(json, MadeMember),
                      .File = TextIn(json, FileMember)};
        const std::optional<MCKind> kind = KindOf(TextIn(json, KindMember));
        std::optional<std::vector<std::string>> authors = TextsIn(json, AuthorsMember, MostAuthors);
        std::optional<std::vector<std::string>> needs = TextsIn(json, NeedsMember, MostNeeds);
        const std::array<std::pair<std::string_view, bool>, 8> right = {
            {{IdMember, !kind.has_value() || IsIdOf(facts.Id, *kind)},
             {VersionMember, old || IsVersion(facts.Version)},
             {NameMember, IsName(facts.Name)},
             {MadeMember, old || IsDay(facts.Made)},
             {KindMember, kind.has_value()},
             {FileMember, old ? MCSafePath::Problem(facts.File).empty() : IsFileName(facts.File)},
             {AuthorsMember, authors.has_value() && std::ranges::all_of(*authors, IsName)},
             {NeedsMember, needs.has_value()}}};

        if (const auto wrong = std::ranges::find(right, false, &std::pair<std::string_view, bool>::second);
            wrong != right.end())
        {
            return std::unexpected(BadMember(wrong->first));
        }

        facts.Kind = *kind;
        facts.Authors = std::move(*authors);
        facts.Needs = std::move(*needs);

        if (std::ranges::any_of(facts.Needs, [](const std::string& word) { return !MCMatchNeedsOf(word).Playable(); }))
        {
            return std::unexpected(std::format("{} needs a newer version of the game.", facts.Name));
        }

        if (facts.Kind == MCKind::Campaign)
        {
            MCResult<MCCampaignFacts> campaign = CampaignFactsOf(json);

            if (!campaign.has_value())
            {
                return std::unexpected(campaign.error());
            }

            facts.Campaign = std::move(*campaign);
        }

        return facts;
    }

    /// <summary>The list of <paramref name="files"/>, hashed.</summary>
    MCList ListFor(MCFacts facts, const std::vector<MCMapFile>& files, bool old)
    {
        MCList list{.Facts = std::move(facts), .Old = old};
        std::ranges::transform(files, std::back_inserter(list.Files),
                               [](const MCMapFile& file)
                               {
                                   return MCListedFile{.Path = file.Path,
                                                       .Bytes = file.Bytes.size(),
                                                       .Sha256 = MCSha256::Of(std::span<const uint8_t>(file.Bytes))};
                               });
        return list;
    }

    /// <summary>
    /// A package of <paramref name="list"/>, each of its files as <paramref name="read"/> gives it, which is told its place
    /// and gives nothing for one it can't.
    /// </summary>
    template <typename Reads> MCResult<MCPackage> Filled(MCList list, Reads&& read)
    {
        MCPackage package{.List = std::move(list)};

        for (const MCListedFile& listed : package.List.Files)
        {
            std::optional<std::vector<uint8_t>> bytes = read(listed);

            if (!bytes.has_value() || bytes->size() != listed.Bytes ||
                MCSha256::Of(std::span<const uint8_t>(*bytes)) != listed.Sha256)
            {
                return std::unexpected(
                    std::format("Its {} isn't as its {} says: it's damaged or was changed.", listed.Path, ListName));
            }

            package.Files.push_back({.Path = listed.Path, .Bytes = std::move(*bytes)});
        }

        return package;
    }

    /// <summary>A zip in memory, being read.</summary>
    class MCZipIn
    {
    public:
        explicit MCZipIn(std::span<const uint8_t> bytes)
            : _Open(mz_zip_reader_init_mem(&_Zip, bytes.data(), bytes.size(), 0) != MZ_FALSE)
        {
        }

        ~MCZipIn()
        {
            if (_Open)
            {
                mz_zip_reader_end(&_Zip);
            }
        }

        MCZipIn(const MCZipIn&) = delete;
        MCZipIn& operator=(const MCZipIn&) = delete;

        /// <summary>Finds its files, by their names; or what's wrong with one of them.</summary>
        std::optional<std::string> Look()
        {
            const uint32_t count = _Open ? mz_zip_reader_get_num_files(&_Zip) : 0;

            if (count == 0 || count > MostEntries)
            {
                return std::string(count == 0 ? NotAPackage : TooLarge);
            }

            for (uint32_t index = 0; index < count; index++)
            {
                mz_zip_archive_file_stat entry{};

                if (mz_zip_reader_file_stat(&_Zip, index, &entry) == MZ_FALSE)
                {
                    return std::string(Damaged);
                }

                // The name's length with its end: one with a 0 in it, or cut short, isn't what it shows.
                std::string_view name = entry.m_filename;
                const bool isCut = mz_zip_reader_get_filename(&_Zip, index, nullptr, 0) != name.size() + 1;

                if (entry.m_is_directory != MZ_FALSE && name.ends_with(Separator))
                {
                    name.remove_suffix(1);
                }

                if (const std::string problem = isCut ? "isn't whole" : MCSafePath::Problem(name); !problem.empty())
                {
                    return std::format("One of its files' names, \"{}\", {}.", Shown(name), problem);
                }

                if (entry.m_is_encrypted != MZ_FALSE || entry.m_is_supported == MZ_FALSE)
                {
                    return std::format("Its {} is packed in a way the game can't read.", name);
                }

                if (entry.m_is_directory != MZ_FALSE)
                {
                    continue;
                }

                if (!_Folded.insert(MCSafePath::Folded(name)).second)
                {
                    return std::format("It has two files called {}.", name);
                }

                _Files.emplace(name, MCEntry{.Index = index, .Bytes = entry.m_uncomp_size});
            }

            return std::nullopt;
        }

        bool Has(std::string_view name) const { return _Files.contains(name); }
        auto Names() const { return std::views::keys(_Files); }

        /// <summary>File <paramref name="name"/>, unpacked; none when it's over <paramref name="most"/> or damaged.</summary>
        std::optional<std::vector<uint8_t>> Unpack(std::string_view name, uint64_t most)
        {
            const auto found = _Files.find(name);

            if (found == _Files.end() || found->second.Bytes > most)
            {
                return std::nullopt;
            }

            // miniz fills this and no more, and fails on an entry that holds more or less than it claims.
            std::vector<uint8_t> bytes(static_cast<size_t>(found->second.Bytes));
            return mz_zip_reader_extract_to_mem(&_Zip, found->second.Index, bytes.data(), bytes.size(), 0) != MZ_FALSE
                       ? std::optional(std::move(bytes))
                       : std::nullopt;
        }

    private:
        struct MCEntry
        {
            uint32_t Index = 0;
            uint64_t Bytes = 0;
        };

        mz_zip_archive _Zip{};
        bool _Open;
        std::map<std::string, MCEntry, std::less<>> _Files;
        std::set<std::string> _Folded;
    };

    std::string_view TextOfBytes(const std::vector<uint8_t>& bytes)
    {
        return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }

    /// <summary>
    /// The file <paramref name="path"/> in <paramref name="folder"/>; none when it isn't a plain file there: a link, or one
    /// in a linked folder, may lead anywhere on the computer.
    /// </summary>
    std::optional<std::vector<uint8_t>> PlainFileIn(const std::filesystem::path& folder, std::string_view path,
                                                    uint64_t most)
    {
        std::filesystem::path file = folder;
        std::error_code error;

        for (const auto part : std::views::split(path, Separator))
        {
            file /= std::string_view(part);

            if (std::filesystem::is_symlink(file, error))
            {
                return std::nullopt;
            }
        }

        return BytesOf(file, most);
    }

    MCResult<MCPackage> FromFolder(const std::filesystem::path& folder)
    {
        const std::optional<std::vector<uint8_t>> text = PlainFileIn(folder, ListName, MostListBytes);

        if (!text.has_value())
        {
            return std::unexpected(std::format("Its {} can't be read.", ListName));
        }

        MCResult<MCList> list = ListOf(TextOfBytes(*text));

        if (!list.has_value())
        {
            return std::unexpected(list.error());
        }

        return Filled(std::move(*list),
                      [&folder](const MCListedFile& listed) { return PlainFileIn(folder, listed.Path, listed.Bytes); });
    }

    /// <summary>
    /// The directory <paramref name="start"/> starts with, in an archive of <paramref name="whole"/> bytes; none when it
    /// isn't one.
    /// </summary>
    std::optional<std::vector<MCOldEntry>> DirectoryIn(std::span<const uint8_t> start, uint64_t whole)
    {
        int32_t count = 0;

        if (start.size() < sizeof(count))
        {
            return std::nullopt;
        }

        std::memcpy(&count, start.data(), sizeof(count));

        if (count <= 0 || static_cast<uint64_t>(count) > (whole - sizeof(count)) / sizeof(MCOldEntry) ||
            static_cast<uint64_t>(count) > (start.size() - sizeof(count)) / sizeof(MCOldEntry))
        {
            return std::nullopt;
        }

        std::vector<MCOldEntry> entries(static_cast<size_t>(count));
        std::memcpy(entries.data(), start.data() + sizeof(count), entries.size() * sizeof(MCOldEntry));
        return entries;
    }

    /// <summary>An archived file's path as a map's list has them.</summary>
    std::string PathOf(const MCOldEntry& entry)
    {
        std::string path = Lowered({entry.Name.begin(), std::ranges::find(entry.Name, '\0')});
        std::ranges::replace(path, '\\', Separator);
        return path;
    }

    /// <summary>What a .dpk may still hold, unpacked: its own files, its archives and the files in them are counted together.</summary>
    struct MCOldRoom
    {
        size_t Files = MostFiles;
        uint64_t Bytes = MostBytes;
    };

    /// <summary>The files of a .dpk, or of an archive in it, unpacked, and taken from <paramref name="room"/>.</summary>
    MCResult<std::vector<MCMapFile>> OldFilesOf(std::span<const uint8_t> archive, MCOldRoom& room)
    {
        const std::optional<std::vector<MCOldEntry>> entries = DirectoryIn(archive, archive.size());

        if (!entries.has_value())
        {
            return std::unexpected(std::string(NotAPackage));
        }

        if (entries->size() > room.Files)
        {
            return std::unexpected(std::string(TooLarge));
        }

        room.Files -= entries->size();
        std::vector<MCMapFile> files;
        const uint64_t directoryEnd = sizeof(int32_t) + entries->size() * sizeof(MCOldEntry);
        // Files that share their bytes would unpack a small archive again and again: together they're no more than it has.
        uint64_t stillStored = archive.size() - directoryEnd;

        for (const MCOldEntry& entry : *entries)
        {
            const bool isInside =
                entry.Offset >= 0 && entry.Stored >= 0 && entry.Unpacked >= 0 &&
                static_cast<uint64_t>(entry.Stored) <= stillStored &&
                (entry.Stored == 0 || static_cast<uint64_t>(entry.Offset) >= directoryEnd) &&
                static_cast<uint64_t>(entry.Offset) + static_cast<uint64_t>(entry.Stored) <= archive.size();

            if (!isInside)
            {
                return std::unexpected(std::string(Damaged));
            }

            stillStored -= static_cast<uint64_t>(entry.Stored);

            if (static_cast<uint64_t>(entry.Unpacked) > room.Bytes)
            {
                return std::unexpected(std::string(TooLarge));
            }

            room.Bytes -= static_cast<uint64_t>(entry.Unpacked);

            const std::span<const uint8_t> stored =
                archive.subspan(static_cast<size_t>(entry.Offset), static_cast<size_t>(entry.Stored));
            MCMapFile file{.Path = PathOf(entry), .Bytes = std::vector<uint8_t>(static_cast<size_t>(entry.Unpacked))};

            if (entry.Stored == entry.Unpacked)
            {
                std::ranges::copy(stored, file.Bytes.begin());
            }
            else if (LZDecomp(file.Bytes, stored) != entry.Unpacked)
            {
                return std::unexpected(std::string(Damaged));
            }

            files.push_back(std::move(file));
        }

        return files;
    }

    MCResult<MCPackage> FromZip(std::span<const uint8_t> zip)
    {
        MCZipIn in(zip);

        if (std::optional<std::string> mistake = in.Look(); mistake.has_value())
        {
            return std::unexpected(std::move(*mistake));
        }

        if (!in.Has(ListName))
        {
            return std::unexpected(std::format("It isn't a map package: it has no {}.", ListName));
        }

        const std::optional<std::vector<uint8_t>> text = in.Unpack(ListName, MostListBytes);

        if (!text.has_value())
        {
            return std::unexpected(std::string(Damaged));
        }

        MCResult<MCList> list = ListOf(TextOfBytes(*text));

        if (!list.has_value())
        {
            return std::unexpected(list.error());
        }

        std::set<std::string_view> listed = {ListName};

        for (const MCListedFile& file : list->Files)
        {
            listed.insert(file.Path);

            if (!in.Has(file.Path))
            {
                return std::unexpected(std::format("It lacks {}, which its {} lists.", file.Path, ListName));
            }
        }

        for (const std::string& name : in.Names())
        {
            if (!listed.contains(name))
            {
                return std::unexpected(std::format("It has {}, which its {} doesn't list.", Shown(name), ListName));
            }
        }

        return Filled(std::move(*list), [&in](const MCListedFile& file) { return in.Unpack(file.Path, file.Bytes); });
    }

    MCResult<MCPackage> FromOld(std::span<const uint8_t> dpk)
    {
        MCOldRoom room;
        MCResult<std::vector<MCMapFile>> outer = OldFilesOf(dpk, room);

        if (!outer.has_value())
        {
            return std::unexpected(outer.error());
        }

        // The file the game lists, and an archive of all the others, which MCXTRACT.EXE put in the game's folder.
        std::vector<MCMapFile> files;

        for (MCMapFile& file : *outer)
        {
            if (!file.Path.ends_with(OldArchiveExtension) || file.Path.contains(Separator))
            {
                files.push_back(std::move(file));
                continue;
            }

            MCResult<std::vector<MCMapFile>> inner = OldFilesOf(file.Bytes, room);

            if (!inner.has_value())
            {
                return std::unexpected(inner.error());
            }

            std::ranges::move(*inner, std::back_inserter(files));
        }

        const auto save =
            std::ranges::find_if(files, [](const MCMapFile& file) { return file.Path.starts_with(SaveFolder); });

        if (save == files.end())
        {
            return std::unexpected("It has no map the game can list: no .mpk or .sol.");
        }

        MCFacts facts{.Kind = save->Path.ends_with(SaveTypes[static_cast<size_t>(MCKind::Solo)]) ? MCKind::Solo
                                                                                                 : MCKind::Match,
                      .File = std::string(NameIn(save->Path))};
        facts.Name = facts.File;
        MCList list = ListFor(std::move(facts), files, true);

        if (std::optional<std::string> mistake = ListMistake(list); mistake.has_value())
        {
            return std::unexpected(std::move(*mistake));
        }

        // It has no id: its files' own hashes stand for one, so the same .dpk is the same map.
        constexpr size_t HashDigits = 16;
        list.Facts.Id = "dpk-" + MCSha256::Hex(MCSha256::Of(TextOf(list))).substr(0, HashDigits);
        return MCPackage{.List = std::move(list), .Files = std::move(files)};
    }

    /// <summary>The numbers of a version, in order; none for a text that isn't one.</summary>
    std::optional<std::vector<uint32_t>> NumbersOf(std::string_view version)
    {
        constexpr size_t MostNumbers = 4;
        constexpr size_t MostDigits = 6;
        std::vector<uint32_t> numbers;

        for (const auto part : std::views::split(version, '.'))
        {
            const std::string_view digits(part);

            if (!IsWhole(digits, IsDigit) || digits.size() > MostDigits || numbers.size() == MostNumbers)
            {
                return std::nullopt;
            }

            // Digits alone, and too few to be too large a number: it can't fail.
            std::from_chars(digits.data(), digits.data() + digits.size(), numbers.emplace_back());
        }

        return numbers.empty() ? std::nullopt : std::optional(std::move(numbers));
    }
}

std::string MCMapPackage::Lowered(std::string_view text)
{
    std::string lowered(text);
    std::ranges::transform(lowered, lowered.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return lowered;
}

std::optional<std::vector<uint8_t>> MCMapPackage::BytesOf(const std::filesystem::path& path, uint64_t most)
{
    std::error_code error;
    const uintmax_t size = std::filesystem::is_regular_file(path, error) ? std::filesystem::file_size(path, error) : 0;
    std::ifstream file(path, std::ios::binary);

    if (error || !file || size > most)
    {
        return std::nullopt;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<uintmax_t>(file.gcount()) == size ? std::optional(std::move(bytes)) : std::nullopt;
}

std::vector<std::string> MCMapPackage::ArchivedIn(const std::filesystem::path& archive)
{
    std::ifstream file(archive, std::ios::binary);
    std::error_code error;
    const uintmax_t whole = std::filesystem::file_size(archive, error);
    int32_t count = 0;

    if (error || !file.read(reinterpret_cast<char*>(&count), sizeof(count)) || count <= 0 ||
        static_cast<uintmax_t>(count) > whole / sizeof(MCOldEntry))
    {
        return {};
    }

    std::vector<uint8_t> start(sizeof(count) + static_cast<size_t>(count) * sizeof(MCOldEntry));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(start.data()), static_cast<std::streamsize>(start.size()));
    std::vector<std::string> paths;

    if (const std::optional<std::vector<MCOldEntry>> entries =
            file ? DirectoryIn(start, whole) : std::optional<std::vector<MCOldEntry>>();
        entries.has_value())
    {
        std::ranges::transform(*entries, std::back_inserter(paths), PathOf);
    }

    return paths;
}

std::span<const std::string_view> MCMapPackage::Folders()
{
    return MapFolders;
}

std::string_view MCMapPackage::NameIn(std::string_view path)
{
    const std::optional<size_t> folder = FolderOf(path);

    if (!folder.has_value() || MapFolders[*folder] == WarriorFolder || MapFolders[*folder] == ProfileFolder)
    {
        return {};
    }

    const std::string_view name = path.substr(MapFolders[*folder].size());
    return name.substr(0, name.find('.'));
}

std::vector<std::string> MCMapPackage::OwnPathsOf(std::string_view file, MCKind kind)
{
    std::vector<std::string> paths = {std::format("{}{}{}", SaveFolder, file, SaveTypes[static_cast<size_t>(kind)])};
    const auto addNamed = [&paths, file](std::span<const MCAround> names)
    {
        std::ranges::transform(names, std::back_inserter(paths), [file](const MCAround& around)
                               { return std::format("{}{}{}{}", MissionFolder, around.first, file, around.second); });
    };

    addNamed(MissionNames);
    addNamed(kind == MCKind::Match ? std::span<const MCAround>(MatchNames) : SoloNames);
    std::ranges::transform(TerrainTypes, std::back_inserter(paths),
                           [file](std::string_view type) { return std::format("{}{}{}", TerrainFolder, file, type); });
    return paths;
}

std::string MCMapPackage::StartOf(const MCFacts& facts)
{
    const std::vector<std::string> missions = MCCampaignMissions(facts.Campaign.Operations);
    return missions.empty()
               ? std::string()
               : std::format("{}{}{}", SaveFolder, missions.front(), SaveTypes[static_cast<size_t>(MCKind::Campaign)]);
}

bool MCMapPackage::IsPackage(const std::filesystem::path& path)
{
    std::error_code error;

    if (std::filesystem::is_directory(path, error))
    {
        return std::filesystem::is_regular_file(path / ListName, error);
    }

    const std::u8string extension = path.extension().u8string();
    const std::string lowered = Lowered(std::string(extension.begin(), extension.end()));
    return (lowered == Extension || lowered == OldExtension) && std::filesystem::is_regular_file(path, error);
}

MCResult<MCPackage> MCMapPackage::Read(const std::filesystem::path& path)
{
    std::error_code error;

    if (std::filesystem::is_directory(path, error))
    {
        return FromFolder(path);
    }

    if (!std::filesystem::exists(path, error))
    {
        return std::unexpected("There's no such file.");
    }

    // Packing can't make a map's files larger by more than its list and its zip's own, which are less than this.
    constexpr uint64_t MostPackageBytes = MostCampaignBytes + 2 * MostListBytes;
    std::optional<std::vector<uint8_t>> bytes = BytesOf(path, MostPackageBytes);

    if (!bytes.has_value())
    {
        const bool isLarge = std::filesystem::file_size(path, error) > MostPackageBytes && !error;
        return std::unexpected(std::string(isLarge ? TooLarge : "It can't be read."));
    }

    return FromBytes(std::move(*bytes));
}

MCResult<MCPackage> MCMapPackage::FromBytes(std::vector<uint8_t> bytes)
{
    // Told by what it is: a package may have lost its ending on its way.
    constexpr std::array<uint8_t, 2> ZipStart = {'P', 'K'};
    const bool isZip =
        bytes.size() > ZipStart.size() && std::ranges::equal(ZipStart, std::span(bytes).first(ZipStart.size()));
    MCResult<MCPackage> package = isZip ? FromZip(bytes) : FromOld(bytes);

    if (package.has_value())
    {
        package->Whole = std::move(bytes);
    }

    return package;
}

MCResult<std::vector<uint8_t>> MCMapPackage::Zip(const MCFacts& facts, std::vector<MCMapFile> files)
{
    std::ranges::sort(files, {}, &MCMapFile::Path);
    const std::string text = TextOf(ListFor(facts, files, false));
    mz_zip_archive zip{};
    void* data = nullptr;
    size_t size = 0;
    bool made = mz_zip_writer_init_heap(&zip, 0, 0) != MZ_FALSE &&
                mz_zip_writer_add_mem(&zip, std::string(ListName).c_str(), text.data(), text.size(),
                                      MZ_DEFAULT_LEVEL) != MZ_FALSE;

    for (const MCMapFile& file : files)
    {
        made = made && mz_zip_writer_add_mem(&zip, file.Path.c_str(), file.Bytes.data(), file.Bytes.size(),
                                             MZ_DEFAULT_LEVEL) != MZ_FALSE;
    }

    made = made && mz_zip_writer_finalize_heap_archive(&zip, &data, &size) != MZ_FALSE;
    // Finalized, the archive's memory is the caller's, freed once copied.
    const std::unique_ptr<void, decltype(&mz_free)> owned(data, &mz_free);
    mz_zip_writer_end(&zip);

    if (!made)
    {
        return std::unexpected("There isn't enough memory to pack it.");
    }

    const auto* const first = static_cast<const uint8_t*>(owned.get());
    std::vector<uint8_t> bytes(first, first + size);

    if (const MCResult<MCPackage> back = FromZip(bytes); !back.has_value())
    {
        return std::unexpected(back.error());
    }

    return bytes;
}

std::string MCMapPackage::TextOf(const MCList& list)
{
    MCOrderedJson files = MCOrderedJson::array();
    uint64_t bytes = 0;

    for (const MCListedFile& file : list.Files)
    {
        files.push_back(
            {{PathMember, file.Path}, {BytesMember, file.Bytes}, {Sha256Member, MCSha256::Hex(file.Sha256)}});
        bytes += file.Bytes;
    }

    const MCFacts& facts = list.Facts;
    MCOrderedJson json = {{FormatMember, Format},   {IdMember, facts.Id},           {VersionMember, facts.Version},
                          {NameMember, facts.Name}, {MadeMember, facts.Made},       {KindMember, WordOf(facts.Kind)},
                          {FileMember, facts.File}, {AuthorsMember, facts.Authors}, {NeedsMember, facts.Needs}};

    if (facts.Kind == MCKind::Campaign)
    {
        json[SummaryMember] = facts.Campaign.Summary;
        json[SlotMember] = SlotWords[facts.Campaign.Expansion ? 1 : 0];
        MCOrderedJson& operations = json[OperationsMember] = MCOrderedJson::array();

        for (const MCCampaignOperation& operation : facts.Campaign.Operations)
        {
            operations.push_back({{NameMember, operation.Name}, {MissionsMember, operation.Missions}});
        }
    }

    json[BytesMember] = bytes;
    json[FilesMember] = std::move(files);
    constexpr int Indent = 1;
    return json.dump(Indent, ' ', false, MCOrderedJson::error_handler_t::replace) + "\n";
}

MCResult<MCList> MCMapPackage::ListOf(std::string_view text, bool old)
{
    const std::expected<MCJsonNode, MCTextMistake> read = MCJsonText::Read(text);

    if (!read.has_value())
    {
        return std::unexpected(
            std::format("Its {} has a mistake in line {}: {}", ListName, read.error().At.Line, read.error().What));
    }

    const MCOrderedJson& json = read->Value;
    const std::optional<uint64_t> format = json.is_object() ? CountIn(json, FormatMember) : std::nullopt;

    if (!format.has_value() || *format == 0)
    {
        return std::unexpected(BadMember(FormatMember));
    }

    if (*format > static_cast<uint64_t>(Format))
    {
        return std::unexpected("It was made for a newer version of the game.");
    }

    MCResult<MCFacts> facts = FactsOf(json, old);

    if (!facts.has_value())
    {
        return std::unexpected(facts.error());
    }

    MCList list{.Facts = std::move(*facts), .Old = old};
    const auto files = json.find(FilesMember);

    if (files == json.end() || !files->is_array() || files->empty())
    {
        return std::unexpected(BadMember(FilesMember));
    }

    if (files->size() > MostFilesOf(list.Facts.Kind))
    {
        return std::unexpected(std::string(list.Facts.Kind == MCKind::Campaign ? TooLargeCampaign : TooLarge));
    }

    uint64_t bytes = 0;

    for (const MCOrderedJson& file : *files)
    {
        const std::optional<uint64_t> size = file.is_object() ? CountIn(file, BytesMember) : std::nullopt;
        const std::optional<MCSha256::MCDigest> digest =
            file.is_object() ? MCSha256::FromHex(TextIn(file, Sha256Member)) : std::nullopt;

        if (!size.has_value() || !digest.has_value())
        {
            return std::unexpected(BadMember(FilesMember));
        }

        list.Files.push_back({.Path = TextIn(file, PathMember), .Bytes = *size, .Sha256 = *digest});
        bytes += *size;
    }

    if (std::optional<std::string> mistake = ListMistake(list); mistake.has_value())
    {
        return std::unexpected(std::move(*mistake));
    }

    return CountIn(json, BytesMember) == bytes ? MCResult<MCList>(std::move(list))
                                               : std::unexpected(BadMember(BytesMember));
}

bool MCMapPackage::IsIdOf(std::string_view text, MCKind kind)
{
    return kind == MCKind::Campaign ? IsCampaignId(text) : IsId(text);
}

std::string MCMapPackage::NewId(std::string_view file, MCKind kind)
{
    const bool isCampaign = kind == MCKind::Campaign;

    // A campaign's id starts with a letter or a digit, as its file's name needn't.
    if (isCampaign)
    {
        file.remove_prefix((std::min)(file.find_first_not_of("_-"), file.size()));
        file = file.empty() ? CampaignWord : file;
    }

    const size_t most = (isCampaign ? LongestCampaignId : LongestId) - IdDigits - 1;
    std::string id = std::format("{}-{:0{}x}", Lowered(file.substr(0, most)), std::random_device{}(), IdDigits);
    std::ranges::replace(id, '_', '-');
    return id;
}

bool MCMapPackage::IsFileName(std::string_view text)
{
    return text.size() <= LongestFile &&
           IsWhole(text, [](char c) { return IsDigit(c) || (c >= 'a' && c <= 'z') || c == '_' || c == '-'; });
}

bool MCMapPackage::IsVersion(std::string_view text)
{
    return NumbersOf(text).has_value();
}

bool MCMapPackage::IsEarlier(std::string_view a, std::string_view b)
{
    return NumbersOf(a).value_or(std::vector<uint32_t>()) < NumbersOf(b).value_or(std::vector<uint32_t>());
}

std::string MCMapPackage::NextVersion(std::string_view version)
{
    std::vector<uint32_t> numbers = NumbersOf(version).value_or(std::vector<uint32_t>{0});
    numbers.back()++;
    std::string next;

    for (const uint32_t number : numbers)
    {
        next += std::format("{}{}", next.empty() ? "" : ".", number);
    }

    return next;
}

bool MCMapPackage::IsName(std::string_view text)
{
    constexpr unsigned char Delete = 0x7f;
    const auto isControl = [](char c)
    { return static_cast<unsigned char>(c) < ' ' || static_cast<unsigned char>(c) == Delete; };

    if (text.size() > LongestName || text.find_first_not_of(' ') == std::string_view::npos ||
        std::ranges::any_of(text, isControl))
    {
        return false;
    }

    try
    {
        // Its writer throws on what isn't UTF-8.
        static_cast<void>(MCOrderedJson(text).dump());
        return true;
    }
    catch (const MCOrderedJson::type_error&)
    {
        return false;
    }
}

std::string MCMapPackage::AuthorsOf(const MCFacts& facts)
{
    return NamesOf(facts.Authors);
}

std::string MCMapPackage::NamesOf(std::span<const std::string> names)
{
    std::string all;

    for (size_t i = 0; i < names.size(); i++)
    {
        const bool isLast = i + 1 == names.size();
        all += std::format("{}{}", i == 0 ? "" : isLast ? " and " : ", ", names[i]);
    }

    return all;
}

bool MCMapPackage::WriteBytes(const std::filesystem::path& path, std::span<const uint8_t> bytes)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    return !file.fail();
}
