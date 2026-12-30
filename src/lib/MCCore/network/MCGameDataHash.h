#pragma once

// Port: the gameplay data a match plays by, hashed, so the host can tell a player whose mission or game data differ
// from its own. The original's file report sent the mission file's first four bytes (GetCheckSum), which told little
// more than that the file was there, so players with different data played on and drifted apart.
//
// The files are those play reads, found as the game finds them (MCFile::Open: a loose file, the user folder's before
// the install's, else the first archive holding it), chosen by rule so that a file added later is in:
// - Every match's (port-only, Redux HD: from version 3, those of the game's own archives and loose files alone; a map's
//   or a mod's archive's are its own): every file in the objects folder
//   (data\objects\: the objects' definitions, the components), the pilots' (data\missions\warriors\: pilots and their
//   brains) and the units' profiles (data\missions\profiles\); the game system (data\missions\gamesys.fit) and the ABL
//   libraries (data\missions\*.abx); the mechs' shape data their types read (data\sprites\*.hsp, *.inf, *.out, *.jmp:
//   where their weapons fire from, how high they jump), not their pictures.
// - The mission's: its file (data\savegame\<name>.mpk), the purchase list it names (the pilots' prices), the shop's
//   lists (data\missions\ispur.fit, clanpur.fit: a team's by its tech base), its scenario
//   (data\missions\<scenario>.fit), the scenario's script, its brain parameter file (its computer units' orders, in
//   data\missions\warriors\), and every file named after its map in data\terrain\ but the map's pictures (.tga, .gif,
//   and the map editor's Redux HD copies, .hd). In a match on a map the release's own copy holds, a file beside the
//   copy's own counts only when it's of a kind the game reads (port-only, Redux HD): one left by the editor or an old
//   mod, which nothing reads, no longer keeps two players apart.
// - With every script among them (.abl, .abx, .abi), the files it includes (#include, #include_), as ABL opens them, and
//   theirs, whatever their endings.
// In a match with the release's own copy of the data (lib/MCReleaseData.h), every match's files are those the copy
// holds, read from it; a file the game folder adds beside them (a mod's new pilot) counts only as a mission's own.
// Editors' backups (.bak) are left out. The art, sounds, movies, fonts, palettes, the HD pack and the player's own
// settings never count: they change what a player sees and hears, not what the game does.
//
// Port-only (Redux HD): the hash has versions (MCDataHashVersion), each a file set; a report carries the version the host
// compares with (network/MCMultiPlayer.h's MCMatchRule::DataHashV2, DataHashV3), and a game works out every version in
// one reading of the files.
//
// Port-only (Redux HD): each part's hash is kept (MCGameContext::KeptDataHashes), for a match and outside one, while
// its files are the same: each loose file's size and time (the game's archives and the release's copy are read as
// they were opened). A part with a file held in memory (one the game put, a test's) is hashed again each time.

/// <summary>
/// Port-only (Redux HD): a version of the hash, as a file report carries it. The shared part is the same in each; a
/// mission's own files differ.
/// </summary>
enum class MCDataHashVersion : uint8_t
{
    /// <summary>
    /// Releases 9-13 (0.8.0-0.8.2, MCMatchRule::DataHashV2): the mission's files without its brain parameter file, and
    /// its map's Redux HD pictures (.hd) counted as its files; every match's files from every archive, a map's own
    /// among them (0.8.2's Starbase brings 11 pilots' brains).
    /// </summary>
    V2 = 2,
    /// <summary>
    /// <see cref="V2"/>'s files without those only a map's or a mod's archive holds in every match's folders: version 2
    /// as a release without such a map works it out (0.8.0 and 0.8.1, which have no map that brings any). Never said
    /// in the rules: a version 2 report matches either.
    /// </summary>
    V2Stock = 20,
    /// <summary>
    /// MCMatchRule::DataHashV3: the brain parameter file in (its computer units' orders, which a match plays), the
    /// map's Redux HD pictures out (they only show it); every match's files only those the game's own archives
    /// (StockArchives) or loose files hold, and the pilots' profiles and brains and its computer units' profiles the
    /// mission's scenario names among its own, so a map's archive changes its own data alone.
    /// </summary>
    V3 = 3,
};

/// <summary>Port-only (Redux HD): <paramref name="version"/> as the log names it.</summary>
constexpr std::string_view MCDataHashVersionName(MCDataHashVersion version)
{
    switch (version)
    {
        case MCDataHashVersion::V2:
            return "2 (as released)";
        case MCDataHashVersion::V2Stock:
            return "2 (the game's own archives)";
        case MCDataHashVersion::V3:
            break;
    }

    return "3";
}

/// <summary>Port-only (Redux HD): what a file report says at each version (<see cref="MCMissionDataHash"/>).</summary>
struct MCDataHashes
{
    uint32_t V2 = 0;
    uint32_t V2Stock = 0;
    uint32_t V3 = 0;

    /// <summary>The report at <paramref name="version"/>.</summary>
    [[nodiscard]] uint32_t Of(MCDataHashVersion version) const
    {
        switch (version)
        {
            case MCDataHashVersion::V2:
                return V2;
            case MCDataHashVersion::V2Stock:
                return V2Stock;
            case MCDataHashVersion::V3:
                break;
        }

        return V3;
    }

    bool operator==(const MCDataHashes&) const = default;
};

/// <summary>Port-only (Redux HD): where a file counted in the hash was read from.</summary>
enum class MCDataFrom : uint8_t
{
    /// <summary>The release's own copy (lib/MCReleaseData.h).</summary>
    Release,
    /// <summary>One of the game's own archives in the game folder (ART.FST and the like).</summary>
    Stock,
    /// <summary>A loose file, the user folder's or the install's.</summary>
    Loose,
    /// <summary>An archive the game didn't come with: a map's or a mod's.</summary>
    Added,
    /// <summary>Held in memory: a file the game put, a test's.</summary>
    Made,
    /// <summary>Nowhere: the game hasn't it.</summary>
    Missing,
};

/// <summary>Port-only (Redux HD): a file counted in the hash: its game path, where it was read from, what it holds.</summary>
struct MCDataFileSaid
{
    std::string Path;
    MCDataFrom From = MCDataFrom::Release;
    uint32_t Length = 0;
    /// <summary>The bottom half of its contents' XXH3-64.</summary>
    uint32_t Hash = 0;

    /// <summary>Whether <paramref name="other"/> holds the same, wherever each was read from.</summary>
    [[nodiscard]] bool SameContents(const MCDataFileSaid& other) const
    {
        return (From == MCDataFrom::Missing) == (other.From == MCDataFrom::Missing) && Length == other.Length &&
               Hash == other.Hash;
    }

    bool operator==(const MCDataFileSaid&) const = default;
};

/// <summary>
/// Port-only (Redux HD): what a report's hash (at MCDataHashVersion::V3) was worked out from, so that two games whose
/// reports differ can name the file (network/MCDataReport.h).
/// </summary>
struct MCDataSaid
{
    /// <summary>The content release installed, whose copy the game has (0: no copy).</summary>
    uint32_t Release = 0;
    /// <summary>Whether that copy was read.</summary>
    bool Copy = false;
    /// <summary>The hashes of every match's part and of the mission's own.</summary>
    uint64_t Shared = 0;
    uint64_t Mission = 0;
    /// <summary>Every file counted, the mission's own first.</summary>
    std::vector<MCDataFileSaid> Files;
};

/// <summary>Port-only (Redux HD): whether one of the game's own archives (ART.FST and the like) has <paramref name="gamePath"/>.</summary>
bool MCInStockArchive(std::string_view gamePath);

/// <summary>The game paths of every match's gameplay files, as the game finds them now, by name (case ignored).</summary>
std::vector<std::string> MCSharedDataFiles();

/// <summary>
/// The game paths of mission file <paramref name="missionFile"/>'s own gameplay files (itself first among them), by
/// name (case ignored), at <paramref name="version"/>; those its files name that the game hasn't are in too, as they
/// count missing.
/// </summary>
std::vector<std::string> MCMissionDataFiles(std::string_view missionFile,
                                            MCDataHashVersion version = MCDataHashVersion::V3);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "The file"): a campaign's or single mission's own gameplay
/// data, as a mission save says what it was made with (XXH3-64).
/// </summary>
struct MCScenarioDataHashes
{
    /// <summary>A file of its map's: its kind and what it holds, for a report of which changed.</summary>
    struct MCMapFile
    {
        /// <summary>The kind the game reads or 1998's editor left ("elv"), "other" for any else: never a name.</summary>
        std::string Kind;
        /// <summary>Its length and XXH3-64 as text; "none" for one that couldn't be read.</summary>
        std::string Digest;

        auto operator<=>(const MCMapFile&) const = default;
    };

    /// <summary>The mission file, its script with what it includes, its pilots and its computer units' profiles.</summary>
    uint64_t Mission = 0;
    /// <summary>Its map's files, which the battle's cells are of.</summary>
    uint64_t Map = 0;
    /// <summary>The same files, each by itself; none in a save of 0.9.7's or before.</summary>
    std::vector<MCMapFile> MapFiles;

    bool operator==(const MCScenarioDataHashes&) const = default;
};

/// <summary>
/// <paramref name="kind"/> as a save's list of its map's files has it (<see cref="MCScenarioDataHashes::MCMapFile"/>):
/// "other" for one the game doesn't write, so no text of a save changed by hand reaches a report.
/// </summary>
std::string MCMapFileKindSaid(std::string_view kind);

/// <summary>Scenario <paramref name="scenario"/>'s (data\missions\&lt;name&gt;.fit), as the game finds its files now.</summary>
MCScenarioDataHashes MCScenarioDataHash(const std::string& scenario);

/// <summary>The hash of every match's gameplay data (XXH3-64), kept while its files are the same.</summary>
uint64_t MCSharedDataHash();

/// <summary>
/// What a file report says of mission file <paramref name="missionFile"/> (a game path to a .mpk) at
/// <paramref name="version"/>: 0 when the game hasn't it, as the original's report; else the hash of its own and every
/// match's gameplay data, folded to 32 bits, never 0.
/// </summary>
uint32_t MCMissionDataHash(std::string_view missionFile, MCDataHashVersion version = MCDataHashVersion::V3);

/// <summary>
/// Port-only (Redux HD): <see cref="MCMissionDataHash"/> worked out a slice at a time on the game's thread, so a
/// guest's file report (HandleAppFileInquiry) never holds a frame: the files are read through MCFile, whose archives
/// share one handle with the game's other reads.
/// </summary>
class MCDataHashJob
{
public:
    /// <summary>The report on mission file <paramref name="missionFile"/>, as the game finds its files now.</summary>
    explicit MCDataHashJob(std::string_view missionFile);
    ~MCDataHashJob();

    MCDataHashJob(MCDataHashJob&&) noexcept;
    MCDataHashJob& operator=(MCDataHashJob&&) noexcept;
    MCDataHashJob(const MCDataHashJob&) = delete;
    MCDataHashJob& operator=(const MCDataHashJob&) = delete;

    /// <summary>The mission file reported on.</summary>
    [[nodiscard]] const std::string& MissionFile() const;

    /// <summary>
    /// Works on the report for about <paramref name="budget"/> (a file at least); the report at every version once it's
    /// worked out, as MCMissionDataHash says it.
    /// </summary>
    std::optional<MCDataHashes> Step(std::chrono::steady_clock::duration budget);

    /// <summary>Works the report out to the end.</summary>
    MCDataHashes Finish();

    /// <summary>How many files were read for it so far (none when every part kept was still its files').</summary>
    [[nodiscard]] size_t FilesRead() const;

    /// <summary>
    /// Port-only (Redux HD): what the report was worked out from, once it is; no files before, nor when the game hasn't
    /// the mission file.
    /// </summary>
    [[nodiscard]] MCDataSaid Said() const;

private:
    /// <summary>Works on the report until <paramref name="until"/> (none: to the end); the report once worked out.</summary>
    std::optional<MCDataHashes> Run(std::optional<std::chrono::steady_clock::time_point> until);

    struct MCWork;
    std::unique_ptr<MCWork> _Work;
};

/// <summary>
/// Port-only (Redux HD): every match's part (<see cref="MCSharedDataHash"/>) worked out a slice at a time and kept, ahead
/// of any map's check, so a check reads only its map's files: the shared part is nearly all of a report's reading (1325
/// files against a map's 23), which a slow machine's frames stretched to ten seconds once the host had picked a map.
/// </summary>
class MCSharedDataHashJob
{
public:
    /// <summary>Every match's part, as the game finds its files now.</summary>
    MCSharedDataHashJob();
    ~MCSharedDataHashJob();

    MCSharedDataHashJob(MCSharedDataHashJob&&) noexcept;
    MCSharedDataHashJob& operator=(MCSharedDataHashJob&&) noexcept;
    MCSharedDataHashJob(const MCSharedDataHashJob&) = delete;
    MCSharedDataHashJob& operator=(const MCSharedDataHashJob&) = delete;

    /// <summary>Works on the part for about <paramref name="budget"/> (a file at least); whether it's kept now.</summary>
    bool Step(std::chrono::steady_clock::duration budget);

    /// <summary>Works the part out to the end, and keeps it.</summary>
    void Finish();

private:
    struct MCWork;
    std::unique_ptr<MCWork> _Work;
};

/// <summary>
/// Port-only (Redux HD): how long a frame works on a sliced hash (<see cref="MCDataHashJob::Step"/>) after a frame of
/// <paramref name="frame"/> (none known: zero): a share of the frame, so the hash takes about as long at any frame rate,
/// where a fixed slice took a frame a millisecond of work; a millisecond at least, and no more than a 30 Hz frame's
/// share, however long a frame was (a load).
/// </summary>
std::chrono::steady_clock::duration MCDataHashSlice(std::chrono::steady_clock::duration frame);
