#pragma once

// Port-only (SPEC-menus.md, "Main menu", SOLO MISSIONS; SPEC-campaigns.md, "Its solo missions"): the single missions
// SOLO MISSIONS lists, where each comes from: MechCommander Gold's three, each fan campaign's package's own (its
// data/savegame's .sol files, read without playing it: MCFanCampaign::MCReader), then the player's own (any other .sol in
// the release's data or the user folder). A copy two packages carry shows once, under the first in CAMPAIGNS' order, or
// under the base it comes from when that first one is a package over it (you, 6 Dec: "list them under Prometheus"):
// copies are told by their content (the .sol, its campaign file, its mission file, its briefing, its script and the
// files it includes). The packages are read off the game's thread (Look), each once a version: read again only once its
// campaign.json changes; the release's own first, then each package, each taken in as its read ends (SOLO MISSIONS shows
// at once, each package's missions joining it as read). The wins (WON and the day) are kept in the user folder, by a
// mission's content and by its file in its package, so a package's update or another package carrying it keeps them.

#include "logistics/MCSaves.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

class MCSoloMissions
{
public:
    /// <summary>Where a list of single missions comes from.</summary>
    enum class MCFrom : uint8_t
    {
        /// <summary>MechCommander Gold's three (ACEHUNT, PAREDUX, THEGUNS).</summary>
        Gold,
        /// <summary>A fan campaign's package's own.</summary>
        Package,
        /// <summary>The player's own: any other in the release's data or the user folder.</summary>
        Yours,
    };

    /// <summary>A single mission as read, and its content's key.</summary>
    struct MCMission
    {
        MCSaves::MCSolo Solo;
        /// <summary>Its content's XXH3: the same for two packages' copies of it.</summary>
        uint64_t Key = 0;
        /// <summary>The other packages that carry a copy of it, which isn't listed again under them (their wins are its).</summary>
        std::vector<std::string> AlsoIn;
        /// <summary>
        /// The game paths of its script and the files that includes, as its key read them (a missing one too): stamped
        /// with its other files, so a script added, changed or taken away reads it again (its row's NoScript with it).
        /// </summary>
        std::vector<std::string> Scripts;
    };

    /// <summary>A source's missions, in their files' order (a series stays together), copies listed before left out.</summary>
    struct MCSource
    {
        MCFrom From = MCFrom::Gold;
        /// <summary>Its package (MCFrom::Package's); none for the others.</summary>
        std::optional<std::string> Package;
        std::vector<MCMission> Missions;
    };

    MCSoloMissions();
    ~MCSoloMissions();
    MCSoloMissions(const MCSoloMissions&) = delete;
    MCSoloMissions& operator=(const MCSoloMissions&) = delete;

    /// <summary>The game's list.</summary>
    static MCSoloMissions& Game();

    /// <summary>
    /// The sources as the last look found them: Gold's, then each package installed in the order the look was given,
    /// then YOUR MISSIONS (only with any). Empty before a look is taken in.
    /// </summary>
    const std::vector<MCSource>& Sources() const { return _Sources; }

    /// <summary>
    /// The single missions looked at again off the game's thread (the game's thread's): the release's own, and the
    /// packages installed, <paramref name="order"/>'s ids first in its order (CAMPAIGNS'), then any other; a package read
    /// once a version. Asked while a look runs, looked again once that one is taken in. Port-only (the Astra review's
    /// a7-6): a package the updater may be swapping now (MCUpdater::PackagesChanging) isn't read, what was read of it
    /// kept meanwhile; it and one read while it was are read again by the next look.
    /// </summary>
    void Look(const std::vector<std::string>& order);

    /// <summary>
    /// What the look under way has read so far taken in, and a look ended taken in whole (the game's thread's, each
    /// frame its screen shows): <see cref="Revision"/> counts a change; then one asked for while it ran started.
    /// </summary>
    void Update();

    /// <summary>Whether a look runs, or has ended and waits for <see cref="Update"/>.</summary>
    bool Looking() const { return _Job != nullptr; }

    /// <summary>
    /// Whether the look under way has the release's own taken in (Gold's three and the player's, read first, in a
    /// moment): what SOLO MISSIONS waits for to show, each package's missions joining it as its read ends (a package
    /// that look missed, as one asked for after it reads it).
    /// </summary>
    bool Listed() const { return _Job == nullptr || _Job->Taken > 0; }

    /// <summary>The look under way waited for and taken in whole.</summary>
    void Settle();

    /// <summary>
    /// The look under way stopped where it is and taken in (the data about to change in place: MCFanCampaign::Change;
    /// the game's end): what it read is kept, the packages it hadn't read are read by the next look. Waits only for the
    /// mission in its hands (a millisecond or two), not the packages left (a second or more cold).
    /// </summary>
    void Stop();

    /// <summary>Counts every change of the sources, so a view can tell when to show them again.</summary>
    uint64_t Revision() const { return _Revision; }

    /// <summary>
    /// When <paramref name="mission"/> of <paramref name="source"/> was last won (its content's win, or its file's in a
    /// package that carries it); none when it wasn't.
    /// </summary>
    std::optional<SDL_Time> WonAt(const MCMission& mission, const MCSource& source);

    /// <summary>
    /// The single mission <paramref name="name"/> of <paramref name="package"/>'s data (none: the release's own) won
    /// now: kept in the user folder.
    /// </summary>
    void Won(std::string_view name, const std::optional<std::string>& package);

    /// <summary>
    /// For the tests: the single missions read since the game started (a package's kept ones not again, nor the release's
    /// whose files are as they were).
    /// </summary>
    uint64_t Reads() const { return _Reads; }

    /// <summary>
    /// For the tests: while held, a look reads the release's own and then waits before the packages, as a slow disk's
    /// would (let go of before anything settles the look).
    /// </summary>
    static void HoldPackagesForTests(bool hold);

    /// <summary>
    /// For the tests: <paramref name="changing"/> taken as the packages the updater may be swapping, in place of its own
    /// (MCUpdater::PackagesChanging); none, its own again.
    /// </summary>
    static void SetChangingForTests(std::optional<std::vector<std::string>> changing);

    /// <summary>The file in the user folder the wins are kept in.</summary>
    static constexpr std::string_view WinsFile = "solo-wins.json";

    /// <summary>MechCommander Gold's three, by their files' names.</summary>
    static constexpr std::array<std::string_view, 3> GoldFiles = {"ACEHUNT", "PAREDUX", "THEGUNS"};

private:
    /// <summary>A package's campaign.json as the disk holds it: its size and time (a change reads its missions again).</summary>
    struct MCStamp
    {
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Written;

        bool operator==(const MCStamp&) const = default;
    };

    /// <summary>A package's own missions as read, at its campaign.json's stamp then.</summary>
    struct MCKept
    {
        std::string Package;
        MCStamp Stamp;
        std::vector<MCMission> Missions;
    };

    /// <summary>A file as the disk holds it: where its game path leads, whether it's there, its size and time.</summary>
    struct MCFileStamp
    {
        std::filesystem::path File;
        bool There = false;
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Written;

        bool operator==(const MCFileStamp&) const = default;
    };

    /// <summary>
    /// One of the release's own as read (Gold's or the player's), its files' stamps then (those its read opened, then its
    /// script's and the files that includes, StampsOf): read again only once one changed (its size or time, or it came or
    /// went), as each look reads them.
    /// </summary>
    struct MCKeptMission
    {
        MCMission Mission;
        bool Gold = false;
        std::vector<MCFileStamp> Stamps;
    };

    /// <summary>A package a look reads: its id, folder and stamp, and the reader of its data.</summary>
    struct MCToRead
    {
        std::string Package;
        std::filesystem::path Folder;
        MCStamp Stamp;
        std::shared_ptr<MCFanCampaign::MCReader> Reader;
    };

    /// <summary>What a look found: the release's own (Gold's and the player's), and each package it read.</summary>
    struct MCLooked
    {
        std::vector<MCKeptMission> Release;
        /// <summary>Each package it reads, in the list's order: made before it starts, its missions filled as read.</summary>
        std::vector<MCKept> Read;
        /// <summary>The installed packages in the list's order (the kept ones too).</summary>
        std::vector<std::string> Order;
        /// <summary>Each installed package's bases (its campaign.json's "over"), whose copies it carries list under them.</summary>
        std::unordered_map<std::string, std::vector<std::string>> Over;
        uint64_t Reads = 0;
    };

    struct MCJob
    {
        std::atomic<bool> Done = false;
        /// <summary>Set by <see cref="Stop"/>: the look reads no further mission (a part cut short isn't counted).</summary>
        std::atomic<bool> Stopped = false;
        /// <summary>
        /// The parts the look has read, in order: the release's own, then each of <see cref="MCLooked::Read"/>; one
        /// counted is the look's no more, so the game's thread takes it in while the rest is read.
        /// </summary>
        std::atomic<size_t> Parts = 0;
        /// <summary>The game's thread's: the parts taken in.</summary>
        size_t Taken = 0;
        MCLooked Looked;
        std::jthread Thread;
    };

    /// <summary>A win kept: the mission's content's key, its package (empty: the release's own) and file, and when.</summary>
    struct MCWin
    {
        uint64_t Key = 0;
        std::string Package;
        std::string File;
        SDL_Time When = 0;
    };

    /// <summary>The look's work, off the game's thread: each part counted in <paramref name="job"/> as it's read.</summary>
    static void LookIn(MCJob& job, const std::shared_ptr<MCFanCampaign::MCReader>& release,
                       const std::vector<MCKeptMission>& kept, const std::vector<MCToRead>& packages);
    /// <summary>Game path <paramref name="gamePath"/>'s file's stamp now, as <paramref name="reader"/> finds it.</summary>
    static MCFileStamp StampOf(MCFanCampaign::MCReader& reader, const std::string& gamePath);
    /// <summary>
    /// A package's own missions (its folder's .sol files), read through its reader; none when <paramref name="job"/> was
    /// stopped before they were all read.
    /// </summary>
    static std::optional<std::vector<MCMission>> ReadPackage(const MCJob& job, const MCToRead& package,
                                                             uint64_t& reads);
    /// <summary><paramref name="name"/> read through <paramref name="reader"/>, and its content's key.</summary>
    static MCMission ReadMission(std::string name, MCFanCampaign::MCReader& reader);
    /// <summary>
    /// The mission's content's key: every file its read opened, its script and the files that includes (their game paths
    /// put in <paramref name="scripts"/>, a missing one too).
    /// </summary>
    static uint64_t KeyOf(const MCSaves::MCSolo& solo, MCFanCampaign::MCReader& reader,
                          std::vector<std::string>& scripts);
    /// <summary>The stamps now of <paramref name="mission"/>'s files: those its read opened, then its scripts'.</summary>
    static std::vector<MCFileStamp> StampsOf(MCFanCampaign::MCReader& reader, const MCMission& mission);
    /// <summary>The look's first <paramref name="parts"/> taken in (those not yet), the sources made again.</summary>
    void TakeParts(size_t parts);
    /// <summary>Port-only (the Astra review's a7-6): a stamp no campaign.json has: its package read again at the next look.</summary>
    static MCStamp Forgotten();
    /// <summary>
    /// The sources made again from what's kept, the packages in <paramref name="order"/>, each copy once (a package's of
    /// its base's, by <paramref name="over"/>, under that base).
    /// </summary>
    void MakeSources(const std::vector<std::string>& order,
                     const std::unordered_map<std::string, std::vector<std::string>>& over);
    /// <summary><paramref name="win"/> kept among the wins, in place of its mission's before.</summary>
    void Keep(MCWin win);
    /// <summary>The wins read from the user folder (once), and written back.</summary>
    void ReadWins();
    void WriteWins() const;

    std::vector<MCSource> _Sources;
    std::vector<MCKept> _Kept;
    std::vector<MCKeptMission> _KeptRelease;
    std::unique_ptr<MCJob> _Job;
    uint64_t _Revision = 0;
    uint64_t _Reads = 0;
    std::vector<MCWin> _Wins;
    bool _WinsRead = false;
    /// <summary>
    /// The wins' file couldn't be read when last asked for (another program holding it): this run's wins aren't written
    /// until it can be, which the next win tries.
    /// </summary>
    bool _WinsHeld = false;
    /// <summary>A look asked for while one ran, in its order: started once that one is taken in (Update).</summary>
    std::optional<std::vector<std::string>> _Again;
};
