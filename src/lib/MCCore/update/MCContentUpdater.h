#pragma once

#include "lib/MCOptionalRef.h"
#include "update/MCContentList.h"
#include "update/MCContentPlan.h"
#include "update/MCContentStage.h"
#include "update/MCProgramSwap.h"
#include "update/MCReleaseFile.h"
#include "update/MCReleaseHosts.h"

class MCUpdateDisk;

/// <summary>
/// Port-only: the game's own updater, an update's content half (SPEC-install-and-updates.md's Releases and Applying an
/// update), worked off the main thread by main/MCUpdater. The check reads the key list and <c>release.json</c> from the
/// release's host (GitHub's latest release where that doesn't answer: MCHttpSource::Make) and takes them only when
/// signed as they must be and no older than those read before (the user folder's <c>update.json</c>, which also keeps
/// the copy's rollout number, the release the player skipped and release.json's mirrors); then it picks this copy's
/// release and plans its content. The lists and staging come from the host and its mirrors (update/MCHttpSource.h).
/// Staging fetches the content; arming it, once the program's half is in too, has the next start swap it in.
/// </summary>
namespace MCContentUpdater
{
    /// <summary>The hosted files' names, as the release script lays them out.</summary>
    constexpr std::string_view KeyListName = MCReleaseHosts::KeyListName;
    constexpr std::string_view ReleasesName = MCReleaseHosts::ReleasesName;
    constexpr std::string_view ListsFolder = "lists";

    /// <summary>
    /// The content lists fetched, kept in the game folder by their names on the host (each checked against its name
    /// when read): the installed release's, so a change of sets plans offline, and the newest fetched, so a check while
    /// an update waits doesn't fetch it again.
    /// </summary>
    constexpr std::string_view KeptListsFolder = MCContentList::InUpdateFolder<"lists">;

    /// <summary>The most a signed file (the key list, <c>release.json</c>) and a content list may hold.</summary>
    constexpr size_t MostSignedBytes = 1 << 20;
    constexpr size_t MostListBytes = 64 << 20;

    /// <summary>
    /// The sets the player chose, in the game folder: the installer's answer (whether HD was ticked, and the full HD art
    /// or the 2x art), then HD OPTIONS'. JSON: <c>{"format": 1, "sets": ["game", "hd", "hd2x"], "picked": "machine"}</c>.
    /// The copy plans for these; without the file, for the sets its record has. <c>picked</c> says who chose the HD
    /// art's size (<see cref="MCPicked"/>); a file without it (every one before release 9) is the machine's. Port-only
    /// (Redux HD): <c>"removed": ["dh42"]</c>, the fan campaigns' packages the player took out (<see cref="MCChoice"/>).
    /// </summary>
    constexpr std::string_view ChosenFile = MCContentList::InUpdateFolder<"sets.json">;

    using MCSets = std::set<std::string, std::less<>>;
    /// <summary>Port-only (Redux HD): fan campaigns' packages by id (<see cref="MCChoice::Removed"/>).</summary>
    using MCPackageIds = std::set<std::string, std::less<>>;

    /// <summary>
    /// The machine, for the HD art it takes by default (SPEC-memory.md's The 2x set): the 2x art with memory under 12
    /// GB, a card of its own under 4 GB, or a GPU that can't sample BC7 (<see cref="Takes2x"/>).
    /// </summary>
    struct MCMachine
    {
        /// <summary>Its memory (0: not known, which counts as enough).</summary>
        uint64_t MemoryBytes = 0;
        /// <summary>The memory of its card, one of its own (none: the GPU shares the machine's memory, or not known).</summary>
        std::optional<uint64_t> CardBytes;
        /// <summary>Whether its GPU samples BC7 (taken as so until the GPU says otherwise).</summary>
        bool SamplesBc7 = true;

        bool operator==(const MCMachine&) const = default;
    };

    /// <summary>
    /// The least memory, and the least memory of a card of its own, for the full HD art. 11.5 GiB: a 12 GB machine that
    /// reports a little less (what the firmware or a GPU keeps) counts as 12.
    /// </summary>
    constexpr uint64_t FullArtMemory = uint64_t{11776} << 20;
    /// <summary>3.5 GiB: a 4 GB card that reports a little less counts as 4.</summary>
    constexpr uint64_t FullArtCard = uint64_t{3584} << 20;

    /// <summary>Whether <paramref name="machine"/>'s default HD art is the 2x set.</summary>
    bool Takes2x(const MCMachine& machine);

    /// <summary>Who chose the HD art's size, full or 2x (<see cref="ChosenFile"/>'s <c>picked</c>).</summary>
    enum class MCPicked : uint8_t
    {
        /// <summary>
        /// The machine's default was taken: every download of HD takes the machine's (<see cref="MCSetup::Machine"/>):
        /// the first install, an update and HD OPTIONS' GET; otherwise the copy keeps the size it has.
        /// </summary>
        Machine,
        /// <summary>The player chose it: it stays as chosen.</summary>
        Player,
    };

    /// <summary>The sets chosen, and who chose the HD art's size.</summary>
    struct MCChoice
    {
        MCSets Sets;
        MCPicked Picked = MCPicked::Machine;
        /// <summary>
        /// Port-only (Redux HD): the packages the player took out (REMOVE), which no release puts back where they're
        /// definitive (MCContentList::MCPackage::Definitive); GET takes one off. REMOVE of a base puts the packages over
        /// it that it takes out here too, and GET of it takes them off (main/MCUpdater.h's RemoveCampaign, GetCampaign).
        /// </summary>
        MCPackageIds Removed;
        /// <summary>
        /// Linux, which has no setup: the player began the game's download here (<see cref="BeginInstall"/>), so a first
        /// install may go in. An HD choice alone, kept in a copy of the player's own, never says so.
        /// </summary>
        bool Begun = false;

        bool operator==(const MCChoice&) const = default;
    };

    /// <summary>What the sets wanted are for (<see cref="Wanted"/>).</summary>
    enum class MCFor : uint8_t
    {
        /// <summary>The sets the copy keeps: a size the machine picked stays as installed.</summary>
        Keeping,
        /// <summary>A download of HD (an update, a first install): a size the machine picked is the machine's now.</summary>
        Downloading,
    };

    /// <summary>
    /// Asked as a check plans (hashing the copy's files, which on a first plan may read gigabytes): false to stop, which
    /// ends the check with MCSha256::StoppedError. None: never stops.
    /// </summary>
    using MCGoOn = std::function<bool()>;

    /// <summary>The copy and the build running.</summary>
    struct MCSetup
    {
        /// <summary>The game folder the content goes in, and the user folder (<c>update.json</c>).</summary>
        std::filesystem::path GameFolder;
        std::filesystem::path UserFolder;
        /// <summary>The root keys the build carries: the key list must be signed by one.</summary>
        std::vector<MCSignedFile::MCPublicKey> RootKeys;
        /// <summary>The lowest key list issue the build takes, even with no issue kept (a fresh install).</summary>
        uint64_t LowestKeyListIssue = 0;
        /// <summary>This platform's name in <c>release.json</c> ("mac", "windows").</summary>
        std::string Platform;
        /// <summary>The build running, and its version as shown ("0.2.1 (525)").</summary>
        uint64_t RunningBuild = 0;
        std::string RunningVersion;
        /// <summary>
        /// The machine, whose default HD art (<see cref="Takes2x"/>) is taken wherever the player hasn't picked the
        /// size (<see cref="MCPicked"/>).
        /// </summary>
        MCMachine Machine;
        /// <summary>
        /// Windows: whether the setup installed the copy, as the program's backend asks it (MCSetupBackend::MCPlatform's
        /// SetupOwns), so the download offered is the one it fetches. None: the setup's.
        /// </summary>
        MCProgramSwap::MCSetupOwns SetupOwns;
        /// <summary>
        /// Whether the copy can install a release's program: the game's updater has its backend (main/MCUpdater.h, which
        /// says so). Without one, a release with a newer program is the player's to download (<see cref="MCOffer::ByHand"/>).
        /// </summary>
        bool InstallsProgram = true;
    };

    /// <summary>A release's content planned for the copy: the list, and the plan, which points into it.</summary>
    struct MCContent
    {
        MCContentList::MCList List;
        MCContentPlan::MCPlan Plan;
    };

    /// <summary>An update for the copy.</summary>
    struct MCOffer
    {
        MCReleaseFile::MCRelease Release;
        /// <summary>The program's build to install, when the release's is newer than the one running, and its size.</summary>
        std::optional<uint64_t> ProgramBuild;
        uint64_t ProgramBytes = 0;
        /// <summary>The build the release's files are for (MCReleaseFile::ProgramFor; 0: it names no program).</summary>
        uint64_t ReleaseBuild = 0;
        /// <summary>
        /// The release has a newer program that this copy can't install (none for this system, a Mac's with no signature,
        /// or no updater to install it): nothing of the release goes in, as its files are for that program, and the player
        /// downloads it by hand (MCReleaseHosts::DownloadPage). No program and no content.
        /// </summary>
        bool ByHand = false;
        /// <summary>
        /// By hand, and the program running is below release.json's lowest release a copy may stay on: it can't be
        /// skipped.
        /// </summary>
        bool RequiredByHand = false;
        /// <summary>
        /// An update armed at an earlier start whose setup still waits for one of the player's own
        /// (MCSetupBackend::Waiting): nothing to fetch or ask, no content, only said, as nothing else would. By the version
        /// armed, whatever the host has since, with no notes; armed with none kept, only while its release is the one out.
        /// </summary>
        bool SetupWaits = false;
        /// <summary>The content (none: a list in a format this game can't read, so the program comes alone).</summary>
        std::shared_ptr<const MCContent> Content;
        /// <summary>
        /// The mirrors its content may come from besides the release's host (release.json's, kept in
        /// <c>update.json</c> for a change of sets), handed to the source that stages it (MCSource::UseMirrors).
        /// </summary>
        std::vector<std::string> Mirrors;
        /// <summary>
        /// The program running is below release.json's lowest release a copy may stay on: the program comes by itself
        /// and alone (no content, and armed without noting the content due), and the player isn't asked.
        /// </summary>
        bool Forced = false;
        /// <summary>
        /// Its content is due (MCInstalled::DueFor): the art a program installed alone came for, or the files a program
        /// went in without; its release or a later one. It downloads by itself, skipped or not, planned as any download
        /// (the machine's HD art where the player didn't pick its size), and the player isn't asked
        /// (SPEC-install-and-updates.md's Forced art).
        /// </summary>
        bool Due = false;
        /// <summary>Due, and its release is a later one than the art's: a release of its own besides the art.</summary>
        bool Later = false;
        /// <summary>Due, and it changes the HD pack's files: until it's in, the game shows the old art.</summary>
        bool DueArt = false;

        /// <summary>What the content downloads.</summary>
        uint64_t ContentBytes() const;

        /// <summary>
        /// Whether it can go in unasked: no program, and the content changes no file (the record catches up with the
        /// release, as for a copy whose files are already the release's).
        /// </summary>
        bool Quiet() const;

        /// <summary>
        /// The version as shown: the release's, with the build the copy has once it's in ("0.2.2 (480)"), but only when
        /// that build is the release's: a program of another version (someone's own newer build) keeps its own number,
        /// and one downloaded by hand has none yet.
        /// </summary>
        std::string ShownVersion(uint64_t runningBuild) const;
    };

    /// <summary>
    /// Looks for an update for the copy <paramref name="setup"/> describes on <paramref name="source"/>, keeping what
    /// it read in <c>update.json</c>. Its content is planned for the sets the copy is to have (<see cref="Wanted"/>),
    /// <paramref name="goOn"/> asked as it hashes.
    /// </summary>
    /// <returns>
    /// The update; none when nothing's newer, the player skipped it (its files are offered all the same once its program
    /// is in, unless they skipped them with that in already), or an update already waits for the next start; or why
    /// there's none (the files refused, the host out of reach, a game folder this account can't write). Below
    /// release.json's lowest release a copy may stay on, the program alone, forced (<see cref="MCOffer::Forced"/>),
    /// skipped or not; the art a program installed alone came for, forced too (<see cref="MCOffer::Due"/>), skipped
    /// or not. A release whose newer program this copy can't install is one to download by hand
    /// (<see cref="MCOffer::ByHand"/>), whatever the copy's files are; one still rolling out gives way to the release every
    /// copy takes, as the download page may not have it yet. While an update armed waits for the next start there's none,
    /// but one whose setup waits is said (<see cref="MCOffer::SetupWaits"/>).
    /// </returns>
    std::expected<std::optional<MCOffer>, std::string> Check(const MCSetup& setup, MCUpdateDisk& disk,
                                                             MCContentStage::MCSource& source, const MCGoOn& goOn = {});

    /// <summary>
    /// The change of sets the player chose (HD OPTIONS getting or removing HD), planned against the release the copy
    /// has installed, so nothing else changes. Sets taken out alone are planned from the record (MCContentPlan::Removal),
    /// offline; a set added, from the release's list, read by the hash the record keeps (kept, else fetched).
    /// <paramref name="goOn"/> is asked as it hashes.
    /// </summary>
    /// <returns>
    /// The change (no program); none when the copy has the sets chosen, or an update already waits for the next start;
    /// or why there's none (no release installed yet; adding, the list neither kept nor hosted, the host out of reach).
    /// </returns>
    std::expected<std::optional<MCOffer>, std::string> CheckSets(const MCSetup& setup, MCUpdateDisk& disk,
                                                                 MCContentStage::MCSource& source,
                                                                 const MCGoOn& goOn = {});

    /// <summary>
    /// Port-only (Redux HD): a record that doesn't know its release's packages (MCInstalled::MCRecord::PackagesKnown:
    /// 0.8.2 updating to a release with them, or installing one at its first start) given those the release's list
    /// names, the list kept or fetched from <paramref name="source"/> as a change of sets reads it, and written. The
    /// copy's files stay as they are: the definitive packages then come by a change of sets (<see cref="Wanted"/>), but
    /// for those the player took out. Under the staging lock, and not while an update waits for the next start (its swap
    /// writes a record of its own).
    /// </summary>
    /// <returns>
    /// The record, knowing its packages (written now, or by another copy before); none when it can't yet without
    /// failing (no release installed, another copy staging, an update waiting); or why not (the list neither kept nor
    /// hosted, the host out of reach, the record not written).
    /// </returns>
    std::expected<std::optional<MCInstalled::MCRecord>, std::string> RecordPackages(const MCSetup& setup,
                                                                                    MCUpdateDisk& disk,
                                                                                    MCContentStage::MCSource& source);

    /// <summary>
    /// The first start's install (<see cref="AwaitsInstall"/>): the release the copy takes, planned for the sets chosen,
    /// for the program running (the content must not need a newer one); <paramref name="goOn"/> asked as it hashes. An
    /// older program takes it too, as there's no game to play without it, and the update it then offers brings the new
    /// one; but not a release whose program the copy can't install (<see cref="MCOffer::ByHand"/>): that needs a newer one.
    /// </summary>
    /// <returns>The install, its content always planned; or why there's none.</returns>
    std::expected<MCOffer, std::string> CheckInstall(const MCSetup& setup, MCUpdateDisk& disk,
                                                     MCContentStage::MCSource& source, const MCGoOn& goOn = {});

    /// <summary>
    /// Stages <paramref name="offer"/>'s content from <paramref name="source"/> (MCContentStage::Stage), not yet armed.
    /// </summary>
    std::expected<void, MCUpdateWork::MCFailure> Stage(const MCSetup& setup, MCUpdateDisk& disk,
                                                       MCContentStage::MCSource& source, const MCOffer& offer,
                                                       const MCUpdateWork::MCProgressCallback& progress);

    /// <summary>
    /// The first start's install whole (<see cref="AwaitsInstall"/>), under the staging lock: checked
    /// (<see cref="CheckInstall"/>), staged and armed, so the swap that follows puts the content in place.
    /// <paramref name="progress"/> gets the bytes downloaded so far and expected, and returns false to stop; it's asked
    /// too while the files are hashed and before arming, told the bytes as they were.
    /// </summary>
    /// <returns>
    /// Nothing, or what failed, of its kind: the host out of reach (Unreachable), a full disk (DiskFull), content that
    /// needs a newer program (NewerProgram), another copy downloading it, stopped (Other). Stopped, nothing is armed.
    /// </returns>
    std::expected<void, MCUpdateWork::MCFailure> Install(const MCSetup& setup, MCUpdateDisk& disk,
                                                         MCContentStage::MCSource& source,
                                                         const MCUpdateWork::MCProgressCallback& progress);

    /// <summary>
    /// The recovery screen's REPAIR, under the game's lock held exclusive: the release is installed as at the first
    /// start (<see cref="Install"/>), planned from the files as they are, so the swap that follows makes every listed
    /// file the release's. The update stopped partway is given up (MCContentSwap::Abandon) only once the release and its
    /// list are fetched and checked: offline, it stays as it was.
    /// </summary>
    /// <returns>Nothing, or what failed, of its kind (as <see cref="Install"/>'s).</returns>
    std::expected<void, MCUpdateWork::MCFailure> Repair(const MCSetup& setup, MCUpdateDisk& disk,
                                                        MCContentStage::MCSource& source,
                                                        const MCUpdateWork::MCProgressCallback& progress);

    /// <summary>Arms <paramref name="offer"/>'s staged content: the next start swaps it in.</summary>
    std::expected<void, std::string> Arm(const MCSetup& setup, MCUpdateDisk& disk, const MCOffer& offer);

    /// <summary>
    /// Notes <paramref name="offer"/>'s content due with its program (MCInstalled::NoteDue): once that runs without it, the
    /// check brings it by itself (<see cref="MCOffer::Due"/>). The content's swap clears the note.
    /// </summary>
    std::expected<void, std::string> NoteDue(const MCSetup& setup, MCUpdateDisk& disk, const MCOffer& offer);

    /// <summary>The player skipped <paramref name="offer"/>: its release isn't offered again (a higher one is).</summary>
    std::expected<void, std::string> Skip(const MCSetup& setup, MCUpdateDisk& disk, const MCOffer& offer);

    /// <summary>The player asks for an update: the release they skipped, if any, is offered again.</summary>
    std::expected<void, std::string> ForgetSkip(const MCSetup& setup, MCUpdateDisk& disk);

    /// <summary>The sets a copy with no record has: the game's data, and HD when its folder is in the game folder.</summary>
    MCSets SetsFound(const std::filesystem::path& gameFolder);

    /// <summary>
    /// The sets the player chose (<see cref="ChosenFile"/>), the game's data always among them, and who chose the HD
    /// art's size; none without the file, or when it can't be read (logged).
    /// </summary>
    std::optional<MCChoice> Choice(MCUpdateDisk& disk, const std::filesystem::path& gameFolder);

    /// <summary>The sets the player chose (<see cref="Choice"/>'s).</summary>
    std::optional<MCSets> Chosen(MCUpdateDisk& disk, const std::filesystem::path& gameFolder);

    /// <summary>
    /// Keeps <paramref name="sets"/> (the game's data added) as the sets the player chose, the HD art's size chosen by
    /// <paramref name="picked"/>, and the packages taken out (<paramref name="removed"/>; none: those kept already). A
    /// download begun stays begun.
    /// </summary>
    std::expected<void, std::string> Choose(MCUpdateDisk& disk, const std::filesystem::path& gameFolder,
                                            const MCSets& sets, MCPicked picked = MCPicked::Machine,
                                            MCOptionalRef<const MCPackageIds> removed = std::nullopt);

    /// <summary>
    /// The sets the copy <paramref name="setup"/> describes is to have, for <paramref name="purpose"/>: those chosen,
    /// else those <paramref name="installed"/> records, else those found; the game's data always, the 2x set only with
    /// HD (and HD with it). Where the machine picked the HD art's size, a download takes the machine's
    /// (<see cref="MCSetup::Machine"/>), and a copy keeping its sets the size it has (the machine's when it has no HD).
    /// Port-only (Redux HD): the definitive packages the release installed lists, but those the player took out; a
    /// download plans those of the release it takes too. A package over others (MCContentList::MCPackage::Over) only
    /// with every one of them.
    /// </summary>
    MCSets Wanted(const MCSetup& setup, MCUpdateDisk& disk, const MCInstalled::MCRecord& installed,
                  MCFor purpose = MCFor::Keeping);

    /// <summary>
    /// Keeps the sets the copy is to have (<see cref="Wanted"/>) but the HD pack, with its art's size: one the copy, whose
    /// record is <paramref name="installed"/>, doesn't have and has no room for. A GET later takes the machine's size.
    /// </summary>
    std::expected<void, std::string> ChooseWithoutHd(const MCSetup& setup, MCUpdateDisk& disk,
                                                     const MCInstalled::MCRecord& installed);

    /// <summary>
    /// Port-only (Redux HD): <paramref name="sets"/> with the fan campaigns' HD sets as <see cref="Wanted"/> settles them
    /// for a copy keeping its release (<paramref name="installed"/>): each package's HD, and the shared HD the packages
    /// need, with HD alone. The packages are <paramref name="sets"/>' own (no definitive one added).
    /// </summary>
    MCSets WithCampaignsHd(MCSets sets, const MCInstalled::MCRecord& installed);

    /// <summary>
    /// Whether the copy awaits its first install: an installer left its answer (<see cref="ChosenFile"/>), and no
    /// content is recorded installed yet. The game then gets the content before anything opens.
    /// </summary>
    bool AwaitsInstall(MCUpdateDisk& disk, const std::filesystem::path& gameFolder);

    /// <summary>
    /// Linux: marks the game's download as begun in <paramref name="gameFolder"/>, which the player chose for it, with the
    /// game's data alone chosen; the start then gets it as a first install.
    /// </summary>
    std::expected<void, std::string> BeginInstall(MCUpdateDisk& disk, const std::filesystem::path& gameFolder);

    /// <summary>Whether the game's download was begun there (<see cref="MCChoice::Begun"/>).</summary>
    bool InstallBegun(MCUpdateDisk& disk, const std::filesystem::path& gameFolder);

    /// <summary>
    /// Port-only (Redux HD): what a folder holds of a setup's install, by the files the Windows setup and the game both
    /// read. The setup's script follows the same rule (MechCommanderRedux.iss' HoldsInstall and HoldsSetupRecord;
    /// SPEC-install-and-updates.md's "Installed before").
    /// </summary>
    enum class MCSetupInstall
    {
        /// <summary>Nothing of one: no answers, no content, no setup's record (deleted, emptied, never installed).</summary>
        None,
        /// <summary>The setup's record alone (MCProgramSwap::SetupFile): the setup ran, its questions not answered.</summary>
        Unasked,
        /// <summary>
        /// The player's answers (<see cref="ChosenFile"/>) or the content the game installed (MCInstalled::RecordPath),
        /// the program there or not (an antivirus may have taken it): the setup updates it in place.
        /// </summary>
        Kept,
    };

    /// <summary>
    /// What <paramref name="gameFolder"/> holds of a setup's install (<see cref="MCSetupInstall"/>), files only (as the
    /// setup's FileExists). Kept when a file that would keep it can't be looked at.
    /// </summary>
    MCSetupInstall SetupInstallOf(MCUpdateDisk& disk, const std::filesystem::path& gameFolder);

    /// <summary>Whether this account can write the game folder and its update folder (another account's can't).</summary>
    std::expected<void, std::string> Writable(const std::filesystem::path& gameFolder);
}
