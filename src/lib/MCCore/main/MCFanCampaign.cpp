#include "stdafx.h"
#include "main/MCFanCampaign.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCReleaseData.h"
#include "logistics/MCLogPort.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMods.h"
#include "logistics/MCOperationVideo.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSoloMissions.h"
#include "main/MCGameContext.h"
#include "main/MCSystemConfig.h"
#include "main/MCTelemetry.h"
#include "main/MCUpdater.h"
#include "platform/MCFileSystem.h"
#include "platform/MCServices.h"
#include "platform/MCUtf8Path.h"
#include "sound/MCMusicAhead.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlArt.h"

#include <nlohmann/json.hpp>

// xxHash (lib/xxHash-0.8.4, header-only), as the other users of it include it.
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    /// <summary>The longest id a package may have (it names folders).</summary>
    constexpr size_t MostIdCharacters = 32;

    /// <summary>
    /// The largest <c>campaign.json</c> read: a package's lists its campaigns, their authors and its files (Xenocide &amp;
    /// Bengal Lancers' 2,000 of them in 360 KB), so a larger file isn't one.
    /// </summary>
    constexpr std::uintmax_t MostManifestBytes = 4 << 20;

    /// <summary>
    /// A save's record of its campaign (MCFanCampaign::WriteSaveRecord): its block, and that block's package, version,
    /// mission and the packages it sits on (Base0 and Base0Version, as many as Bases says).
    /// </summary>
    constexpr std::string_view RecordBlock = "FanCampaign";
    constexpr std::string_view RecordPackage = "Package";
    constexpr std::string_view RecordVersion = "Version";
    constexpr std::string_view RecordMission = "Mission";
    constexpr std::string_view RecordBases = "Bases";

    /// <summary>The most bytes of a version a save's record keeps ("4.2", "Reloaded").</summary>
    constexpr size_t MostVersionBytes = 63;

    /// <summary>How a list of authors is joined: "magicX, Salgoth and WolfCross".</summary>
    constexpr std::string_view ListComma = ", ";
    constexpr std::string_view ListAnd = " and ";

    /// <summary>The change of screen's piece the change of data is (the frame log's part).</summary>
    constexpr std::string_view ChangePart = "campaign.data";

    /// <summary>
    /// The picture the release ships for a campaign whose package isn't got (MCFanCampaign::PicturePath): its id and
    /// slot.
    /// </summary>
    constexpr std::string_view PictureFormat = "data\\campaigns\\{}.{}.tga";

    /// <summary>
    /// <c>campaign.json</c>'s members the game reads: the package's id, name, version, size and campaigns; a campaign's
    /// slot, name, authors, credit and missions.
    /// </summary>
    constexpr std::string_view IdMember = "id";
    constexpr std::string_view NameMember = "name";
    constexpr std::string_view VersionMember = "version";
    constexpr std::string_view BytesMember = "bytes";
    constexpr std::string_view CampaignsMember = "campaigns";
    constexpr std::string_view SlotMember = "slot";
    constexpr std::string_view AuthorsMember = "authors";
    constexpr std::string_view CreditMember = "credit";
    constexpr std::string_view MissionsMember = "missions";

    /// <summary>
    /// <c>campaign.json</c>'s members the game reads past the import's own: a campaign's short name, page credit and
    /// summary, a record's title.
    /// </summary>
    constexpr std::string_view ShortMember = "short";
    constexpr std::string_view SummaryMember = "summary";
    constexpr std::string_view CreditPageMember = "credit_page";
    constexpr std::string_view TitleMember = "title";

    /// <summary>
    /// <c>campaign.json</c>'s list of the packages a package sits on, bottom first (SPEC-campaigns.md's "Over other
    /// packages").
    /// </summary>
    constexpr std::string_view OverMember = "over";

    /// <summary><c>campaign.json</c>'s list of the package's files, and a file's path and SHA-256 in it.</summary>
    constexpr std::string_view FilesMember = "files";
    constexpr std::string_view PathMember = "path";
    constexpr std::string_view Sha256Member = "sha256";

    /// <summary>
    /// A package's folders whose files only show or sound (in lower case, with '/'): left out of what its files that play
    /// are (MCPackage::PlayedFiles).
    /// </summary>
    constexpr std::array<std::string_view, 5> ShownFolders = {"hd/", "hold-lists/", "data/art/", "data/movies/",
                                                              "data/sound/"};
    /// <summary>The files beside its folders that play: its archives.</summary>
    constexpr std::string_view ArchiveExtension = ".fst";

    /// <summary>The archives' pattern (the game's FastFiles, MCSystemConfig's OpenGameFastFiles).</summary>
    constexpr std::string_view ArchivePattern = "*.fst";

    /// <summary>
    /// The archives' files a reader keeps open between reads: none. The saves' look makes a reader for every package at
    /// once (0.9's seven hold 749 archives), so each reads its archive's file only while it reads.
    /// </summary>
    constexpr size_t ReaderOpenFiles = 0;

    /// <summary>Whether <paramref name="c"/> may be in an id: an ASCII lower-case letter, digit or '-'.</summary>
    bool IsIdCharacter(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    }

    /// <summary>The package in play (MCFanCampaign::Play's), and the one whose campaign the game holds.</summary>
    struct MCState
    {
        std::optional<MCFanCampaign::MCPlayed> InPlay;
        MCFanCampaign::MCData Data;
        MCFanCampaign::MCData Held;
        /// <summary>The files the player's maps add to the game's, while the mods' lie with them.</summary>
        MCAddedFiles MapsFiles;
        /// <summary>A change to data with mods is under way, noted for the next start (MCMods::LoadBegins).</summary>
        bool Loading = false;
    };

    MCState& State()
    {
        static MCState state;
        return state;
    }

    /// <summary>
    /// The mods <paramref name="mods"/> laid over the game's own data, or those before taken off it. A map's own file goes
    /// before a mod's of its name: the map was made with it.
    /// </summary>
    void LayMods(const std::shared_ptr<const MCModSet>& mods)
    {
        MCState& state = State();

        if (state.Data.Mods == nullptr && mods == nullptr)
        {
            return;
        }

        if (state.Data.Mods == nullptr)
        {
            state.MapsFiles = MCFileSystem::AddedFiles();
        }

        MCAddedFiles files = state.MapsFiles;

        if (mods != nullptr)
        {
            files.insert(mods->Files.begin(), mods->Files.end());
            MCMods::LoadBegins(*mods);
            state.Loading = true;
        }

        MCFileSystem::SetAddedFiles(files);
        state.Data.Mods = mods;
        // Before any of it is read: a load the mods crash says them.
        MCTelemetry::ModsPlayed(mods != nullptr ? std::span<const std::string>(mods->Fingerprints)
                                                : std::span<const std::string>());
    }

    /// <summary>What the updater is doing to a package's files, as the end of a sentence naming it.</summary>
    constexpr std::string_view Downloading = "is downloading";
    constexpr std::string_view BeingRemoved = "is being removed";

    /// <summary>The updater changing a package's files: its name as the menus give it, and what it does to them.</summary>
    struct MCUpdaterChange
    {
        std::string Title;
        std::string_view Doing;
    };

    /// <summary>
    /// What the updater is doing to package <paramref name="id"/>'s files (step 2's MCUpdater: a GET or REMOVE under
    /// way, or a REMOVE chosen and waiting); none while it leaves them be. Its campaign isn't started meanwhile.
    /// </summary>
    std::optional<MCUpdaterChange> UpdaterChange(std::string_view id)
    {
        const std::vector<MCUpdater::MCCampaignPackage>& packages = MCUpdater::CampaignPackages();
        const auto row = std::ranges::find(packages, id, &MCUpdater::MCCampaignPackage::Id);

        if (row == packages.end() || (row->Stage != MCUpdater::MCStage::Downloading && row->Chosen))
        {
            return std::nullopt;
        }

        return MCUpdaterChange{.Title = MCFanCampaign::TitleOf(row->Name, row->Version),
                               .Doing = row->Chosen ? Downloading : BeingRemoved};
    }

    /// <summary>Package <paramref name="id"/>'s name as the menus give it: the updater's for it, else its id.</summary>
    std::string PlayersTitle(std::string_view id)
    {
        const std::vector<MCUpdater::MCCampaignPackage>& packages = MCUpdater::CampaignPackages();
        const auto row = std::ranges::find(packages, id, &MCUpdater::MCCampaignPackage::Id);
        return row != packages.end() ? MCFanCampaign::TitleOf(row->Name, row->Version) : std::string(id);
    }

    /// <summary>A string member <paramref name="name"/> of <paramref name="object"/>; none when it isn't one.</summary>
    std::optional<std::string> StringIn(const nlohmann::json& object, std::string_view name)
    {
        const auto found = object.find(name);
        return found != object.end() && found->is_string() ? std::optional(found->get<std::string>()) : std::nullopt;
    }

    /// <summary>A whole number member <paramref name="name"/> of <paramref name="object"/>, 0 or more; none when it isn't one.</summary>
    std::optional<uint64_t> CountIn(const nlohmann::json& object, std::string_view name)
    {
        const auto found = object.find(name);
        return found != object.end() && found->is_number_unsigned() ? std::optional(found->get<uint64_t>())
                                                                    : std::nullopt;
    }

    /// <summary>A campaign of a package's <c>campaign.json</c>; none when it isn't one (no slot or name).</summary>
    std::optional<MCFanCampaign::MCCampaign> CampaignIn(const nlohmann::json& entry)
    {
        if (!entry.is_object())
        {
            return std::nullopt;
        }

        const std::optional<std::string> slot = StringIn(entry, SlotMember);
        const std::optional<std::string> name = StringIn(entry, NameMember);

        if (!slot.has_value() || (*slot != MCFanCampaign::OriginalSlot && *slot != MCFanCampaign::ExpansionSlot) ||
            !name.has_value() || name->empty())
        {
            return std::nullopt;
        }

        std::vector<std::string> authors;

        if (const auto listed = entry.find(AuthorsMember); listed != entry.end() && listed->is_array())
        {
            for (const nlohmann::json& author : *listed)
            {
                if (author.is_string())
                {
                    authors.push_back(author.get<std::string>());
                }
            }
        }

        MCFanCampaign::MCCampaign campaign{.Expansion = *slot == MCFanCampaign::ExpansionSlot,
                                           .Name = *name,
                                           .Credit =
                                               StringIn(entry, CreditMember).value_or(MCFanCampaign::CreditOf(authors)),
                                           .Short = StringIn(entry, ShortMember).value_or(*name),
                                           .Missions = static_cast<size_t>(CountIn(entry, MissionsMember).value_or(0)),
                                           .Summary = StringIn(entry, SummaryMember).value_or(std::string())};
        campaign.PageCredit = StringIn(entry, CreditPageMember).value_or(campaign.Credit);
        return campaign;
    }

    /// <summary>
    /// Whether a package's file <paramref name="path"/> (in lower case, with '/') plays: an archive, or a file in a folder
    /// but those that only show or sound (ShownFolders).
    /// </summary>
    bool Plays(std::string_view path)
    {
        return path.contains('/') ? std::ranges::none_of(ShownFolders, [path](std::string_view folder)
                                                         { return path.starts_with(folder); })
                                  : path.ends_with(ArchiveExtension);
    }

    /// <summary>
    /// What the files of a package that play are, by its <c>campaign.json</c>'s list <paramref name="files"/>
    /// (MCPackage::PlayedFiles); none when it lists none.
    /// </summary>
    std::optional<uint64_t> PlayedFilesOf(const nlohmann::json& files)
    {
        if (!files.is_array())
        {
            return std::nullopt;
        }

        std::vector<std::string> lines;

        for (const nlohmann::json& file : files)
        {
            const std::optional<std::string> path = file.is_object() ? StringIn(file, PathMember) : std::nullopt;
            const std::optional<std::string> hash = file.is_object() ? StringIn(file, Sha256Member) : std::nullopt;

            if (!path.has_value() || !hash.has_value())
            {
                return std::nullopt;
            }

            std::string name = *path;
            std::ranges::transform(
                name, name.begin(),
                [](char c) { return c == '\\'              ? '/'
                                    : c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a')
                                                           : c; });

            if (Plays(name))
            {
                lines.push_back(std::format("{} {}\n", name, *hash));
            }
        }

        if (lines.empty())
        {
            return std::nullopt;
        }

        std::ranges::sort(lines);
        std::string text;

        for (const std::string& line : lines)
        {
            text += line;
        }

        return XXH3_64bits(text.data(), text.size());
    }

    /// <summary>
    /// The package <paramref name="id"/> in folder <paramref name="folder"/> as its <c>campaign.json</c> describes it,
    /// once it's checked to name it; else why not.
    /// </summary>
    std::expected<MCFanCampaign::MCPackage, std::string> ReadManifest(const std::filesystem::path& folder,
                                                                      std::string_view id)
    {
        const std::filesystem::path path = folder / MCFileSystem::FromUtf8(MCFanCampaign::Manifest);
        std::error_code error;
        const std::uintmax_t bytes = std::filesystem::file_size(path, error);

        if (error)
        {
            return std::unexpected(std::format("its {} can't be read ({})", MCFanCampaign::Manifest, error.message()));
        }

        if (bytes > MostManifestBytes)
        {
            return std::unexpected(
                std::format("its {} is {} bytes, more than a package's", MCFanCampaign::Manifest, bytes));
        }

        std::ifstream file(path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        if (file.bad())
        {
            return std::unexpected(std::format("its {} can't be read", MCFanCampaign::Manifest));
        }

        const nlohmann::json manifest = nlohmann::json::parse(text, nullptr, false);

        if (manifest.is_discarded() || !manifest.is_object())
        {
            return std::unexpected(std::format("its {} isn't a JSON object", MCFanCampaign::Manifest));
        }

        if (StringIn(manifest, IdMember) != id)
        {
            return std::unexpected(std::format("its {} doesn't name it", MCFanCampaign::Manifest));
        }

        const std::string name = StringIn(manifest, NameMember).value_or(std::string(id));
        MCFanCampaign::MCPackage package{.Id = std::string(id),
                                         .Name = name.empty() ? std::string(id) : name,
                                         .Folder = folder,
                                         .Bytes = CountIn(manifest, BytesMember).value_or(0)};
        // A package's record in the user folder (WriteRecord's) gives its title as the package's gave it.
        package.Stamp.Version = StringIn(manifest, VersionMember);
        package.Title =
            StringIn(manifest, TitleMember).value_or(MCFanCampaign::TitleOf(package.Name, package.Stamp.Version));

        if (const auto campaigns = manifest.find(CampaignsMember); campaigns != manifest.end() && campaigns->is_array())
        {
            for (const nlohmann::json& entry : *campaigns)
            {
                std::optional<MCFanCampaign::MCCampaign> campaign = CampaignIn(entry);

                // One a slot: a second for a slot taken is left out.
                if (campaign.has_value() &&
                    std::ranges::none_of(package.Campaigns, [&](const MCFanCampaign::MCCampaign& listed)
                                         { return listed.Expansion == campaign->Expansion; }))
                {
                    package.Campaigns.push_back(std::move(*campaign));
                }
            }
        }

        std::ranges::stable_sort(package.Campaigns, {}, &MCFanCampaign::MCCampaign::Expansion);

        if (const auto files = manifest.find(FilesMember); files != manifest.end())
        {
            package.PlayedFiles = PlayedFilesOf(*files);
        }

        // The packages it sits on: a list of ids, or none (over the game's data).
        if (const auto over = manifest.find(OverMember); over != manifest.end())
        {
            if (!over->is_array() ||
                !std::ranges::all_of(*over, [](const nlohmann::json& base)
                                     { return base.is_string() && MCFanCampaign::IsId(base.get<std::string>()); }))
            {
                return std::unexpected(
                    std::format("its {}'s \"{}\" isn't a list of package ids", MCFanCampaign::Manifest, OverMember));
            }

            for (const nlohmann::json& base : *over)
            {
                package.Over.push_back(base.get<std::string>());
            }
        }

        return package;
    }

    /// <summary>
    /// The package <paramref name="id"/> in folder <paramref name="folder"/> as ReadManifest reads it, naming a campaign
    /// (one naming none isn't listed); else why not.
    /// </summary>
    std::expected<MCFanCampaign::MCPackage, std::string> ReadPackage(const std::filesystem::path& folder,
                                                                     std::string_view id)
    {
        std::expected<MCFanCampaign::MCPackage, std::string> package = ReadManifest(folder, id);

        if (package.has_value() && package->Campaigns.empty())
        {
            return std::unexpected(std::format("its {} names no campaign", MCFanCampaign::Manifest));
        }

        return package;
    }

    /// <summary>
    /// A package a package sits on, as the checks of its <c>"over"</c> (OverRefused) find it by id: its own
    /// <c>"over"</c>, else why the game folder hasn't it as a package.
    /// </summary>
    using MCBaseLookup = std::function<std::expected<std::vector<std::string>, std::string>(const std::string& id)>;

    /// <summary>
    /// Why <paramref name="package"/> can't sit on the packages its <c>campaign.json</c>'s <c>"over"</c> names; none
    /// when it can: each a package the game folder has (<paramref name="baseOf"/>), not it, named once, and over the
    /// game's data itself (one level only: SPEC-campaigns.md's "Over other packages"). The why names the base.
    /// </summary>
    std::optional<std::string> OverRefused(const MCFanCampaign::MCPackage& package, const MCBaseLookup& baseOf)
    {
        for (const std::string& base : package.Over)
        {
            if (base == package.Id)
            {
                return std::format("its {}'s \"{}\" names it", MCFanCampaign::Manifest, OverMember);
            }

            if (std::ranges::count(package.Over, base) > 1)
            {
                return std::format("its {}'s \"{}\" names {} twice", MCFanCampaign::Manifest, OverMember, base);
            }

            const std::expected<std::vector<std::string>, std::string> over = baseOf(base);

            if (!over)
            {
                return std::format("{}, which it sits on, isn't a package of the game folder's: {}", base,
                                   over.error());
            }

            if (!over->empty())
            {
                return std::format("{}, which it sits on, sits on other packages itself (one level only)", base);
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// The folders of the packages <paramref name="package"/> sits on, beside its own, top first: the order the game's
    /// files are looked for in them (MCFileSystem::SetCampaignRoots).
    /// </summary>
    std::vector<std::filesystem::path> BaseFoldersOf(const MCFanCampaign::MCPackage& package)
    {
        std::vector<std::filesystem::path> folders;

        for (const std::string& base : package.Over | std::views::reverse)
        {
            folders.push_back(package.Folder.parent_path() / MCFileSystem::FromUtf8(base));
        }

        return folders;
    }

    /// <summary>A <c>campaign.json</c> as read, with its file's size and time when it was (Installed's).</summary>
    struct MCKeptManifest
    {
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Written;
        std::expected<MCFanCampaign::MCPackage, std::string> Package;
    };

    std::map<std::filesystem::path, MCKeptManifest>& KeptManifests()
    {
        static std::map<std::filesystem::path, MCKeptManifest> kept;
        return kept;
    }

    /// <summary>The records of packages played, in the user folder, as read (Known's).</summary>
    std::map<std::filesystem::path, MCKeptManifest>& KeptRecords()
    {
        static std::map<std::filesystem::path, MCKeptManifest> kept;
        return kept;
    }

    /// <summary>The campaigns the player added (MCFanCampaign::SetAdded).</summary>
    std::map<std::string, std::filesystem::path, std::less<>>& Added()
    {
        static std::map<std::string, std::filesystem::path, std::less<>> added;
        return added;
    }

    /// <summary>
    /// The package <paramref name="id"/> in <paramref name="folder"/>, holding a <c>campaign.json</c> naming it and a
    /// campaign, read once and again once it changes (its size or time): <paramref name="kept"/> has those read before,
    /// and <paramref name="seen"/> takes this one. None when it can't be, the log saying why the first time.
    /// </summary>
    std::optional<MCFanCampaign::MCPackage> PackageAt(const std::filesystem::path& folder, const std::string& id,
                                                      std::map<std::filesystem::path, MCKeptManifest>& kept,
                                                      std::map<std::filesystem::path, MCKeptManifest>& seen)
    {
        const std::filesystem::path manifest = folder / MCFileSystem::FromUtf8(MCFanCampaign::Manifest);
        std::error_code error;
        MCKeptManifest read;
        read.Size = std::filesystem::file_size(manifest, error);
        read.Written = error ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(manifest, error);

        if (const auto was = kept.find(manifest);
            was != kept.end() && was->second.Size == read.Size && was->second.Written == read.Written)
        {
            read.Package = std::move(was->second.Package);
        }
        else
        {
            read.Package = ReadPackage(folder, id);

            if (!read.Package)
            {
                SDL_Log("Campaign: the package in %s is left out: %s", MCFileSystem::ToUtf8(folder).c_str(),
                        read.Package.error().c_str());
            }
        }

        if (read.Package.has_value())
        {
            read.Package->Stamp.Size = read.Size;
            read.Package->Stamp.Written = read.Written;
        }

        const auto& package = seen.insert_or_assign(manifest, std::move(read)).first->second.Package;
        return package.has_value() ? std::optional(*package) : std::nullopt;
    }

    /// <summary>
    /// The packages in <paramref name="folder"/> (a game folder's <c>Campaigns</c>, or a user folder's records), each a
    /// folder by its id (<see cref="PackageAt"/>), <paramref name="kept"/> keeping them.
    /// </summary>
    std::vector<MCFanCampaign::MCPackage> PackagesIn(const std::filesystem::path& folder,
                                                     std::map<std::filesystem::path, MCKeptManifest>& kept)
    {
        std::vector<MCFanCampaign::MCPackage> packages;
        std::map<std::filesystem::path, MCKeptManifest> seen;
        std::error_code error;

        for (std::filesystem::directory_iterator entries(folder, error), end; !error && entries != end;
             entries.increment(error))
        {
            const std::string id = MCFileSystem::ToUtf8(entries->path().filename());
            std::error_code entryError;

            if (!MCFanCampaign::IsId(id) || !entries->is_directory(entryError))
            {
                continue;
            }

            if (std::optional<MCFanCampaign::MCPackage> package = PackageAt(entries->path(), id, kept, seen);
                package.has_value())
            {
                packages.push_back(std::move(*package));
            }
        }

        kept = std::move(seen);
        std::ranges::sort(packages, {}, &MCFanCampaign::MCPackage::Id);
        return packages;
    }

    /// <summary>The campaigns the player added, by name (<see cref="PackageAt"/>).</summary>
    std::vector<MCFanCampaign::MCPackage> AddedPackages()
    {
        static std::map<std::filesystem::path, MCKeptManifest> kept;
        std::map<std::filesystem::path, MCKeptManifest> seen;
        std::vector<MCFanCampaign::MCPackage> packages;

        for (const auto& [id, folder] : Added())
        {
            if (std::optional<MCFanCampaign::MCPackage> package = PackageAt(folder, id, kept, seen);
                package.has_value())
            {
                packages.push_back(std::move(*package));
            }
        }

        kept = std::move(seen);
        std::ranges::stable_sort(packages, {}, &MCFanCampaign::MCPackage::Name);
        return packages;
    }

    /// <summary>The folder package <paramref name="id"/> is in: the game folder's by its id, else where it was added.</summary>
    std::filesystem::path PackageFolder(const std::filesystem::path& gameFolder, std::string_view id)
    {
        std::filesystem::path folder =
            gameFolder / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(id);
        const auto added = Added().find(id);
        std::error_code error;
        return added != Added().end() && !std::filesystem::is_directory(folder, error) ? added->second : folder;
    }

    /// <summary>The why each package of a game folder that can't play was left out (Playable's), by its folder.</summary>
    std::map<std::filesystem::path, std::string>& LoggedRefusals()
    {
        static std::map<std::filesystem::path, std::string> logged;
        return logged;
    }

    /// <summary>
    /// The packages of <paramref name="listed"/> (a game folder's, PackagesIn's) that can play: each with every package
    /// it sits on among them (OverRefused). One that can't is left out, the log saying why each time the why changes.
    /// </summary>
    std::vector<MCFanCampaign::MCPackage> Playable(std::vector<MCFanCampaign::MCPackage> listed)
    {
        const MCBaseLookup baseOf =
            [&listed](const std::string& id) -> std::expected<std::vector<std::string>, std::string>
        {
            const auto found = std::ranges::find(listed, id, &MCFanCampaign::MCPackage::Id);

            if (found == listed.end())
            {
                return std::unexpected(std::string("the game folder hasn't it"));
            }

            return found->Over;
        };

        std::map<std::filesystem::path, std::string> refused;

        for (const MCFanCampaign::MCPackage& package : listed)
        {
            if (std::optional<std::string> why = OverRefused(package, baseOf); why.has_value())
            {
                refused.emplace(package.Folder, std::move(*why));
            }
        }

        for (const auto& [folder, why] : refused)
        {
            if (const auto logged = LoggedRefusals().find(folder);
                logged == LoggedRefusals().end() || logged->second != why)
            {
                SDL_Log("Campaign: the package in %s is left out: %s", MCFileSystem::ToUtf8(folder).c_str(),
                        why.c_str());
            }
        }

        LoggedRefusals() = std::move(refused);
        std::erase_if(listed, [](const MCFanCampaign::MCPackage& package)
                      { return LoggedRefusals().contains(package.Folder); });
        return listed;
    }

    /// <summary>A file's bytes; none, the log told, when it can't be read whole.</summary>
    std::optional<std::vector<uint8_t>> ReadWhole(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        if (!file.is_open() || file.bad())
        {
            SDL_Log("Campaign: %s can't be read", MCFileSystem::ToUtf8(path).c_str());
            return std::nullopt;
        }

        return bytes;
    }

    /// <summary>
    /// What's kept of package <paramref name="played"/> in its writes folder as it's played (its record, a
    /// <c>campaign.json</c> of its id, names and campaigns), so its saves are named once the game folder no longer has it
    /// (MCFanCampaign::Known). Written only when it differs; the log told when it can't be. With the game folder as the
    /// user folder (--user) the package's own campaign.json is there, which stays as it is: a record in its place lists
    /// none of its files, and co-op and the updater couldn't tell its version.
    /// </summary>
    void WriteRecord(const MCFanCampaign::MCPlayed& played)
    {
        if (std::error_code same; std::filesystem::equivalent(played.Writes, played.Package, same))
        {
            return;
        }

        const std::expected<MCFanCampaign::MCPackage, std::string> package = ReadManifest(played.Package, played.Id);

        if (!package)
        {
            SDL_Log("Campaign: %s's record isn't kept: %s", played.Id.c_str(), package.error().c_str());
            return;
        }

        nlohmann::json campaigns = nlohmann::json::array();

        for (const MCFanCampaign::MCCampaign& campaign : package->Campaigns)
        {
            campaigns.push_back(
                {{std::string(SlotMember),
                  std::string(campaign.Expansion ? MCFanCampaign::ExpansionSlot : MCFanCampaign::OriginalSlot)},
                 {std::string(NameMember), campaign.Name},
                 {std::string(ShortMember), campaign.Short},
                 {std::string(CreditMember), campaign.Credit},
                 {std::string(CreditPageMember), campaign.PageCredit},
                 {std::string(MissionsMember), campaign.Missions}});
        }

        const std::string text = nlohmann::json{
            {std::string(IdMember), package->Id},
            {std::string(NameMember), package->Name},
            {std::string(TitleMember), package->Title},
            {std::string(CampaignsMember),
             std::move(campaigns)}}.dump(1);
        const std::filesystem::path path = played.Writes / MCFileSystem::FromUtf8(MCFanCampaign::Manifest);
        std::error_code error;

        if (std::filesystem::exists(path, error))
        {
            if (const std::optional<std::vector<uint8_t>> was = ReadWhole(path);
                was.has_value() &&
                std::ranges::equal(*was, text, {}, {}, [](char c) { return static_cast<uint8_t>(c); }))
            {
                return;
            }
        }

        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << text;
        file.close();

        if (!file)
        {
            SDL_Log("Campaign: %s's record %s can't be written: its saves are named while it's installed",
                    played.Id.c_str(), MCFileSystem::ToUtf8(path).c_str());
        }
    }
}

bool MCFanCampaign::IsAdded(std::string_view id)
{
    const auto added = Added().find(id);
    return added != Added().end() && PackageFolder(MCFileSystem::GameRoot(), id) == added->second;
}

bool MCFanCampaign::IsId(std::string_view id)
{
    return !id.empty() && id.size() <= MostIdCharacters && id.front() != '-' && std::ranges::all_of(id, IsIdCharacter);
}

std::optional<std::string> MCFanCampaign::PicturePath(std::string_view id, std::string_view slot)
{
    if (!IsId(id) || (slot != OriginalSlot && slot != ExpansionSlot))
    {
        return std::nullopt;
    }

    return std::format(PictureFormat, id, slot);
}

auto MCFanCampaign::Find(const std::filesystem::path& gameFolder, const std::filesystem::path& userFolder,
                         std::string_view id) -> std::expected<MCPlayed, std::string>
{
    if (!IsId(id))
    {
        return std::unexpected(std::format("\"{}\" can't name a campaign", id));
    }

    const std::filesystem::path package = PackageFolder(gameFolder, id);
    std::error_code error;

    if (!std::filesystem::is_directory(package, error))
    {
        return std::unexpected(
            std::format("the game folder has no campaign {} ({})", id, MCFileSystem::ToUtf8(package)));
    }

    const auto manifest = ReadManifest(package, id);

    if (!manifest)
    {
        return std::unexpected(
            std::format("the campaign {} in {}: {}", id, MCFileSystem::ToUtf8(package), manifest.error()));
    }

    // The packages it sits on, each read as it is now (a start's, a change's: a few small files).
    std::map<std::string, std::optional<std::string>> versions;
    const MCBaseLookup baseOf =
        [&package, &versions](const std::string& base) -> std::expected<std::vector<std::string>, std::string>
    {
        std::expected<MCPackage, std::string> read =
            ReadPackage(package.parent_path() / MCFileSystem::FromUtf8(base), base);

        if (!read)
        {
            return std::unexpected(std::move(read.error()));
        }

        versions[base] = std::move(read->Stamp.Version);
        return std::move(read->Over);
    };

    if (const std::optional<std::string> refused = OverRefused(*manifest, baseOf); refused.has_value())
    {
        return std::unexpected(std::format("the campaign {} in {}: {}", id, MCFileSystem::ToUtf8(package), *refused));
    }

    std::vector<std::optional<std::string>> baseVersions;
    std::ranges::transform(manifest->Over, std::back_inserter(baseVersions),
                           [&versions](const std::string& base) { return versions[base]; });
    return MCPlayed{.Id = std::string(id),
                    .Name = manifest->Name,
                    .Title = manifest->Title,
                    .Package = package,
                    .Writes = userFolder / MCFileSystem::FromUtf8(Folder) / MCFileSystem::FromUtf8(id),
                    .Over = manifest->Over,
                    .Bases = BaseFoldersOf(*manifest),
                    .Version = manifest->Stamp.Version,
                    .BaseVersions = std::move(baseVersions)};
}

auto MCFanCampaign::Choose(const std::filesystem::path& gameFolder, const std::filesystem::path& userFolder,
                           std::string_view id) -> std::optional<MCPlayed>
{
    auto found = Find(gameFolder, userFolder, id);

    if (!found)
    {
        SDL_Log("Campaign: %s; the game's own campaigns play", found.error().c_str());
        return std::nullopt;
    }

    return std::move(*found);
}

void MCFanCampaign::Play(std::optional<MCPlayed> played)
{
    std::error_code error;

    // Its saves' folder made now: a campaign whose saves can't be kept plays as the game's own, and says why.
    if (played.has_value() && (std::filesystem::create_directories(played->Writes, error), error))
    {
        SDL_Log("Campaign: %s (%s) can't keep its saves, as %s can't be made (%s); the game's own campaigns play",
                played->Name.c_str(), played->Id.c_str(), MCFileSystem::ToUtf8(played->Writes).c_str(),
                error.message().c_str());
        played.reset();
    }

    State().InPlay = played;
    State().Data.Package = InPlayId();
    LayMods(nullptr);

    if (!played.has_value())
    {
        MCFileSystem::SetCampaignRoots({}, {});
        return;
    }

    WriteRecord(*played);
    MCFileSystem::SetCampaignRoots(played->Package, played->Writes, played->Bases);
    std::string over;

    for (const std::string& base : played->Over | std::views::reverse)
    {
        over += std::format(", then {}", base);
    }

    SDL_Log("Campaign: %s (%s), from %s%s; its saves in %s", played->Name.c_str(), played->Id.c_str(),
            MCFileSystem::ToUtf8(played->Package).c_str(), over.c_str(), MCFileSystem::ToUtf8(played->Writes).c_str());
}

auto MCFanCampaign::InPlay() -> const std::optional<MCPlayed>&
{
    return State().InPlay;
}

std::optional<std::string> MCFanCampaign::InPlayId()
{
    const std::optional<MCPlayed>& played = State().InPlay;
    return played.has_value() ? std::optional(played->Id) : std::nullopt;
}

bool MCFanCampaign::MCData::operator==(const MCData& other) const
{
    // The files too: a save's own mods, one of them gone from Mods, make fewer.
    return Package == other.Package &&
           (Mods == other.Mods || (Mods != nullptr && other.Mods != nullptr && Mods->Print == other.Mods->Print &&
                                   Mods->Files == other.Mods->Files));
}

auto MCFanCampaign::InPlayData() -> const MCData&
{
    return State().Data;
}

bool MCFanCampaign::Change(const MCData& data, MCOptionalRef<std::string> why)
{
    if (InPlayData() == data)
    {
        return true;
    }

    const std::optional<std::string>& id = data.Package;
    // Its own for as long as this runs: the data in play may be the only one that holds them.
    const std::shared_ptr<const MCModSet> mods = id.has_value() ? nullptr : data.Mods;

    // Port-only (the Astra review's a3-2): a refusal's sentence for the player, when asked for.
    const auto say = [&why](std::string sentence)
    {
        if (why.has_value())
        {
            why->get() = std::move(sentence);
        }
    };

    std::optional<MCPlayed> played;

    if (id.has_value())
    {
        if (const std::optional<MCUpdaterChange> change = UpdaterChange(*id); change.has_value())
        {
            SDL_Log("Campaign: the data stays as it is: the updater is changing %s's files", id->c_str());
            say(std::format("{} {}.", change->Title, change->Doing));
            return false;
        }

        auto found = Find(MCFileSystem::GameRoot(), MCFileSystem::UserRoot(), *id);

        if (!found)
        {
            SDL_Log("Campaign: the data stays as it is: %s", found.error().c_str());
            say(std::format("{} can't be read.", PlayersTitle(*id)));
            return false;
        }

        // Its bases' files are read as its own are: none the updater is changing.
        for (const std::string& base : found->Over)
        {
            if (const std::optional<MCUpdaterChange> change = UpdaterChange(base); change.has_value())
            {
                SDL_Log("Campaign: the data stays as it is: the updater is changing %s's files, which %s sits on",
                        base.c_str(), id->c_str());
                say(std::format("{} needs {}, which {}.", found->Title, change->Title, change->Doing));
                return false;
            }
        }

        played = std::move(*found);
    }

    const std::string title = played.has_value() ? played->Title : std::string();

    const auto start = std::chrono::steady_clock::now();

    // Nothing reads the game's files while they change: the readers off the game's thread stopped or waited for.
    MCRmlArt::SettleReaders();
    MCSaves::Game().Settle();
    // Port-only (the Astra review's a4-5): SOLO MISSIONS' look stopped where it is, not read to its end (up to a second
    // or more of packages left; the main menu starts it ahead): the packages it hadn't read are read at its next look.
    MCSoloMissions::Game().Stop();
    MCFilesAhead::Forget();
    MCMatchMapCatalogue::Game().Finish();
    MCMusicAhead::LetGo();
    MCVideoMenu::Unprepare();
    // Port-only (the Astra review's a8-1): the maps' own HD pictures' reads, which walk the archives, waited for.
    MCHdArt::SettleMapPictures();

    // The archives let go of with what was kept from them, as the game session's end lets go of them.
    MCGameContext& context = MCGameContext::Current();
    context.FastFiles().Clear();
    MCReleaseData::Close();
    context.DescriptionTexts().reset();
    ClearLogArt();

    Play(std::move(played));
    LayMods(mods);
    OpenGameFastFiles();
    // The copy opened again is read again when a match is on (closed, it no longer was, and the rest of the room read
    // the game folder, mods and all): the game's own data's alone, as a fan campaign's isn't the release's.
    MCReleaseData::SetPlaying(!InPlayId().has_value() && context.MultiPlayer() != nullptr);

    // HD art's packs found again for the new data now (the campaign's own HD and its unmade list), as its next frame
    // would: what this change's later pieces read ahead for the briefing is read from the right ones.
    MCHdArt::SetPackFolder(MCHdArt::PackFolder());

    // What's kept across missions read again at its next use, and the menus' game pictures as they're next read ahead.
    MCReleaseData::Changed();
    MCRmlArt::GameDataChanged();

    const bool changed = InPlayId() == id;
    SDL_Log("Campaign: the game's data changed to %s%s%s in %.1f ms",
            InPlay().has_value() ? InPlay()->Name.c_str() : "the game's own", mods != nullptr ? " with " : "",
            mods != nullptr ? MCMods::NamesText(mods->Names).c_str() : "",
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());

    // Its saves' folder couldn't be made (Play's log says why): the game's own data plays.
    if (!changed)
    {
        say(std::format("{} can't keep its saves.", title));
    }

    return changed;
}

MCScreenChange::MCPiece MCFanCampaign::ChangePiece(MCData data, std::vector<MCScreenChange::MCPiece> then,
                                                   std::function<void(const std::string&)> refused)
{
    const auto change = [data, then, refused]
    {
        std::string why;

        if (Change(data, why))
        {
            MCScreenChange::RunNext(then);
            return;
        }

        SDL_Log("Campaign: the change to %s refused; its load or start left undone",
                data.Package.has_value() ? data.Package->c_str() : "the game's own data");
        refused(why);
    };

    return {.Part = ChangePart,
            .Run = [data = std::move(data), then = std::move(then), change]
            {
                // Its data in play already: the rest at once, the screen shown still fading out live.
                if (InPlayData() == data)
                {
                    MCScreenChange::RunNext(then);
                    return;
                }

                // Port-only (the Astra review's a3-6): the change once the screen is dark (or at once with no fade:
                // none running, or a job that runs before its fade-out), the fade-out drawn live meanwhile.
                MCScreenChange::RunNext(
                    {{.Until = [] { return MCScreenChange::Phase() != MCScreenChange::MCPhase::Out; }},
                     {.Part = ChangePart, .Run = change}});
            }};
}

void MCFanCampaign::Shown()
{
    MCRmlArt::ReleaseChangedArt();

    if (std::exchange(State().Loading, false))
    {
        MCMods::LoadEnds();
    }
}

auto MCFanCampaign::PlayedScenarios(std::span<const std::string> scenarios, std::optional<uint32_t> last)
    -> std::span<const std::string>
{
    return scenarios.first(std::min(scenarios.size(), last.has_value() ? size_t{*last} + 1 : scenarios.size()));
}

void MCFanCampaign::WriteSaveRecord(MCFitIniFile& file, std::string_view mission)
{
    const std::optional<MCPlayed>& played = InPlay();

    if (!played.has_value())
    {
        return;
    }

    // A version is its author's own words: what a FIT text can't hold left out.
    const auto writeVersion = [&file](std::string_view entry, const std::optional<std::string>& version)
    {
        if (version.has_value())
        {
            std::string held;
            std::ranges::copy_if(*version | std::views::take(MostVersionBytes), std::back_inserter(held),
                                 MCFitIniFile::TextHolds);
            file.WriteIdString(entry, held);
        }
    };

    file.WriteBlock(RecordBlock);
    file.WriteIdString(RecordPackage, played->Id);
    writeVersion(RecordVersion, played->Version);

    if (!mission.empty())
    {
        file.WriteIdString(RecordMission, mission);
    }

    file.WriteIdULong(RecordBases, static_cast<uint32_t>(played->Over.size()));

    for (size_t base = 0; base < played->Over.size(); base++)
    {
        file.WriteIdString(std::format("Base{}", base), played->Over[base]);

        if (base < played->BaseVersions.size())
        {
            writeVersion(std::format("Base{}Version", base), played->BaseVersions[base]);
        }
    }
}

auto MCFanCampaign::ReadSaveRecord(MCFitIniFile& file) -> std::optional<MCSaveRecord>
{
    if (file.SeekBlock(RecordBlock) != 0)
    {
        return std::nullopt;
    }

    const MCFitResult<std::string> package = file.Read<std::string>(RecordPackage);
    const MCFitResult<std::string> mission = file.Read<std::string>(RecordMission);

    if (!package.has_value() || !mission.has_value() || mission->empty())
    {
        return std::nullopt;
    }

    return MCSaveRecord{.Package = *package, .Mission = *mission};
}

auto MCFanCampaign::MissionNow(std::span<const std::string> scenarios, int32_t number, std::string_view mission)
    -> std::optional<int32_t>
{
    std::optional<int32_t> nearest;

    for (size_t index = 0; index < scenarios.size(); index++)
    {
        const auto place = static_cast<int32_t>(index);

        if (MCIEquals(scenarios[index], mission) &&
            (!nearest.has_value() || std::abs(place - number) < std::abs(*nearest - number)))
        {
            nearest = place;
        }
    }

    return nearest;
}

auto MCFanCampaign::Held() -> const std::optional<std::string>&
{
    return State().Held.Package;
}

auto MCFanCampaign::HeldData() -> const MCData&
{
    return State().Held;
}

void MCFanCampaign::Hold()
{
    State().Held = InPlayData();
}

auto MCFanCampaign::Installed(const std::filesystem::path& gameFolder) -> std::vector<MCPackage>
{
    // No game folder (a test's files in memory): none, rather than a Campaigns folder where the game runs.
    std::vector<MCPackage> packages =
        gameFolder.empty() ? std::vector<MCPackage>{}
                           : Playable(PackagesIn(gameFolder / MCFileSystem::FromUtf8(Folder), KeptManifests()));

    for (MCPackage& added : AddedPackages())
    {
        if (PackageFolder(gameFolder, added.Id) == added.Folder)
        {
            packages.push_back(std::move(added));
        }
    }

    return packages;
}

void MCFanCampaign::SetAdded(std::map<std::string, std::filesystem::path, std::less<>> added)
{
    Added() = std::move(added);
}

auto MCFanCampaign::Known(const std::filesystem::path& gameFolder, const std::filesystem::path& userFolder)
    -> std::vector<MCPackage>
{
    return KnownFrom(Installed(gameFolder), userFolder);
}

auto MCFanCampaign::KnownFrom(std::vector<MCPackage> installed, const std::filesystem::path& userFolder)
    -> std::vector<MCPackage>
{
    std::vector<MCPackage> packages = std::move(installed);

    if (userFolder.empty())
    {
        return packages;
    }

    for (MCPackage& removed : PackagesIn(userFolder / MCFileSystem::FromUtf8(Folder), KeptRecords()))
    {
        if (std::ranges::none_of(packages, [&](const MCPackage& installed) { return installed.Id == removed.Id; }))
        {
            removed.Removed = true;
            packages.push_back(std::move(removed));
        }
    }

    return packages;
}

auto MCFanCampaign::MCPackage::CampaignIn(bool expansion) const -> const MCCampaign*
{
    const auto found =
        std::ranges::find_if(Campaigns, [&](const MCCampaign& campaign) { return campaign.Expansion == expansion; });
    return found != Campaigns.end() ? &*found : nullptr;
}

std::string MCFanCampaign::TitleOf(const std::string& name, const std::optional<std::string>& version)
{
    if (version.has_value() && !version->empty() && name.size() > version->size() + 1 && name.ends_with(*version) &&
        name[name.size() - version->size() - 1] == ' ')
    {
        return name.substr(0, name.size() - version->size() - 1);
    }

    return name;
}

std::string MCFanCampaign::CreditOf(const std::vector<std::string>& authors)
{
    std::vector<std::string> names;

    for (const std::string& author : authors)
    {
        // Its note in brackets left off: "RizZen (its designer, as its campaign file names him)".
        std::string name = author.substr(0, author.find(" ("));

        while (!name.empty() && name.back() == ' ')
        {
            name.pop_back();
        }

        if (!name.empty())
        {
            names.push_back(std::move(name));
        }
    }

    std::string credit;

    for (size_t index = 0; index < names.size(); index++)
    {
        credit += index == 0 ? std::string_view() : index + 1 == names.size() ? ListAnd : ListComma;
        credit += names[index];
    }

    return credit;
}

// ---- MCFanCampaign::MCReader ----

struct MCFanCampaign::MCReader::MCParts
{
    /// <summary>One read at a time: the archives are opened at the first, and read through one set.</summary>
    std::mutex Lock;
    MCDiskFileSource Files;
    /// <summary>Its archives, once opened.</summary>
    std::unique_ptr<MCFastFileSet> Archives;

    /// <summary>The archives opened, if they aren't (Lock held).</summary>
    void OpenArchives()
    {
        if (Archives != nullptr)
        {
            return;
        }

        Archives = std::make_unique<MCFastFileSet>(ReaderOpenFiles);

        for (const std::string& name : Files.FindFiles(ArchivePattern))
        {
            // Left out, as the game's own opening leaves one out (OpenGameFastFiles): the rest of the set reads.
            if (const auto opened = Archives->OpenAt(Files.Resolve(name)); !opened)
            {
                SDL_Log("Campaign: the archive %s left out of a campaign read: %s", name.c_str(),
                        opened.error().c_str());
            }
        }
    }
};

MCFanCampaign::MCReader::MCReader(std::optional<std::string> id)
    // Copied, not moved: the argument is read for the packages first (the order arguments are made in isn't fixed).
    : MCReader(id, id.has_value() ? Installed(MCFileSystem::GameRoot()) : std::vector<MCPackage>())
{
}

MCFanCampaign::MCReader::MCReader(std::optional<std::string> id, const std::vector<MCPackage>& installed)
    : _Id(std::move(id)), _Parts(std::make_unique<MCParts>())
{
    MCDiskFileSource& files = _Parts->Files;
    files.SetGameRoot(MCFileSystem::GameRoot());
    files.SetUserRoot(MCFileSystem::UserRoot());
    files.SetLauncherRoot(MCFileSystem::LauncherRoot());
    files.SetAddedFiles(MCFileSystem::AddedFiles());

    if (_Id.has_value())
    {
        const std::filesystem::path folder = MCFileSystem::FromUtf8(Folder) / MCFileSystem::FromUtf8(*_Id);
        // The packages it sits on as the game folder has them (Installed checks them, its manifests read once): one it
        // can't play (removed, a base missing) is read over the game's data alone, as before there were bases.
        const auto package = std::ranges::find(installed, *_Id, &MCPackage::Id);
        files.SetCampaignRoots(PackageFolder(MCFileSystem::GameRoot(), *_Id), MCFileSystem::UserRoot() / folder,
                               package != installed.end() ? BaseFoldersOf(*package)
                                                          : std::vector<std::filesystem::path>());
    }
}

MCFanCampaign::MCReader::~MCReader() = default;

std::vector<MCFoundFile> MCFanCampaign::MCReader::FindFileSources(std::string_view gamePattern)
{
    const std::scoped_lock lock(_Parts->Lock);
    return _Parts->Files.FindFileSources(gamePattern);
}

std::filesystem::path MCFanCampaign::MCReader::Resolve(std::string_view gamePath)
{
    const std::scoped_lock lock(_Parts->Lock);
    return _Parts->Files.Resolve(gamePath);
}

bool MCFanCampaign::MCReader::RemoveSave(std::string_view gamePath)
{
    const std::scoped_lock lock(_Parts->Lock);
    return _Parts->Files.RemoveSave(gamePath);
}

std::optional<std::vector<uint8_t>> MCFanCampaign::MCReader::Read(std::string_view gamePath)
{
    // A file the game made for itself (MCFileSystem::PutImage) before the folders', as MCFile::Open reads it.
    if (std::optional<std::vector<uint8_t>> put = MCFileSystem::PutImageAt(gamePath); put.has_value())
    {
        return put;
    }

    const std::scoped_lock lock(_Parts->Lock);
    const std::filesystem::path path = _Parts->Files.Resolve(gamePath);
    std::error_code error;

    // A loose file before the archives', as the game's files read (MCFile::Open).
    if (std::filesystem::is_regular_file(path, error))
    {
        return ReadWhole(path);
    }

    _Parts->OpenArchives();
    return _Parts->Archives->Read(gamePath);
}

void MCFanCampaign::MCReader::OpenArchives()
{
    const std::scoped_lock lock(_Parts->Lock);
    _Parts->OpenArchives();
}
