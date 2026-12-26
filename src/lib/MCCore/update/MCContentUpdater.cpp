#include "stdafx.h"
#include "update/MCContentUpdater.h"
#include "update/MCProgramSwap.h"
#include "platform/MCFileSystem.h"
#include "update/MCContentFolder.h"
#include "update/MCContentSwap.h"
#include "update/MCInstalled.h"
#include "update/MCSetupBackend.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateJson.h"
#include "update/MCUpdateLock.h"
#include "update/MCUpdatePlace.h"

#include <array>
#include <random>
#include <ranges>

namespace
{
    using namespace MCContentUpdater;
    using MCUpdateWork::MCFailure;
    using MCUpdateWork::MCFailureKind;

    /// <summary>A failure of no kind the player is told apart.</summary>
    MCFailure OtherFailure(std::string reason)
    {
        return {.Kind = MCFailureKind::Other, .Reason = std::move(reason)};
    }

    /// <summary>A fetch or read from <paramref name="source"/> that failed: Unreachable, and why, when the source says so.</summary>
    MCFailure SourceFailure(std::string reason, const MCContentStage::MCSource& source)
    {
        return {.Kind = source.HostUnreachable() ? MCFailureKind::Unreachable : MCFailureKind::Other,
                .Reason = std::move(reason),
                .Why = source.Unreached()};
    }

    /// <summary>A file made and deleted in a folder to see whether this account can write there.</summary>
    constexpr std::string_view WriteProbe = ".redux-write-test";

    /// <summary>The chosen sets' file: its format, and its sets.</summary>
    constexpr std::string_view FormatKey = "format";
    constexpr std::string_view SetsKey = "sets";
    constexpr std::string_view PickedKey = "picked";
    constexpr std::string_view RemovedKey = "removed";
    constexpr std::string_view BegunKey = "begun";
    constexpr std::string_view MachinePicked = "machine";
    constexpr std::string_view PlayerPicked = "player";
    constexpr uint64_t ChosenFormat = 1;

    std::filesystem::path KeptPath(const MCSetup& setup, std::string_view file)
    {
        return setup.UserFolder / MCFileSystem::FromUtf8(file);
    }

    /// <summary><c>update.json</c> and its copy, the copy first (<see cref="WriteKept"/>).</summary>
    constexpr std::array KeptFiles{MCReleaseFile::KeptCopyFile, MCReleaseFile::KeptFile};

    /// <summary>What <paramref name="file"/> of KeptFiles has: none where there's no file.</summary>
    auto ReadKeptFile(const MCSetup& setup, MCUpdateDisk& disk, std::string_view file)
    {
        return MCUpdateJson::ReadFile(disk, KeptPath(setup, file), MCReleaseFile::ReadKept);
    }

    /// <summary>
    /// What's kept: the newest of <c>update.json</c> and its copy, <c>update.json</c>'s where they're as new. One gone,
    /// behind (another game's, or a write cut short between them) or that can't be read leaves it to the other; only with
    /// both gone is it new. With none to read, the check stops, saying why, and the files stay as they are: they're never
    /// taken for none, which would lower the issues kept.
    /// </summary>
    std::expected<MCReleaseFile::MCKept, std::string> ReadKept(const MCSetup& setup, MCUpdateDisk& disk)
    {
        std::optional<MCReleaseFile::MCKept> newest;
        std::string problem;

        for (const std::string_view file : KeptFiles | std::views::reverse)
        {
            const auto kept = ReadKeptFile(setup, disk, file);

            if (!kept && problem.empty())
            {
                problem = std::format("what updates keep can't be read ({}): {} is left as it is", kept.error(),
                                      MCFileSystem::ToUtf8(KeptPath(setup, file)));
            }
            else if (kept && kept->has_value())
            {
                newest = newest ? MCReleaseFile::Newest(*newest, **kept) : **kept;
            }
        }

        if (problem.empty())
        {
            return newest.value_or(MCReleaseFile::MCKept{});
        }

        if (!newest)
        {
            return std::unexpected(problem);
        }

        SDL_Log("Updates: %s, the other read in its place", problem.c_str());
        return *newest;
    }

    /// <summary>
    /// Writes <c>update.json</c> durably, its folder made, its copy first: one stays whole whatever stops the other's write.
    /// </summary>
    std::expected<void, std::string> WriteKept(const MCSetup& setup, MCUpdateDisk& disk,
                                               const MCReleaseFile::MCKept& kept)
    {
        const std::string text = MCReleaseFile::KeptText(kept);

        for (const std::string_view file : KeptFiles)
        {
            const std::filesystem::path path = KeptPath(setup, file);

            if (!WriteDurably(disk, setup.UserFolder, path, text))
            {
                return std::unexpected(std::format("{} can't be written", MCFileSystem::ToUtf8(path)));
            }
        }

        return {};
    }

    /// <summary>
    /// The content list a plan reads: its hash (its name on the host), its size when known, its release, and the epoch of
    /// the key list the release was taken under (for the record).
    /// </summary>
    struct MCListRef
    {
        MCSha256::MCDigest Hash{};
        std::optional<uint64_t> Size;
        uint64_t Release = 0;
        uint64_t Epoch = 0;
        /// <summary>
        /// An update's: the build its files are for (MCReleaseFile::ProgramFor), which they go in under or not at all. 0:
        /// the list's own lowest alone.
        /// </summary>
        uint64_t Build = 0;
    };

    /// <summary>A list's file name, on the host and kept: its hash.</summary>
    std::string ListFileName(const MCSha256::MCDigest& hash)
    {
        return std::format("{}.json", MCSha256::Hex(hash));
    }

    std::filesystem::path KeptListsPath(const MCSetup& setup)
    {
        return setup.GameFolder / MCFileSystem::FromUtf8(KeptListsFolder);
    }

    /// <summary>Whether <paramref name="text"/> is the list <paramref name="list"/> names: its hash, and its size when known.</summary>
    bool IsList(std::string_view text, const MCListRef& list)
    {
        return (!list.Size || text.size() == *list.Size) && MCSha256::Of(text) == list.Hash;
    }

    /// <summary>
    /// The list kept from an earlier fetch; none when none is, or when the one kept isn't the list its name says
    /// (logged: it's fetched again).
    /// </summary>
    std::optional<std::string> KeptList(const MCSetup& setup, MCUpdateDisk& disk, const MCListRef& list)
    {
        const std::filesystem::path path = KeptListsPath(setup) / MCFileSystem::FromUtf8(ListFileName(list.Hash));
        const auto kept = MCUpdateJson::ReadFile(
            disk, path,
            [&](std::string_view text) -> std::expected<std::string, std::string>
            {
                if (!IsList(text, list))
                {
                    return std::unexpected(std::format("{} isn't the list its name says", MCFileSystem::ToUtf8(path)));
                }

                return std::string(text);
            });

        if (!kept)
        {
            SDL_Log("Updates: %s: it's fetched again", kept.error().c_str());
            return std::nullopt;
        }

        return *kept;
    }

    /// <summary>
    /// Keeps <paramref name="text"/>, the list just fetched, for later checks, and deletes every other list kept but
    /// the installed release's. What fails is logged: a later check fetches the list again.
    /// </summary>
    void KeepList(const MCSetup& setup, MCUpdateDisk& disk, const MCListRef& list, std::string_view text)
    {
        const std::filesystem::path folder = KeptListsPath(setup);
        const std::string name = ListFileName(list.Hash);

        if (!WriteDurably(disk, setup.GameFolder, folder / MCFileSystem::FromUtf8(name), text))
        {
            SDL_Log("Updates: release %llu's list can't be kept in %s: it's fetched again at the next check",
                    static_cast<unsigned long long>(list.Release), MCFileSystem::ToUtf8(folder).c_str());
            return;
        }

        const auto installed = MCInstalled::Read(disk, setup.GameFolder);
        const auto files = disk.Files(folder);

        if (!installed || !files)
        {
            SDL_Log("Updates: the lists kept stay as they are (%s)",
                    (!installed ? installed.error() : files.error()).c_str());
            return;
        }

        const std::string installedName = ListFileName(installed->List);

        for (const std::string& file : *files)
        {
            if (file != name && file != installedName && !disk.Remove(folder / MCFileSystem::FromUtf8(file)))
            {
                SDL_Log("Updates: the list kept as %s stays", file.c_str());
            }
        }
    }

    /// <summary>
    /// The list of <paramref name="list"/>'s release held to its hash (and size): the one kept, else fetched from
    /// <paramref name="source"/> and kept; for a program of build <paramref name="build"/>; its plan still to make
    /// (<see cref="PlanFor"/>).
    /// </summary>
    /// <returns>
    /// The content, its plan empty; none for a list in a format this game can't read, or with a part it doesn't know
    /// (MCList::UnknownPart); or why there's none (NewerProgram when it needs a newer program than
    /// <paramref name="build"/>).
    /// </returns>
    std::expected<std::shared_ptr<MCContent>, MCFailure> FetchList(const MCSetup& setup, MCUpdateDisk& disk,
                                                                   MCContentStage::MCSource& source,
                                                                   const MCListRef& list, uint64_t build)
    {
        std::optional<std::string> text = KeptList(setup, disk, list);

        if (!text)
        {
            const std::string name = std::format("{}/{}", ListsFolder, ListFileName(list.Hash));
            // No more than release.json signs for it, when it says.
            const size_t most =
                list.Size ? static_cast<size_t>(std::min<uint64_t>(*list.Size, MostListBytes)) : MostListBytes;
            auto fetched = source.Read(name, most);

            // One not as named is read again from another host while the source has one.
            while (fetched && !IsList(*fetched, list) && source.PassOver(name))
            {
                SDL_Log("Updates: %s isn't the list release %llu names: read again from another host", name.c_str(),
                        static_cast<unsigned long long>(list.Release));
                fetched = source.Read(name, most);
            }

            if (!fetched)
            {
                return std::unexpected(SourceFailure(fetched.error(), source));
            }

            if (!IsList(*fetched, list))
            {
                return std::unexpected(
                    OtherFailure(std::format("{} isn't the list release {} names", name, list.Release)));
            }

            KeepList(setup, disk, list, *fetched);
            text = std::move(*fetched);
        }

        auto read = MCContentList::Read(*text);

        if (!read)
        {
            return std::unexpected(OtherFailure(read.error()));
        }

        if (read->Format > MCContentList::KnownFormat)
        {
            SDL_Log("Updates: release %llu's list is format %llu, newer than this game reads",
                    static_cast<unsigned long long>(list.Release), static_cast<unsigned long long>(read->Format));
            return nullptr;
        }

        if (!read->UnknownPart.empty())
        {
            SDL_Log("Updates: release %llu's list has \"%s\", which this game doesn't know: a newer game reads it",
                    static_cast<unsigned long long>(list.Release), read->UnknownPart.c_str());
            return nullptr;
        }

        if (read->LowestProgram > build)
        {
            return std::unexpected(
                MCFailure{.Kind = MCFailureKind::NewerProgram,
                          .Reason = std::format("release {}'s content needs build {} of the program, newer than {}",
                                                list.Release, read->LowestProgram, build)});
        }

        // The plan points into the list, so both stay together where they're made.
        auto content = std::make_shared<MCContent>();
        content->List = std::move(*read);
        return content;
    }

    std::filesystem::path HashesPath(const MCSetup& setup)
    {
        return setup.GameFolder / MCFileSystem::FromUtf8(MCContentPlan::HashesFile);
    }

    /// <summary>The hashes the last plan kept: none yet, or ones that can't be read (logged), are none.</summary>
    MCContentPlan::MCHashes ReadHashes(const MCSetup& setup, MCUpdateDisk& disk)
    {
        const auto hashes = MCUpdateJson::ReadFile(disk, HashesPath(setup), MCContentPlan::ReadHashes);

        if (!hashes)
        {
            SDL_Log("Updates: the files' hashes kept can't be read (%s): the files are hashed again",
                    hashes.error().c_str());
            return {};
        }

        return hashes->value_or(MCContentPlan::MCHashes{});
    }

    /// <summary>
    /// The fan campaigns' HD sets in <paramref name="sets"/> made again from its packages, as <paramref name="packages"/>
    /// (a list's) give them: with HD, each package's HD, and the shared HD (MCContentList::CampaignsHdSet) when one of
    /// them needs it.
    /// </summary>
    void SettleCampaignsHd(MCSets& sets, const std::vector<MCContentList::MCPackage>& packages)
    {
        std::erase_if(sets, [](const std::string& set)
                      { return MCContentList::IsCampaignHdSet(set) || set == MCContentList::CampaignsHdSet; });

        if (!sets.contains(MCContentList::HdSet))
        {
            return;
        }

        std::vector<std::string> hd;
        bool shared = false;

        for (const std::string& set : sets)
        {
            if (const std::optional<std::string_view> id = MCContentList::CampaignOf(set))
            {
                hd.push_back(MCContentList::CampaignHdSet(*id));
                shared = shared || std::ranges::any_of(packages, [&](const MCContentList::MCPackage& package)
                                                       { return package.Id == *id && package.SharedHd; });
            }
        }

        sets.insert(hd.begin(), hd.end());

        if (shared)
        {
            sets.emplace(MCContentList::CampaignsHdSet);
        }
    }

    /// <summary>
    /// <paramref name="sets"/> with the definitive packages of <paramref name="packages"/> (a list's) but those the
    /// player took out (<paramref name="removed"/>): every copy has them (SPEC-campaigns.md's definitive downloads).
    /// </summary>
    void AddDefinitive(MCSets& sets, const std::vector<MCContentList::MCPackage>& packages,
                       const MCContentUpdater::MCPackageIds& removed)
    {
        for (const MCContentList::MCPackage& package : packages)
        {
            if (package.Definitive && !removed.contains(package.Id))
            {
                sets.insert(MCContentList::CampaignSet(package.Id));
            }
        }
    }

    /// <summary>
    /// <paramref name="sets"/> without the packages of <paramref name="packages"/> (a list's) over a package they don't
    /// hold: a copy has one only with all its bases (SPEC-campaigns.md's Over other packages). A base is over none, so
    /// what this takes out is never another's base.
    /// </summary>
    void DropWithoutBases(MCSets& sets, const std::vector<MCContentList::MCPackage>& packages)
    {
        for (const MCContentList::MCPackage& package : packages)
        {
            if (!std::ranges::all_of(package.Over, [&](const std::string& base)
                                     { return sets.contains(MCContentList::CampaignSet(base)); }))
            {
                sets.erase(MCContentList::CampaignSet(package.Id));
            }
        }
    }

    /// <summary>
    /// <paramref name="sets"/>' fan campaigns' packages settled as <paramref name="packages"/> (a list's) give them: the
    /// definitive ones but those the player took out (<paramref name="removed"/>, <see cref="AddDefinitive"/>), none
    /// without its bases (<see cref="DropWithoutBases"/>), and their HD with HD (<see cref="SettleCampaignsHd"/>).
    /// </summary>
    void SettlePackages(MCSets& sets, const std::vector<MCContentList::MCPackage>& packages,
                        const MCContentUpdater::MCPackageIds& removed)
    {
        AddDefinitive(sets, packages, removed);
        DropWithoutBases(sets, packages);
        SettleCampaignsHd(sets, packages);
    }

    /// <summary>
    /// Plans <paramref name="content"/>'s list for the copy: <paramref name="sets"/> against what
    /// <paramref name="installed"/> records, and the hashes the last plan kept; this plan's are kept in their place. The
    /// Windows program's own files are left to it where the folder holds it (MCContentPlan::HoldsProgram).
    /// <paramref name="goOn"/> is asked as it hashes, and <paramref name="looked"/> told the bytes looked at
    /// (MCContentPlan::Make). Port-only (Redux HD): with the definitive packages the list names, but those the player took
    /// out, none over a package the copy won't have, and the fan campaigns' HD sets as the list gives them
    /// (<see cref="SettlePackages"/>).
    /// </summary>
    std::expected<void, std::string> PlanFor(const MCSetup& setup, MCUpdateDisk& disk, MCContent& content,
                                             const MCListRef& list, const MCInstalled::MCRecord& installed,
                                             const MCSets& sets, const MCGoOn& goOn,
                                             const MCContentPlan::MCLooked& looked = {})
    {
        const MCContentPlan::MCHashes hashes = ReadHashes(setup, disk);
        MCContentFolder folder(setup.GameFolder);
        MCSets planned = sets;
        SettlePackages(planned, content.List.Packages, Choice(disk, setup.GameFolder).value_or(MCChoice{}).Removed);
        auto plan = MCContentPlan::Make(folder, installed, content.List, list.Hash, planned, hashes, setup.Platform,
                                        goOn, looked);

        if (!plan)
        {
            return std::unexpected(plan.error());
        }

        if (plan->HashedFiles != 0)
        {
            SDL_Log("Updates: the plan for release %llu hashed %zu of its files",
                    static_cast<unsigned long long>(list.Release), plan->HashedFiles);
        }

        // The plan stands without them: the next one hashes those files again.
        if (const std::filesystem::path path = HashesPath(setup);
            plan->Hashes != hashes &&
            !WriteDurably(disk, setup.GameFolder, path, MCContentPlan::HashesText(plan->Hashes)))
        {
            SDL_Log("Updates: %s can't be written: the next plan hashes its files again",
                    MCFileSystem::ToUtf8(path).c_str());
        }

        content.Plan = std::move(*plan);
        content.Plan.Record.Epoch = list.Epoch;
        content.Plan.LowestProgram = std::max(content.Plan.LowestProgram, list.Build);
        return {};
    }

    /// <summary>
    /// The content of <paramref name="list"/>'s release planned for the copy (<see cref="FetchList"/>, then
    /// <see cref="PlanFor"/>).
    /// </summary>
    /// <returns>The content; none for a list in a format this game can't read; or why there's none.</returns>
    std::expected<std::shared_ptr<const MCContent>, std::string> PlanContent(
        const MCSetup& setup, MCUpdateDisk& disk, MCContentStage::MCSource& source, const MCListRef& list,
        const MCInstalled::MCRecord& installed, const MCSets& sets, uint64_t build, const MCGoOn& goOn)
    {
        auto content = FetchList(setup, disk, source, list, build);

        if (!content)
        {
            return std::unexpected(std::move(content.error().Reason));
        }

        if (*content == nullptr)
        {
            return nullptr;
        }

        if (const auto planned = PlanFor(setup, disk, **content, list, installed, sets, goOn); !planned)
        {
            return std::unexpected(planned.error());
        }

        return std::shared_ptr<const MCContent>(std::move(*content));
    }

    /// <summary>The release this copy takes, and what the game keeps of the files read.</summary>
    struct MCReleaseFor
    {
        MCReleaseFile::MCRelease Release;
        MCReleaseFile::MCKept Kept;
        /// <summary>Whether the program running is below release.json's lowest release (MCReleaseFile::BelowRequired).</summary>
        bool BelowRequired = false;
        /// <summary>Whether its program is newer than the one running, and the player's to download (<see cref="ByHand"/>).</summary>
        bool ByHand = false;
    };

    /// <summary>
    /// Whether <paramref name="release"/> has a newer program than the one running that the copy
    /// <paramref name="setup"/> describes can't install, so the player downloads it by hand.
    /// </summary>
    bool ByHand(const MCSetup& setup, const MCReleaseFile::MCRelease& release)
    {
        if (MCReleaseFile::ProgramFor(release, setup.Platform) <= setup.RunningBuild)
        {
            return false;
        }

        // The Mac's program is held to its archive's signature (MCReleaseFile::FeedItemProblem): without one, none.
        const auto program = release.Programs.find(setup.Platform);
        return !setup.InstallsProgram || program == release.Programs.end() ||
               (setup.Platform == MCReleaseFile::MacPlatform && program->second.EdSignatures.empty());
    }

    /// <summary>
    /// The key list and <c>release.json</c> read from <paramref name="source"/> and checked, kept in
    /// <c>update.json</c>, and the release this copy's rollout number gives it; the source then fetches the content from
    /// release.json's mirrors too. What's kept is written durably before the game acts on the release: if it can't be,
    /// the check fails. A copy with nothing installed, <paramref name="newCopy"/>, takes MCReleaseFile::ForNewCopy's; one
    /// that would have to download a rollout by hand, the release every copy takes.
    /// </summary>
    std::expected<MCReleaseFor, MCFailure> ReleaseFor(const MCSetup& setup, MCUpdateDisk& disk,
                                                      MCContentStage::MCSource& source, bool newCopy = false)
    {
        const auto read = source.ReadSigned(KeyListName, ReleasesName, MostSignedBytes);

        if (!read)
        {
            return std::unexpected(SourceFailure(read.error(), source));
        }

        // What's kept as it is now, not as the fetch began, which may have taken long: another game's check or a skip
        // written meanwhile stands, and files older than those it read are refused.
        const auto before = ReadKept(setup, disk);

        if (!before)
        {
            return std::unexpected(OtherFailure(before.error()));
        }

        MCReleaseFile::MCKept kept = *before;

        if (!kept.RolloutNumber)
        {
            std::random_device random;
            kept.RolloutNumber = static_cast<uint32_t>(random());
        }

        const auto trusted =
            MCReleaseFile::Check(read->KeyList, read->Releases, setup.RootKeys, kept, setup.LowestKeyListIssue);

        if (!trusted)
        {
            return std::unexpected(OtherFailure(trusted.error()));
        }

        kept = MCReleaseFile::Keep(kept, *trusted);

        // Also when only a file of the two doesn't have it: no copy yet (a game from before it), one damaged, or behind.
        if (!std::ranges::all_of(KeptFiles,
                                 [&](std::string_view file)
                                 {
                                     const auto has = ReadKeptFile(setup, disk, file);
                                     return has && *has == kept;
                                 }))
        {
            if (const auto written = WriteKept(setup, disk, kept); !written)
            {
                return std::unexpected(OtherFailure(written.error()));
            }
        }

        source.UseMirrors(kept.Mirrors);
        const MCReleaseFile::MCReleases& releases = trusted->Releases;
        const MCReleaseFile::MCRelease& own =
            newCopy ? MCReleaseFile::ForNewCopy(releases, *kept.RolloutNumber, setup.Platform, setup.RunningBuild)
                    : MCReleaseFile::For(releases, *kept.RolloutNumber);
        // One to download by hand waits until it's every copy's: the download page may not have it yet.
        const MCReleaseFile::MCRelease& release = ByHand(setup, own) ? releases.Current : own;
        return MCReleaseFor{.Release = release,
                            .Kept = kept,
                            .BelowRequired = MCReleaseFile::BelowRequired(releases, setup.Platform, setup.RunningBuild),
                            .ByHand = ByHand(setup, release)};
    }

    /// <summary>Whether <paramref name="step"/> brings a file of the HD pack, full or 2x.</summary>
    bool ChangesHd(const MCContentPlan::MCStep& step)
    {
        return (step.Action == MCContentPlan::MCAction::Fetch || step.Action == MCContentPlan::MCAction::Patch) &&
               (step.File->Set == MCContentList::HdSet || step.File->Set == MCContentList::Hd2xSet);
    }

    /// <summary>Where the release <paramref name="installed"/> records comes in the order releases are taken.</summary>
    MCReleaseFile::MCOrder InstalledOrder(const MCInstalled::MCRecord& installed)
    {
        return {.Epoch = installed.Epoch, .Release = installed.Release};
    }

    /// <summary>
    /// Why <paramref name="release"/> can't be installed over <paramref name="installed"/>, or empty: one that comes
    /// before the installed release (MCReleaseFile::MCOrder) never is, so a release served again can't take a copy back.
    /// </summary>
    std::string OlderProblem(const MCReleaseFile::MCRelease& release, const MCInstalled::MCRecord& installed)
    {
        if (MCReleaseFile::OrderOf(release) >= InstalledOrder(installed))
        {
            return {};
        }

        return std::format(
            "release.json's release {} (epoch {}) is older than release {} (epoch {}), the one installed",
            release.Number, release.Epoch, installed.Release, installed.Epoch);
    }

    std::filesystem::path ChosenPath(const std::filesystem::path& gameFolder)
    {
        return gameFolder / MCFileSystem::FromUtf8(ChosenFile);
    }

    /// <summary>Why the installed release's list can't be planned from: a format newer than this game reads.</summary>
    constexpr std::string_view NewerInstalledList =
        "the installed release's list is in a newer format than this game reads";

    /// <summary>The installed release's list, as <paramref name="installed"/> names it (its size not recorded).</summary>
    MCListRef InstalledList(const MCInstalled::MCRecord& installed)
    {
        return {installed.List, std::nullopt, installed.Release, installed.Epoch};
    }
}

uint64_t MCContentUpdater::MCOffer::ContentBytes() const
{
    return Content != nullptr ? Content->Plan.DownloadBytes : 0;
}

bool MCContentUpdater::MCOffer::Quiet() const
{
    return !ProgramBuild.has_value() && Content != nullptr && !Content->Plan.Changes();
}

std::string MCContentUpdater::MCOffer::ShownVersion(uint64_t runningBuild) const
{
    const uint64_t build = ProgramBuild.value_or(runningBuild);
    return build == ReleaseBuild ? std::format("{} ({})", Release.Version, build) : Release.Version;
}

std::expected<std::optional<MCOffer>, std::string> MCContentUpdater::Check(const MCSetup& setup, MCUpdateDisk& disk,
                                                                           MCContentStage::MCSource& source,
                                                                           const MCGoOn& goOn)
{
    // A setup armed at an earlier start is said by its own version, the host in reach or not: a release out since doesn't
    // change what the player's own start installs.
    const auto waits = MCSetupBackend::Waiting(setup.Platform, setup.GameFolder, setup.RunningBuild);

    if (waits && !waits->Version.empty())
    {
        SDL_Log("Updates: %s waits for its setup, which a start of the player's own runs", waits->Version.c_str());
        return MCOffer{.Release = {.Version = waits->Version},
                       .ProgramBuild = waits->Build,
                       .ReleaseBuild = waits->Build,
                       .SetupWaits = true};
    }

    const auto chosen = ReleaseFor(setup, disk, source);

    if (!chosen)
    {
        return std::unexpected(chosen.error().Reason);
    }

    const MCReleaseFile::MCRelease& release = chosen->Release;
    const auto installed = MCInstalled::Read(disk, setup.GameFolder);

    if (!installed)
    {
        return std::unexpected(installed.error());
    }

    // The files a program went in without (alone, its list one its old game couldn't read, or stopped before they were
    // armed) come with its release or a later one.
    const std::optional<MCInstalled::MCDue> due =
        MCInstalled::DueFor(disk, setup.GameFolder, *installed, setup.RunningBuild);
    const bool bringsDue = due && MCReleaseFile::OrderOf(release) >= MCReleaseFile::MCOrder{due->Epoch, due->Release};

    // Below the lowest release a copy may stay on, the program comes whatever the player skipped; so does the art due,
    // but not with a release whose files this copy doesn't take. Once the release's program is in all the same (it came
    // by itself, or the player installed it), a skip an older one kept hides its files no more. One kept with that
    // program, or a later one, in already was of the files themselves, and holds.
    const uint64_t program = MCReleaseFile::ProgramFor(release, setup.Platform);
    const bool programSinceIn = chosen->Kept.SkippedBy < program && program <= setup.RunningBuild;

    if (release.Number == chosen->Kept.Skipped && !programSinceIn && !chosen->BelowRequired &&
        (!bringsDue || chosen->ByHand))
    {
        SDL_Log("Updates: release %llu was skipped", static_cast<unsigned long long>(release.Number));
        return std::nullopt;
    }

    MCOffer offer{.Release = release,
                  .ReleaseBuild = MCReleaseFile::ProgramFor(release, setup.Platform),
                  .Mirrors = chosen->Kept.Mirrors};

    // A release goes in whole or not at all: with a program this copy can't install, none of its files are fetched. Said
    // whatever the folder holds (its files already in, one this account can't write): nothing is written here.
    if (chosen->ByHand)
    {
        SDL_Log(
            "Updates: release %llu is for build %llu of the program, newer than %llu, and this copy can't install it: "
            "it's the player's to download",
            static_cast<unsigned long long>(release.Number), static_cast<unsigned long long>(offer.ReleaseBuild),
            static_cast<unsigned long long>(setup.RunningBuild));
        offer.ByHand = true;
        offer.RequiredByHand = chosen->BelowRequired;
        return offer;
    }

    if (const auto program = release.Programs.find(setup.Platform);
        program != release.Programs.end() && program->second.Build > setup.RunningBuild)
    {
        // Windows' program put in by the game (a copy of the player's own, or its setup's level the copy's) downloads its
        // files' zip, not the setup.
        offer.ProgramBuild = program->second.Build;
        offer.ProgramBytes = MCProgramSwap::Swaps(disk, setup.GameFolder, setup.SetupOwns, program->second)
                                 ? program->second.Zip->Size
                                 : program->second.Size;
    }

    const bool newContent = MCReleaseFile::OrderOf(release) > InstalledOrder(*installed);

    if (!newContent && !offer.ProgramBuild)
    {
        return std::nullopt;
    }

    if (const auto waiting = MCContentSwap::Waiting(disk, setup.GameFolder); !waiting || *waiting)
    {
        if (!waiting)
        {
            return std::unexpected(waiting.error());
        }

        // Armed with no version kept: only the same build's release says which it is.
        if (waits && offer.ProgramBuild == waits->Build)
        {
            SDL_Log("Updates: an update waits for its setup, which a start of the player's own runs");
            offer.SetupWaits = true;
            return offer;
        }

        SDL_Log("Updates: an update already waits for the next start");
        return std::nullopt;
    }

    if (const auto writable = Writable(setup.GameFolder); !writable)
    {
        return std::unexpected(writable.error());
    }

    // Below the lowest release a copy may stay on: the program comes by itself, alone, and the content is left as it
    // is for the player (the new program's updater offers it).
    if (chosen->BelowRequired && offer.ProgramBuild)
    {
        SDL_Log("Updates: build %llu is below the lowest release a copy may stay on (%llu): build %llu comes by itself",
                static_cast<unsigned long long>(setup.RunningBuild), static_cast<unsigned long long>(release.Number),
                static_cast<unsigned long long>(*offer.ProgramBuild));
        offer.Forced = true;
        return offer;
    }

    if (newContent)
    {
        auto content = PlanContent(setup, disk, source,
                                   {.Hash = release.List,
                                    .Size = release.ListSize,
                                    .Release = release.Number,
                                    .Epoch = release.Epoch,
                                    .Build = offer.ReleaseBuild},
                                   *installed, Wanted(setup, disk, *installed, MCFor::Downloading),
                                   offer.ProgramBuild.value_or(setup.RunningBuild), goOn);

        if (!content)
        {
            return std::unexpected(content.error());
        }

        if (*content == nullptr)
        {
            SDL_Log("Updates: release %llu's program comes alone", static_cast<unsigned long long>(release.Number));
        }

        offer.Content = std::move(*content);
    }

    // The art due comes by itself, unasked; with a later release than the art's, that release comes too.
    offer.Due = bringsDue && offer.Content != nullptr;
    offer.Later = offer.Due && MCReleaseFile::OrderOf(release) > MCReleaseFile::MCOrder{due->Epoch, due->Release};
    offer.DueArt = offer.Due && std::ranges::any_of(offer.Content->Plan.Steps, ChangesHd);

    if (offer.Due)
    {
        SDL_Log("Updates: release %llu brings the files build %llu went in without (release %llu's): it "
                "downloads by itself",
                static_cast<unsigned long long>(release.Number), static_cast<unsigned long long>(due->LowestProgram),
                static_cast<unsigned long long>(due->Release));
    }

    // A list this game can't read, and no program to read it: nothing here can take the release.
    if (offer.Content == nullptr && !offer.ProgramBuild)
    {
        return std::nullopt;
    }

    return offer;
}

std::expected<std::optional<MCOffer>, std::string> MCContentUpdater::CheckSets(const MCSetup& setup, MCUpdateDisk& disk,
                                                                               MCContentStage::MCSource& source,
                                                                               const MCGoOn& goOn)
{
    const auto installed = MCInstalled::Read(disk, setup.GameFolder);

    if (!installed)
    {
        return std::unexpected(installed.error());
    }

    const MCSets sets = Wanted(setup, disk, *installed);

    if (sets == installed->Sets)
    {
        return std::nullopt;
    }

    if (installed->Release == 0)
    {
        return std::unexpected("no release is installed yet");
    }

    if (const auto waiting = MCContentSwap::Waiting(disk, setup.GameFolder); !waiting || *waiting)
    {
        return std::unexpected(waiting ? std::string("an update waits for the game's next start") : waiting.error());
    }

    if (const auto writable = Writable(setup.GameFolder); !writable)
    {
        return std::unexpected(writable.error());
    }

    MCOffer offer{.Release = {.Number = installed->Release, .List = installed->List, .Epoch = installed->Epoch}};

    // Sets taken out alone (HD OPTIONS' REMOVE): planned from the record, so neither the host nor a list is needed.
    // The 2x art taken out with HD kept isn't: the full art comes in its place.
    const bool fullForTwoX = installed->Sets.contains(MCContentList::Hd2xSet) &&
                             !sets.contains(MCContentList::Hd2xSet) && sets.contains(MCContentList::HdSet);

    if (std::ranges::includes(installed->Sets, sets) && !fullForTwoX)
    {
        MCContentFolder folder(setup.GameFolder);
        auto removal = MCContentPlan::Removal(folder, *installed, sets, ReadHashes(setup, disk), setup.Platform, goOn);

        if (!removal)
        {
            return std::unexpected(removal.error());
        }

        auto content = std::make_shared<MCContent>();
        content->List.Release = installed->Release;
        content->Plan = std::move(*removal);
        offer.Content = std::move(content);
        return offer;
    }

    // The mirrors of the release.json last taken: the release installed reads none.
    if (const auto kept = ReadKept(setup, disk); kept)
    {
        offer.Mirrors = kept->Mirrors;
        source.UseMirrors(offer.Mirrors);
    }
    else
    {
        SDL_Log("Updates: the change of sets comes from the release's host alone: %s", kept.error().c_str());
    }

    auto content =
        PlanContent(setup, disk, source, InstalledList(*installed), *installed, sets, setup.RunningBuild, goOn);

    if (!content)
    {
        return std::unexpected(content.error());
    }

    if (*content == nullptr)
    {
        return std::unexpected(std::string(NewerInstalledList));
    }

    offer.Content = std::move(*content);
    return offer;
}

std::expected<std::optional<MCInstalled::MCRecord>, std::string> MCContentUpdater::RecordPackages(
    const MCSetup& setup, MCUpdateDisk& disk, MCContentStage::MCSource& source)
{
    const std::unique_ptr<MCUpdateLock> staging = MCUpdateLock::Open(setup.GameFolder, MCUpdateLock::StagingLock);

    if (staging == nullptr || !staging->TryExclusive())
    {
        SDL_Log("Updates: another copy of the game is staging an update: the release's packages are read later");
        return std::nullopt;
    }

    auto installed = MCInstalled::Read(disk, setup.GameFolder);

    if (!installed)
    {
        return std::unexpected(installed.error());
    }

    if (installed->Release == 0)
    {
        return std::nullopt;
    }

    if (installed->PackagesKnown)
    {
        return std::move(*installed);
    }

    if (const auto waiting = MCContentSwap::Waiting(disk, setup.GameFolder); !waiting || *waiting)
    {
        if (!waiting)
        {
            return std::unexpected(waiting.error());
        }

        SDL_Log("Updates: an update waits for the next start: the release's packages are read after it");
        return std::nullopt;
    }

    const auto content = FetchList(setup, disk, source, InstalledList(*installed), setup.RunningBuild);

    if (!content)
    {
        return std::unexpected(content.error().Reason);
    }

    if (*content == nullptr)
    {
        return std::unexpected(std::string(NewerInstalledList));
    }

    installed->Packages = (*content)->List.Packages;
    installed->PackagesKnown = true;
    const std::filesystem::path path = setup.GameFolder / MCFileSystem::FromUtf8(MCInstalled::RecordPath);

    if (!WriteDurably(disk, setup.GameFolder, path, MCInstalled::Text(*installed)))
    {
        return std::unexpected(std::format("{} can't be written", MCFileSystem::ToUtf8(path)));
    }

    SDL_Log("Updates: release %llu's record names the %zu packages its list does (an earlier version installed it)",
            static_cast<unsigned long long>(installed->Release), installed->Packages.size());
    return std::move(*installed);
}

namespace
{
    /// <summary>A step run once everything the install needs from the host is in hand, before it plans.</summary>
    using MCBeforePlan = std::function<std::expected<void, std::string>()>;

    /// <summary>
    /// The first start's install (<see cref="MCContentUpdater::CheckInstall"/>): the release the copy takes and its list
    /// fetched and checked, then <paramref name="beforePlan"/> (none: nothing), then the plan from the files as they are,
    /// <paramref name="goOn"/> asked as it hashes and <paramref name="looked"/> told the bytes looked at.
    /// </summary>
    std::expected<MCOffer, MCFailure> CheckRelease(const MCSetup& setup, MCUpdateDisk& disk,
                                                   MCContentStage::MCSource& source, const MCBeforePlan& beforePlan,
                                                   const MCGoOn& goOn, const MCContentPlan::MCLooked& looked = {})
    {
        const auto had = MCInstalled::Read(disk, setup.GameFolder);

        if (!had)
        {
            return std::unexpected(OtherFailure(had.error()));
        }

        auto chosen = ReleaseFor(setup, disk, source, had->Release == 0);

        if (!chosen)
        {
            return std::unexpected(std::move(chosen.error()));
        }

        if (const auto writable = Writable(setup.GameFolder); !writable)
        {
            return std::unexpected(OtherFailure(writable.error()));
        }

        const MCReleaseFile::MCRelease& release = chosen->Release;

        // Never a release older than the one installed, checked before anything is given up (a repair's swap).
        if (std::string older = OlderProblem(release, *had); !older.empty())
        {
            return std::unexpected(OtherFailure(std::move(older)));
        }

        if (chosen->ByHand)
        {
            return std::unexpected(MCFailure{.Kind = MCFailureKind::NewerProgram,
                                             .Reason = "this version is too old for the game's files: download the "
                                                       "newest installer"});
        }

        // An older program that can be updated takes the files, with no game to play until they're in: their list's
        // own lowest program is all they need, and the update offered then brings the new one.
        const MCListRef list{
            .Hash = release.List, .Size = release.ListSize, .Release = release.Number, .Epoch = release.Epoch};
        auto content = FetchList(setup, disk, source, list, setup.RunningBuild);

        if (!content)
        {
            return std::unexpected(std::move(content.error()));
        }

        if (*content == nullptr)
        {
            return std::unexpected(MCFailure{.Kind = MCFailureKind::NewerProgram,
                                             .Reason = "the game's files are in a newer format than this version "
                                                       "reads: download the newest installer"});
        }

        if (beforePlan)
        {
            if (const auto done = beforePlan(); !done)
            {
                return std::unexpected(OtherFailure(done.error()));
            }
        }

        const auto installed = MCInstalled::Read(disk, setup.GameFolder);

        if (!installed)
        {
            return std::unexpected(OtherFailure(installed.error()));
        }

        if (const auto planned = PlanFor(setup, disk, **content, list, *installed,
                                         Wanted(setup, disk, *installed, MCFor::Downloading), goOn, looked);
            !planned)
        {
            return std::unexpected(OtherFailure(planned.error()));
        }

        MCOffer offer{.Release = release, .Mirrors = chosen->Kept.Mirrors};
        offer.Content = std::move(*content);
        return offer;
    }

    /// <summary>
    /// An install's progress, told on as it comes and kept, so asking whether to go on between its steps (planning,
    /// arming) tells it again as it was.
    /// </summary>
    class MCToldProgress
    {
    public:
        explicit MCToldProgress(const MCUpdateWork::MCProgressCallback& progress) : _Progress(progress) {}

        bool Tell(const MCUpdateWork::MCProgressReport& report)
        {
            _Report = report;
            return GoOn();
        }

        /// <summary>Whether to go on: once told to stop, never again (a report whose answer went unread included).</summary>
        bool GoOn()
        {
            _Stopped = _Stopped || (_Progress && !_Progress(_Report));
            return !_Stopped;
        }

    private:
        const MCUpdateWork::MCProgressCallback& _Progress;
        MCUpdateWork::MCProgressReport _Report;
        bool _Stopped = false;
    };

    /// <summary>
    /// The first start's install or a repair, under the staging lock: checked (<see cref="CheckRelease"/>), staged and
    /// armed; <paramref name="progress"/> asked whether to go on at each step, arming too (stopped, nothing is armed),
    /// and told the plan's look at the files already here (MCProgressReport::Planning) as well as the staging.
    /// </summary>
    std::expected<void, MCFailure> InstallRelease(const MCSetup& setup, MCUpdateDisk& disk,
                                                  MCContentStage::MCSource& source,
                                                  const MCUpdateWork::MCProgressCallback& progress,
                                                  const MCBeforePlan& beforePlan)
    {
        const std::unique_ptr<MCUpdateLock> staging = MCUpdateLock::Open(setup.GameFolder, MCUpdateLock::StagingLock);

        if (staging == nullptr || !staging->TryExclusive())
        {
            return std::unexpected(OtherFailure("another copy of the game is downloading it"));
        }

        MCToldProgress told(progress);
        // The plan's look at the files already here, told as the bar's progress until the staging's comes.
        const MCContentPlan::MCLooked looked = [&told](uint64_t bytes, uint64_t whole)
        { told.Tell({.Received = bytes, .Expected = whole, .Planning = true}); };
        auto offer = CheckRelease(setup, disk, source, beforePlan, [&told] { return told.GoOn(); }, looked);

        if (!offer)
        {
            return std::unexpected(std::move(offer.error()));
        }

        SDL_Log("Updates: installing release %llu (%llu bytes to download)",
                static_cast<unsigned long long>(offer->Release.Number),
                static_cast<unsigned long long>(offer->ContentBytes()));

        if (auto staged = MCContentUpdater::Stage(setup, disk, source, *offer,
                                                  [&told](const MCUpdateWork::MCProgressReport& report)
                                                  { return told.Tell(report); });
            !staged)
        {
            return staged;
        }

        if (!told.GoOn())
        {
            return std::unexpected(OtherFailure(std::string(MCSha256::StoppedError)));
        }

        if (auto armed = MCContentUpdater::Arm(setup, disk, *offer); !armed)
        {
            return std::unexpected(OtherFailure(std::move(armed.error())));
        }

        return {};
    }
}

std::expected<MCOffer, std::string> MCContentUpdater::CheckInstall(const MCSetup& setup, MCUpdateDisk& disk,
                                                                   MCContentStage::MCSource& source, const MCGoOn& goOn)
{
    auto offer = CheckRelease(setup, disk, source, {}, goOn);

    if (!offer)
    {
        return std::unexpected(std::move(offer.error().Reason));
    }

    return std::move(*offer);
}

std::expected<void, MCFailure> MCContentUpdater::Stage(const MCSetup& setup, MCUpdateDisk& disk,
                                                       MCContentStage::MCSource& source, const MCOffer& offer,
                                                       const MCUpdateWork::MCProgressCallback& progress)
{
    if (offer.Content == nullptr)
    {
        return {};
    }

    if (auto placed = MCUpdatePlace::Check(setup.GameFolder, offer.Content->Plan); !placed)
    {
        return std::unexpected(OtherFailure(std::move(placed.error())));
    }

    source.UseMirrors(offer.Mirrors);
    return MCContentStage::Stage(disk, source, setup.GameFolder, offer.Content->Plan, offer.Content->List, progress);
}

std::expected<void, MCFailure> MCContentUpdater::Install(const MCSetup& setup, MCUpdateDisk& disk,
                                                         MCContentStage::MCSource& source,
                                                         const MCUpdateWork::MCProgressCallback& progress)
{
    return InstallRelease(setup, disk, source, progress, {});
}

std::expected<void, MCFailure> MCContentUpdater::Repair(const MCSetup& setup, MCUpdateDisk& disk,
                                                        MCContentStage::MCSource& source,
                                                        const MCUpdateWork::MCProgressCallback& progress)
{
    // Given up only once the release and its list are in hand: offline, the update stopped partway stays as it is,
    // and TRY AGAIN can still finish it.
    return InstallRelease(setup, disk, source, progress,
                          [&] -> std::expected<void, std::string>
                          {
                              if (const auto given = MCContentSwap::Abandon(disk, setup.GameFolder); !given)
                              {
                                  return given;
                              }

                              SDL_Log("Updates: the update stopped partway is given up; the repair installs the "
                                      "release");
                              return {};
                          });
}

std::expected<void, std::string> MCContentUpdater::Arm(const MCSetup& setup, MCUpdateDisk& disk, const MCOffer& offer)
{
    if (offer.Content == nullptr)
    {
        // The program alone by itself: the content stays as it is, the new program's updater offering it.
        if (!offer.ProgramBuild || offer.Forced)
        {
            return {};
        }

        // The program alone (a list this game can't read): its first start fetches the release's content.
        return NoteDue(setup, disk, offer);
    }

    return MCContentStage::Arm(disk, setup.GameFolder, offer.Content->Plan);
}

std::expected<void, std::string> MCContentUpdater::NoteDue(const MCSetup& setup, MCUpdateDisk& disk,
                                                           const MCOffer& offer)
{
    // The list's own lowest program may not be known here; the build armed, the release's, takes its content.
    return MCInstalled::NoteDue(disk, setup.GameFolder,
                                {.Epoch = offer.Release.Epoch,
                                 .Release = offer.Release.Number,
                                 .LowestProgram = offer.ProgramBuild.value_or(setup.RunningBuild)});
}

namespace
{
    /// <summary>Keeps <paramref name="release"/> as the one the player skipped, with this build (0: none).</summary>
    std::expected<void, std::string> KeepSkipped(const MCContentUpdater::MCSetup& setup, MCUpdateDisk& disk,
                                                 uint64_t release)
    {
        auto kept = ReadKept(setup, disk);

        if (!kept)
        {
            return std::unexpected(kept.error());
        }

        const uint64_t by = release != 0 ? setup.RunningBuild : 0;

        if (kept->Skipped == release && kept->SkippedBy == by)
        {
            return {};
        }

        kept->Skipped = release;
        kept->SkippedBy = by;
        return WriteKept(setup, disk, *kept);
    }
}

std::expected<void, std::string> MCContentUpdater::Skip(const MCSetup& setup, MCUpdateDisk& disk, const MCOffer& offer)
{
    return KeepSkipped(setup, disk, offer.Release.Number);
}

std::expected<void, std::string> MCContentUpdater::ForgetSkip(const MCSetup& setup, MCUpdateDisk& disk)
{
    return KeepSkipped(setup, disk, 0);
}

MCContentUpdater::MCSets MCContentUpdater::SetsFound(const std::filesystem::path& gameFolder)
{
    MCSets sets = {std::string(MCContentList::GameSet)};
    // The HD pack's folder there means the copy has HD.
    const std::filesystem::path hd = gameFolder / MCFileSystem::FromUtf8(MCContentList::HdFolder);
    std::error_code error;

    if (std::filesystem::is_directory(hd, error) && !std::filesystem::is_symlink(hd, error))
    {
        sets.emplace(MCContentList::HdSet);
    }

    return sets;
}

std::optional<MCContentUpdater::MCChoice> MCContentUpdater::Choice(MCUpdateDisk& disk,
                                                                   const std::filesystem::path& gameFolder)
{
    const auto choice = MCUpdateJson::ReadFile(
        disk, ChosenPath(gameFolder),
        [](std::string_view text)
        {
            return MCUpdateJson::Read(ChosenFile,
                                      [&]
                                      {
                                          const MCUpdateJson::MCJson json = MCUpdateJson::Object(text);
                                          const std::vector<std::string> chosen = MCUpdateJson::Strings(json, SetsKey);
                                          MCChoice read{.Sets = MCSets(chosen.begin(), chosen.end())};
                                          read.Sets.emplace(MCContentList::GameSet);
                                          const std::string picked =
                                              MCUpdateJson::TextOr(json, PickedKey, MachinePicked);

                                          if (picked != MachinePicked && picked != PlayerPicked)
                                          {
                                              MCUpdateJson::Fail(R"("{}" is "{}" ("{}" or "{}"))", PickedKey, picked,
                                                                 MachinePicked, PlayerPicked);
                                          }

                                          read.Picked = picked == PlayerPicked ? MCPicked::Player : MCPicked::Machine;

                                          if (json.contains(RemovedKey))
                                          {
                                              const std::vector<std::string> removed =
                                                  MCUpdateJson::Strings(json, RemovedKey);
                                              read.Removed = MCPackageIds(removed.begin(), removed.end());
                                          }

                                          const auto begun = json.find(BegunKey);
                                          read.Begun = begun != json.end() && *begun == true;
                                          return read;
                                      });
        });

    if (!choice)
    {
        SDL_Log("Updates: the sets chosen can't be read (%s): the copy keeps those it has", choice.error().c_str());
        return std::nullopt;
    }

    return *choice;
}

std::optional<MCContentUpdater::MCSets> MCContentUpdater::Chosen(MCUpdateDisk& disk,
                                                                 const std::filesystem::path& gameFolder)
{
    std::optional<MCChoice> choice = Choice(disk, gameFolder);
    return choice ? std::optional(std::move(choice->Sets)) : std::nullopt;
}

namespace
{
    /// <summary>Writes <paramref name="choice"/>, the game's data added, as the copy's (MCContentUpdater::ChosenFile).</summary>
    std::expected<void, std::string> KeepChoice(MCUpdateDisk& disk, const std::filesystem::path& gameFolder,
                                                MCChoice choice)
    {
        choice.Sets.emplace(MCContentList::GameSet);
        const std::filesystem::path path = ChosenPath(gameFolder);
        MCUpdateJson::MCJson json{{FormatKey, ChosenFormat},
                                  {SetsKey, choice.Sets},
                                  {PickedKey, choice.Picked == MCPicked::Player ? PlayerPicked : MachinePicked}};

        // Port-only (Redux HD): written only when the player took a package out (a game before reads past it).
        if (!choice.Removed.empty())
        {
            json[std::string(RemovedKey)] = choice.Removed;
        }

        if (choice.Begun)
        {
            json[std::string(BegunKey)] = true;
        }

        const std::string text = json.dump();

        if (!WriteDurably(disk, gameFolder, path, text))
        {
            return std::unexpected(std::format("{} can't be written", MCFileSystem::ToUtf8(path)));
        }

        return {};
    }
}

std::expected<void, std::string> MCContentUpdater::Choose(MCUpdateDisk& disk, const std::filesystem::path& gameFolder,
                                                          const MCSets& sets, MCPicked picked,
                                                          MCOptionalRef<const MCPackageIds> removed)
{
    const MCChoice kept = Choice(disk, gameFolder).value_or(MCChoice{});
    return KeepChoice(
        disk, gameFolder,
        {.Sets = sets, .Picked = picked, .Removed = removed ? removed->get() : kept.Removed, .Begun = kept.Begun});
}

bool MCContentUpdater::Takes2x(const MCMachine& machine)
{
    return (machine.MemoryBytes != 0 && machine.MemoryBytes < FullArtMemory) ||
           (machine.CardBytes && *machine.CardBytes < FullArtCard) || !machine.SamplesBc7;
}

namespace
{
    /// <summary>
    /// The fan campaigns' sets in <paramref name="sets"/>, settled for <paramref name="purpose"/>: a download (an
    /// update, a first install, a repair) keeps only the add-on packages the copy has, <paramref name="installed"/>
    /// recording them: one got comes by its own change of sets, never with an update (SPEC-campaigns.md's GET: it
    /// downloads at once, an update shown offered again once it's in). The definitive packages the release installed
    /// lists come but for those the player took out (<paramref name="removed"/>), none over a package the copy won't
    /// have, and each package's HD and the shared HD with HD (<see cref="SettlePackages"/>).
    /// </summary>
    void SettleCampaigns(MCSets& sets, const MCInstalled::MCRecord& installed, MCFor purpose,
                         const MCContentUpdater::MCPackageIds& removed)
    {
        if (purpose == MCFor::Downloading)
        {
            std::erase_if(sets, [&](const std::string& set)
                          { return MCContentList::CampaignOf(set).has_value() && !installed.Sets.contains(set); });
        }

        SettlePackages(sets, installed.Packages, removed);
    }

    /// <summary>
    /// The sets <see cref="MCContentUpdater::Wanted"/> gives, but for the fan campaigns' (<see cref="SettleCampaigns"/>):
    /// the HD pack's and its art's size.
    /// </summary>
    MCSets HdWanted(const MCSetup& setup, const std::optional<MCChoice>& chosen, const MCInstalled::MCRecord& installed,
                    MCFor purpose)
    {
        MCChoice choice =
            chosen.value_or(MCChoice{.Sets = installed.Sets.empty() ? SetsFound(setup.GameFolder) : installed.Sets});
        MCSets& sets = choice.Sets;
        sets.emplace(MCContentList::GameSet);

        if (sets.contains(MCContentList::Hd2xSet))
        {
            sets.emplace(MCContentList::HdSet);
        }

        if (!sets.contains(MCContentList::HdSet))
        {
            sets.erase(std::string(MCContentList::Hd2xSet));
            return sets;
        }

        if (choice.Picked == MCPicked::Player)
        {
            return sets;
        }

        // The machine's size: a download of HD takes the machine's default; a copy keeping its sets keeps the size it has.
        const bool hasHd = installed.Sets.contains(MCContentList::HdSet);
        const bool twoX = purpose == MCFor::Downloading || !hasHd ? Takes2x(setup.Machine)
                                                                  : installed.Sets.contains(MCContentList::Hd2xSet);

        if (twoX)
        {
            sets.emplace(MCContentList::Hd2xSet);
        }
        else
        {
            sets.erase(std::string(MCContentList::Hd2xSet));
        }

        return sets;
    }
}

MCContentUpdater::MCSets MCContentUpdater::WithCampaignsHd(MCSets sets, const MCInstalled::MCRecord& installed)
{
    SettleCampaignsHd(sets, installed.Packages);
    return sets;
}

MCContentUpdater::MCSets MCContentUpdater::Wanted(const MCSetup& setup, MCUpdateDisk& disk,
                                                  const MCInstalled::MCRecord& installed, MCFor purpose)
{
    const std::optional<MCChoice> choice = Choice(disk, setup.GameFolder);
    MCSets sets = HdWanted(setup, choice, installed, purpose);
    SettleCampaigns(sets, installed, purpose, choice ? choice->Removed : MCPackageIds{});
    return sets;
}

std::expected<void, std::string> MCContentUpdater::ChooseWithoutHd(const MCSetup& setup, MCUpdateDisk& disk,
                                                                   const MCInstalled::MCRecord& installed)
{
    MCSets sets = Wanted(setup, disk, installed);
    sets.erase(std::string(MCContentList::HdSet));
    sets.erase(std::string(MCContentList::Hd2xSet));
    return Choose(disk, setup.GameFolder, WithCampaignsHd(std::move(sets), installed));
}

bool MCContentUpdater::AwaitsInstall(MCUpdateDisk& disk, const std::filesystem::path& gameFolder)
{
    if (!disk.Stat(ChosenPath(gameFolder)).Exists)
    {
        return false;
    }

    const auto installed = MCInstalled::Read(disk, gameFolder);

    if (!installed)
    {
        SDL_Log("Updates: %s", installed.error().c_str());
        return false;
    }

    return installed->Release == 0;
}

std::expected<void, std::string> MCContentUpdater::BeginInstall(MCUpdateDisk& disk,
                                                                const std::filesystem::path& gameFolder)
{
    return KeepChoice(disk, gameFolder, {.Begun = true});
}

bool MCContentUpdater::InstallBegun(MCUpdateDisk& disk, const std::filesystem::path& gameFolder)
{
    return Choice(disk, gameFolder).value_or(MCChoice{}).Begun;
}

MCContentUpdater::MCSetupInstall MCContentUpdater::SetupInstallOf(MCUpdateDisk& disk,
                                                                  const std::filesystem::path& gameFolder)
{
    const std::array<std::filesystem::path, 2> keptBy = {ChosenPath(gameFolder),
                                                         gameFolder / MCFileSystem::FromUtf8(MCInstalled::RecordPath)};

    for (const std::filesystem::path& path : keptBy)
    {
        const MCUpdateDisk::MCStat stat = disk.Stat(path);

        // What can't be looked at may be there: kept, so nothing is offered over it.
        if (!stat.Error.empty())
        {
            SDL_Log("Updates: %s", stat.Error.c_str());
            return MCSetupInstall::Kept;
        }

        // A file, as the setup's FileExists takes it.
        if (stat.Exists && !stat.Folder)
        {
            return MCSetupInstall::Kept;
        }
    }

    const MCUpdateDisk::MCStat record = disk.Stat(gameFolder / MCFileSystem::FromUtf8(MCProgramSwap::SetupFile));
    return record.Exists && !record.Folder ? MCSetupInstall::Unasked : MCSetupInstall::None;
}

std::expected<void, std::string> MCContentUpdater::Writable(const std::filesystem::path& gameFolder)
{
    const std::filesystem::path update = gameFolder / MCFileSystem::FromUtf8(MCContentSwap::UpdateFolder);
    std::error_code error;
    std::filesystem::create_directories(update, error);

    for (const std::filesystem::path& folder : {gameFolder, update})
    {
        const std::filesystem::path probe = folder / MCFileSystem::FromUtf8(WriteProbe);
        bool written = false;

        {
            std::ofstream out(probe, std::ios::binary | std::ios::trunc);
            written = static_cast<bool>(out);
        }

        std::filesystem::remove(probe, error);

        if (!written)
        {
            return std::unexpected(std::format("this account can't write to {}", MCFileSystem::ToUtf8(folder)));
        }
    }

    return {};
}
