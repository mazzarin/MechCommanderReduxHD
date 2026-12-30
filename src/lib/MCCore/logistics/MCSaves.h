#pragma once

// Port-only (SPEC-menus.md, "Models and views", stage 5): the campaign saves list, which LOAD GAME and SAVE GAME view
// (and the main menu's and the campaigns' CONTINUE will). The saves are the game's own, as today: SavePath's *.sav
// files, the user folder's first, two a mission written by the game (PortArthurBefore_Op%i_Mis%i as it begins,
// PortArthurAfter_Op%i_Mis%i as the next briefing opens; Cermak's in the expansion) and those the player names on SAVE
// GAME. Each is read as the list is refreshed: its campaign, mission and RP (its first packet), the mission's
// briefing's name for it (MCMissionNames) and when it was written (the file's time). Port-only (Redux HD): a save is
// read again only once its file changes (its size or time), and the screens that show the saves have them looked at off
// the game's thread (Look), showing what's known meanwhile.

#include "gui/MCScreenChange.h"

namespace MCMissionLogisticsBridge
{
    struct MCSaveParts;
}

#include "lib/MCOptionalRef.h"
#include "logistics/MCMods.h"
#include "main/MCFanCampaign.h"
#include "mission/MCMissionScripts.h"
#include "terrain/MCTacticalMapLayout.h"

#include <SDL3/SDL_time.h>

class MCFitIniFile;
struct MCMissionLaunch;
struct MCMissionSaveFile;

/// <summary>
/// Port-only (SPEC-menus.md's changes of screen): a save's load as a change's job, run live from its press a step a
/// frame; <see cref="MCSaves::ShowSavedGame"/> ends it once the screen is dark.
/// </summary>
struct MCSavedGameLoad
{
    std::vector<MCScreenChange::MCPiece> Job;
    /// <summary>The load's result once its job has run: 0 loaded, else refused.</summary>
    std::shared_ptr<int32_t> Result;
    /// <summary>
    /// Port-only (SPEC-campaigns.md): the sentence saying why it was refused ("Darkest Hours no longer has this save's
    /// mission."), once its job has run; empty for a save refused with no more to say than that.
    /// </summary>
    std::shared_ptr<std::string> Why;
};

class MCSaves
{
public:
    /// <summary>
    /// Port-only (stage 9, step 2): the load of save <paramref name="name"/> (a campaign's .sav, or a single mission's
    /// .sol) begun (LOAD GAME's, the main menu's CONTINUE and PLAY, 1998's LOAD). Its first piece checks the save; one
    /// that can't be read, or that the load would refuse once begun (MCLogistics::RefusalAhead), is refused there, the
    /// campaign playing kept. Port-only (SPEC-mods.md): <paramref name="opening"/>, given and done before the job runs, may
    /// have the save's bytes in place of its file's.
    /// </summary>
    static MCSavedGameLoad LoadSavedGameAhead(std::string_view name, bool campaign,
                                              std::shared_ptr<const MCModsOpening> opening = {});

    /// <summary>
    /// Port-only (SPEC-mission-save.md): why the campaign save <paramref name="image"/> (its file's bytes), made as
    /// <paramref name="name"/>, wouldn't load, its data in play: 0 for one that would, else as the first piece of
    /// <see cref="LoadSavedGameAhead"/> refuses it. Nothing changes.
    /// </summary>
    static int32_t RefusalAhead(std::string_view name, bool solo, std::span<const uint8_t> image);
    /// <summary>
    /// What the player is told of a save refused as <paramref name="ahead"/> (<see cref="RefusalAhead"/>), its campaign's
    /// data in play: a fan campaign's whose installed version no longer has its mission; else empty (it couldn't be loaded).
    /// </summary>
    static std::string RefusalText(int32_t ahead);

    /// <summary>
    /// Port-only (the same): save <paramref name="name"/>'s file, whole, as <paramref name="package"/>'s campaign keeps
    /// it (none: the game's own); the error opening or reading it when it can't be read, or is past a save's length.
    /// </summary>
    static std::expected<std::vector<uint8_t>, int32_t> ReadFile(std::string_view name,
                                                                 const std::optional<std::string>& package);

    /// <summary>
    /// A save's load ended, its job run: the music stopped; on success (<paramref name="result"/> 0) the briefing set up
    /// and the logistics music on. Whether the game took the save (a refused one leaves no campaign).
    /// </summary>
    static bool ShowSavedGame(int32_t result);

    /// <summary>The campaign a save plays (its [Planet] Setting: Port Arthur's, or Cermak's in the expansion).</summary>
    enum class MCCampaign : uint8_t
    {
        Original,
        Expansion,
    };

    /// <summary>
    /// When a save was written: as its mission began, as the next briefing opened, or by the player; port-only
    /// (SPEC-mission-save.md), in the mission's battle.
    /// </summary>
    enum class MCWhen : uint8_t
    {
        Before,
        After,
        Named,
        InMission,
    };

    /// <summary>Port-only (SPEC-mission-save.md): what a save made in a mission's battle says of it, in its header.</summary>
    struct MCInMission
    {
        std::string Scenario;
        /// <summary>Its operation and its number in it (0 for a single mission), and its name.</summary>
        int32_t Operation = 0;
        int32_t Number = 0;
        std::string Title;
        /// <summary>A single mission's file, by name; none for a campaign's.</summary>
        std::optional<std::string> Solo;
        /// <summary>The battle's time as it was saved, in seconds.</summary>
        float Time = 0.0f;
        /// <summary>The force's place on the mission's map, marked there; none with no unit left.</summary>
        std::optional<MCMapPlace> Force;
        /// <summary>Whether QUICK SAVE made it, whatever its file is called.</summary>
        bool Quick = false;

        bool operator==(const MCInMission&) const = default;
    };

    struct MCSave
    {
        /// <summary>Its file's name, without .sav ("PortArthurBefore_Op2_Mis3", "Kaio, second try").</summary>
        std::string Name;
        /// <summary>Whether its settings could be read: one that can't is listed by its file's name alone.</summary>
        bool Read = false;
        MCCampaign Campaign = MCCampaign::Original;
        MCWhen When = MCWhen::Named;
        /// <summary>
        /// The mission it names (an after save names the one played, the one before the briefing it opens on): its
        /// operation and mission numbers, the operation's and mission's names and its scenario ("mis0203").
        /// </summary>
        int32_t Operation = 0;
        int32_t Mission = 0;
        /// <summary>
        /// Port-only (stage 7): the mission it opens on, its briefing's (the main menu's CONTINUE names it): an after
        /// save's next mission, else the one it names.
        /// </summary>
        int32_t OpensOperation = 0;
        int32_t OpensMission = 0;
        /// <summary>
        /// Port-only (CAMPAIGNS' page): the scenario of the mission it opens on ("mis0204"), whose briefing map the page
        /// shows: an after save's next mission's, else <see cref="Scenario"/>.
        /// </summary>
        std::string OpensScenario;
        std::string OperationName;
        std::string MissionName;
        std::string Scenario;
        /// <summary>
        /// Port-only (the Astra review's a4-9): the maps <see cref="Scenario"/>'s and <see cref="OpensScenario"/>'s
        /// mission files name (their Campaign blocks' MapFile), as the look read them, so a picture of either reads
        /// neither file again; empty when not read.
        /// </summary>
        std::string Map;
        std::string OpensMap;
        uint32_t ResourcePoints = 0;
        /// <summary>When its file was last written; 0 if that can't be told.</summary>
        SDL_Time Saved = 0;
        bool InUserFolder = false;
        bool InGameFolder = false;
        /// <summary>
        /// Port-only (SPEC-campaigns.md): the fan campaign's package it's a save of (in the user folder's
        /// <c>Campaigns\&lt;id&gt;</c>, MCFanCampaign's writes); none: the release's own campaigns'.
        /// </summary>
        std::optional<std::string> Package;
        /// <summary>
        /// Port-only: whether its package was removed: listed by its numbers (its missions' names can't be read), never
        /// loaded or continued.
        /// </summary>
        bool Removed = false;
        /// <summary>Port-only (Redux HD; SPEC-campaigns.md, "ALL"): its campaign's tech base is ALL.</summary>
        bool AllTech = false;
        /// <summary>Port-only (SPEC-mission-save.md): the battle it was made in (<see cref="MCWhen::InMission"/>); none for a campaign's save.</summary>
        std::optional<MCInMission> InMission;
        /// <summary>Port-only (SPEC-mods.md): the mods it was last played with; none for none.</summary>
        std::optional<MCModsRecord> Mods;

        /// <summary>Port-only (the same): whether it's its campaign's (or single mission's) quick slot.</summary>
        bool IsQuick() const;
        /// <summary>Port-only (the same): whether it was made in a single mission's battle: no campaign's, listed apart.</summary>
        bool IsSolo() const { return InMission.has_value() && InMission->Solo.has_value(); }
    };

    /// <summary>
    /// Port-only (the same): whether save <paramref name="name"/> of <paramref name="package"/>'s campaign was made in a
    /// battle, by its file as it is now: another program may have changed it since the list looked. The list's look for one
    /// that can't be read.
    /// </summary>
    bool MadeInMission(std::string_view name, const std::optional<std::string>& package) const;

    /// <summary>
    /// Port-only (SPEC-mission-save.md): the name of campaign <paramref name="campaign"/>'s quick slot, or of single
    /// mission <paramref name="solo"/>'s.
    /// </summary>
    static std::string QuickName(MCCampaign campaign, const std::optional<std::string>& solo);

    /// <summary>
    /// Port-only (the same): the save in quick slot <paramref name="slot"/> (<see cref="QuickName"/>), by its file's name:
    /// the slot's own, or a numbered one where a save the player named has that. None with nothing in it.
    /// </summary>
    static std::optional<std::string> InQuickSlot(const std::string& slot);

    /// <summary>
    /// Port-only (the same): whether <paramref name="name"/> is one the game gives its own saves, which a player's would
    /// be written over by: a quick slot's, and those before and after a mission, each with a number or none.
    /// </summary>
    static bool IsGamesName(std::string_view name);

    /// <summary>
    /// Port-only (Redux HD): the name the game's own save before or after a mission goes under: <paramref name="name"/>,
    /// or with the first number where no save that may be the player's has it ("... 2"): 0.9.4 let a player give theirs
    /// such a name, and it's never written over. A battle's save is the player's; so is one that can't be read, whose it
    /// is not being known, and a campaign's under a number that doesn't say it's the game's (<see cref="GamesOwnEntry"/>).
    /// </summary>
    static std::string GamesOwnName(const std::string& name);

    /// <summary>
    /// Port-only (Redux HD): the entry of a save's General block that says the game made it itself, under one of its names
    /// (<see cref="IsGamesName"/>). None in a save from before 0.9.5.
    /// </summary>
    static constexpr std::string_view GamesOwnEntry = "GamesOwn";

    /// <summary>How a save went (<see cref="Write"/>).</summary>
    enum class MCWritten : uint8_t
    {
        Saved,
        /// <summary>A name no file can have (<see cref="CanName"/>), refused before anything was written.</summary>
        BadName,
        DiskFull,
        Failed,
    };

    /// <summary>
    /// Port-only (SOLO MISSIONS): the step a single mission's read stopped at, in the order they're read. The game's load
    /// opens the same files, so one stopped before <see cref="NoTitle"/> can't start; one stopped there plays.
    /// </summary>
    enum class MCSoloFault : uint8_t
    {
        /// <summary>Every step read: it plays, named by its briefing.</summary>
        None,
        /// <summary>Its .sol can't be read, or names no mission (General's MissionNumber) or no points.</summary>
        Unreadable,
        /// <summary>Its campaign file ("campaign" and its name, as the game's load opens it) is missing or unreadable.</summary>
        NoCampaign,
        /// <summary>Its mission number names none of its campaign file's scenarios.</summary>
        MissionPast,
        /// <summary>Its scenario's mission file is missing or can't be read.</summary>
        NoMission,
        /// <summary>Its mission file names no briefing (its Campaign block's BriefingFile).</summary>
        NoBriefingFile,
        /// <summary>Its briefing is missing or can't be read.</summary>
        NoBriefing,
        /// <summary>
        /// Port-only (the Astra review's a4-3): its mission file names no script (its Script block's ScenarioScript),
        /// which the load starts the mission with.
        /// </summary>
        NoScriptName,
        /// <summary>Port-only (the Astra review's a4-3): its script is missing or can't be read.</summary>
        NoScript,
        /// <summary>
        /// Port-only (Redux HD): one of its scripts would end the game as it loads (<see cref="ScriptsStop"/>), which
        /// PLAY looks for, not the list's read.
        /// </summary>
        BadScript,
        /// <summary>
        /// Its briefing has no title in 1998's layout (starred lines under the dispatch's head) and ui/missions.json
        /// doesn't name it: it plays, named by the briefing's first heading, else by its file's name.
        /// </summary>
        NoTitle,
    };

    /// <summary>Where a single mission's read stopped: the step, and the file it looked for there.</summary>
    struct MCSoloStop
    {
        MCSoloFault Fault = MCSoloFault::None;
        /// <summary>The file by its name in the game ("campaignASD.fit", "xsbrf0401.TXT"); empty for none.</summary>
        std::string File;
        /// <summary>Whether that file wasn't found (else it was, but couldn't be read or lacked what was looked for).</summary>
        bool Missing = false;
        /// <summary>Port-only (Redux HD): what's wrong with its scripts (BadScript's); none for another step.</summary>
        std::optional<MCScriptFault> Script;
    };

    /// <summary>
    /// Port-only (SPEC-menus.md's stage 7, SOLO MISSIONS): a single mission shipped, a .sol in SavePath (a save of a
    /// campaign of one mission, its master file "campaign" and its name): its briefing's name for its mission, and what
    /// it starts with.
    /// </summary>
    struct MCSolo
    {
        /// <summary>Its file's name, without .sol ("ACEHUNT"), as the game loads it.</summary>
        std::string Name;
        /// <summary>Where its read stopped: one that can't start is listed by its file's name and why.</summary>
        MCSoloStop Stop{.Fault = MCSoloFault::Unreadable};
        /// <summary>
        /// The mission by its briefing's name ("Destroy All Aces"); with no title in 1998's layout, by its briefing's
        /// first heading; else, and for one that can't start, by its file's name.
        /// </summary>
        std::string MissionName;
        /// <summary>Its mission's briefing file (the mission FIT's BriefingFile), as res/ui/missions.json names it.</summary>
        std::string Briefing;
        /// <summary>
        /// Port-only (SOLO MISSIONS' page): the scenario its campaign file names (its mission file's name, "mis0402"),
        /// whose briefing map its page shows, and that mission's script (its Script block's ScenarioScript; empty when it
        /// names none); empty when its read stopped before them.
        /// </summary>
        std::string Scenario;
        std::string Script;
        /// <summary>
        /// Port-only (the Astra review's a4-9): the map its mission file names (its Campaign block's MapFile), so its
        /// page's picture reads the file no more; empty when its read stopped before it.
        /// </summary>
        std::string Map;
        uint32_t ResourcePoints = 0;
        /// <summary>The tons that drop (its mission's MaxTonnage).</summary>
        int32_t Tons = 0;
        /// <summary>The units it starts with (its force's 'Mechs and vehicles); none for the shipped three.</summary>
        int32_t Units = 0;
        /// <summary>
        /// Port-only (Redux HD): the game paths its read opened, in order (its .sol, then its campaign file, mission file
        /// and briefing as far as it got).
        /// </summary>
        std::vector<std::string> Files;

        /// <summary>Whether PLAY can start it: every step read, but perhaps its briefing's title.</summary>
        bool Plays() const { return Stop.Fault == MCSoloFault::None || Stop.Fault == MCSoloFault::NoTitle; }
    };

    /// <summary>What a campaign save's settings (its first packet) say of it.</summary>
    struct MCSettings
    {
        /// <summary>Its [Planet] Setting (Port Arthur's without one).</summary>
        MCCampaign Campaign = MCCampaign::Original;
        /// <summary>Its MissionNumber: the scenario of its campaign's master mission file it opens on.</summary>
        int32_t MissionNumber = 0;
        uint32_t ResourcePoints = 0;
        /// <summary>Port-only (SPEC-campaigns.md): a fan campaign's save's package and mission; none for another's.</summary>
        std::optional<MCFanCampaign::MCSaveRecord> Record;
        /// <summary>Port-only (Redux HD; SPEC-campaigns.md, "ALL"): its campaign's tech base is ALL (MCLogistics::AllTechEntry).</summary>
        bool AllTech = false;
        /// <summary>Port-only (Redux HD): it says the game made it itself (<see cref="GamesOwnEntry"/>).</summary>
        bool GamesOwn = false;
        /// <summary>Port-only (SPEC-mission-save.md): the battle it was made in; none for a campaign's save.</summary>
        std::optional<MCInMission> InMission;
        /// <summary>Port-only (SPEC-mods.md): the mods it was last played with; none for none.</summary>
        std::optional<MCModsRecord> Mods;

        bool operator==(const MCSettings&) const = default;
    };

    /// <summary>Port-only (Redux HD 0.9.1): a quick slot's battle save, as LOAD GAME lists it, and its settings.</summary>
    struct MCQuickSlotSave
    {
        MCSave Save;
        MCSettings Settings;
    };

    /// <summary>
    /// Port-only (Redux HD 0.9.1): the battle save in quick slot <paramref name="slot"/>; none with nothing in it.
    /// </summary>
    static std::optional<MCQuickSlotSave> InQuickSlotSave(const std::string& slot);

    /// <summary>
    /// The settings of the save <paramref name="gamePath"/>, as the saves list and 1998's load and save screens read
    /// them; none, and the log told naming it, when the file can't be read (empty, cut short, not a save), or they name
    /// a campaign the game doesn't have, or no mission or points. Such a save is damaged: listed by its name alone.
    /// </summary>
    static std::optional<MCSettings> ReadSettings(const std::string& gamePath);
    /// <summary>Port-only (SPEC-mission-save.md): whether the file at <paramref name="gamePath"/> is a quick save. From any thread.</summary>
    static bool HoldsQuickSave(const std::string& gamePath);

    /// <summary>
    /// The single mission <paramref name="name"/>'s .sol read, from the data in play or, port-only (SPEC-campaigns.md:
    /// SOLO MISSIONS lists every package's, logistics/MCSoloMissions), through <paramref name="reader"/>: any thread's then.
    /// </summary>
    static MCSolo ReadSolo(std::string name, MCOptionalRef<MCFanCampaign::MCReader> reader = std::nullopt);
    /// <summary>
    /// Port-only (Redux HD): what of the scripts of <paramref name="solo"/>, one that <see cref="MCSolo::Plays"/>, would
    /// end the game as it loads (mission/MCScriptCheck.h), read from <paramref name="package"/>'s data (none: the
    /// release's own); none when they let it start.
    /// </summary>
    static std::optional<MCSoloStop> ScriptsStop(const MCSolo& solo, std::optional<std::string> package);

    /// <summary>
    /// Port-only (the WIP 15 review): the single mission whose campaign file is <paramref name="master"/> (MCLogistics'
    /// MissionName for a .sol: "campaign" and its name), by its name as SOLO MISSIONS lists it; empty for another.
    /// </summary>
    static std::string SoloOf(std::string_view master);

    /// <summary>The game's list (read when a screen refreshes it).</summary>
    static MCSaves& Game();

    /// <summary>
    /// The saves on disk looked at again now, newest first (a look under way taken in first): only a save whose file
    /// changed since it was read (its size or time) is read again.
    /// </summary>
    void Refresh();

    /// <summary>
    /// Port-only (Redux HD): the saves on disk looked at again off the game's thread, as <see cref="Refresh"/> looks;
    /// the list stays as it is until <see cref="Update"/> takes the look in. Asked while a look runs, nothing more.
    /// </summary>
    void Look();

    /// <summary>
    /// Port-only (Redux HD): a look ended (<see cref="Look"/>) taken in: the list as it found it, and
    /// <see cref="Revision"/> counting it when a save changed. From the game's thread, each frame a screen shows saves.
    /// </summary>
    void Update();

    /// <summary>Whether a look runs (<see cref="Look"/>), or has ended and waits for <see cref="Update"/>.</summary>
    bool Looking() const { return _Look != nullptr; }

    /// <summary>
    /// Port-only (SPEC-campaigns.md): a look or a write under way waited for and taken in, so nothing reads the game's
    /// files off the game's thread (its data about to change in place: MCFanCampaign::Change).
    /// </summary>
    void Settle() { FinishLook(); }

    /// <summary>
    /// Port-only (Redux HD): the look under way (<see cref="Look"/>) waited for and taken in, the disk not looked at
    /// again (the main menu's first show, whose look began as it was made); with none, a look now (<see cref="Refresh"/>).
    /// </summary>
    void TakeLook();

    /// <summary>Whether the save folder holds a single mission (a .sol), as the last look found.</summary>
    bool HasSolos() const { return _Solos; }

    /// <summary>
    /// Every save, newest first: port-only (SPEC-campaigns.md), every campaign's, the release's and each fan campaign's
    /// (MCFanCampaign::Known's packages, a removed one's too).
    /// </summary>
    const std::vector<MCSave>& All() const;

    /// <summary>
    /// The saves of <paramref name="campaign"/> (every campaign's without one), newest first, of the data in play
    /// (MCFanCampaign::InPlayId's), or of <paramref name="package"/>'s (none: the release's own).
    /// </summary>
    std::vector<std::reference_wrapper<const MCSave>> Of(std::optional<MCCampaign> campaign) const;
    std::vector<std::reference_wrapper<const MCSave>> Of(std::optional<MCCampaign> campaign,
                                                         const std::optional<std::string>& package) const;

    /// <summary>
    /// Port-only (SPEC-mission-save.md): the saves made in single missions' battles, newest first, of every package; or
    /// those of mission <paramref name="solo"/> (its file's name) of <paramref name="package"/>'s.
    /// </summary>
    std::vector<std::reference_wrapper<const MCSave>> OfSolos() const;
    std::vector<std::reference_wrapper<const MCSave>> OfSolo(std::string_view solo,
                                                             const std::optional<std::string>& package) const;

    /// <summary>
    /// Port-only: what LOAD GAME lists a save under: a campaign of <see cref="Package"/>'s (none: the release's), or the
    /// single missions, every package's together.
    /// </summary>
    struct MCListedUnder
    {
        MCCampaign Campaign = MCCampaign::Original;
        std::optional<std::string> Package;
        bool Solos = false;
    };

    /// <summary>
    /// Port-only: a save of <paramref name="loaded"/>'s has just been loaded, remembered in the settings (a load writes no
    /// save, so the saves don't tell).
    /// </summary>
    static void NoteLoaded(const MCListedUnder& loaded);
    /// <summary>
    /// Port-only: what the save loaded last is listed under, when it was loaded after the newest save was written; none
    /// when it wasn't (that save's campaign was played since), or none was loaded.
    /// </summary>
    std::optional<MCListedUnder> LoadedSinceSaved() const;

    /// <summary>
    /// The newest save that can be read, of <paramref name="campaign"/> or any, of the data in play or of
    /// <paramref name="package"/>'s; none without one.
    /// </summary>
    MCOptionalRef<const MCSave> Latest(std::optional<MCCampaign> campaign = std::nullopt) const;
    MCOptionalRef<const MCSave> Latest(std::optional<MCCampaign> campaign,
                                       const std::optional<std::string>& package) const;

    /// <summary>
    /// Port-only (SPEC-campaigns.md: the main menu's CONTINUE): the newest save that can be loaded, of every campaign:
    /// read, its package not removed; none without one.
    /// </summary>
    MCOptionalRef<const MCSave> LatestOfAll() const;

    /// <summary>
    /// The save named <paramref name="name"/> (case ignored, as the file systems do) of the data in play, or of
    /// <paramref name="package"/>'s; none if there's none.
    /// </summary>
    MCOptionalRef<const MCSave> Find(std::string_view name) const;
    MCOptionalRef<const MCSave> Find(std::string_view name, const std::optional<std::string>& package) const;

    /// <summary>What saving as a name would write over: whether a save's file is there, and which listed save it is.</summary>
    struct MCWrittenOver
    {
        bool Exists = false;
        /// <summary>The listed save the file is; none for one not listed (another copy of the game's, saved since).</summary>
        MCOptionalRef<const MCSave> Listed;
    };

    /// <summary>
    /// Port-only (Redux HD): what saving as <paramref name="name"/> would write over, the disk asked now: the listed save
    /// of that name, or the file the disk takes the name for (one listed by a name differing past ASCII's case, "Écho"
    /// for "écho", as Windows' and the Mac's usual disks fold it; or one another copy of the game sharing the folder
    /// saved since the list was read).
    /// </summary>
    MCWrittenOver WrittenOver(std::string_view name) const;

    /// <summary>
    /// The save named <paramref name="name"/> deleted (both folders' copies) and taken off the list (the folder not
    /// looked at again); a name with a folder's mark in it (\ or /) is refused, as it names another file.
    /// </summary>
    /// <returns>Whether it's gone.</returns>
    bool Delete(std::string_view name);
    /// <summary>The same for a save of <paramref name="package"/>'s (none: the release's own).</summary>
    bool Delete(std::string_view name, const std::optional<std::string>& package);

    /// <summary>
    /// The campaign saved now as <paramref name="name"/>, over a save of that name as the game writes its own, and the
    /// list read again. A name no file can have, and a disk without room for a save, are refused before anything is
    /// written. OB-200 (fixed): past them the save is written beside the old one and renamed over it once it's
    /// whole on the disk (MCMissionLogisticsBridge::LogisticsSaveGame), so one that fails, or a crash or power cut while
    /// it's written, keeps the old save; 1998's wrote the file afresh where it was, and its OVERWRITE deleted the save
    /// first (to clear a CD install's read-only flag), so either lost the old one.
    /// </summary>
    MCWritten Write(std::string_view name);

    /// <summary>
    /// Port-only (Redux HD): SAVE GAME's <see cref="Write"/>, its disk's work off the game's thread: refused at once as
    /// Write refuses (or when a part can't be made); else the campaign's parts made in memory now (the WIP 15 review's
    /// Other 4: nothing packed or written in the press), then packed, written beside the old save, put in its place
    /// (flushed, renamed, its folder flushed) and the saves looked at again on a thread of its own. None then:
    /// <see cref="WriteEnded"/> tells how it went.
    /// </summary>
    std::optional<MCWritten> BeginWrite(std::string_view name);

    /// <summary>What a write does once the save is on the disk.</summary>
    enum class MCThen : uint8_t
    {
        /// <summary>The saves are looked at again, for a screen that lists them.</summary>
        Look,
        /// <summary>Nothing: the battle goes on, and the next screen to list them looks.</summary>
        Nothing,
    };

    /// <summary>
    /// Port-only (Redux HD; SPEC-mission-save.md): the same for <paramref name="save"/>, a mission's battle: refused as
    /// <see cref="BeginWrite"/> refuses, else packed and written on the write's own thread.
    /// </summary>
    std::optional<MCWritten> BeginWriteMission(std::string_view name, MCMissionSaveFile save, MCThen then);

    /// <summary>
    /// Port-only (the same): quick save <paramref name="save"/> begun into <paramref name="slot"/>, never over a save that
    /// isn't a quick one, its end told by <see cref="WriteEnded"/> of <see cref="MCThen::Nothing"/>.
    /// </summary>
    std::optional<MCWritten> BeginWriteQuick(const std::string& slot, MCMissionSaveFile save);

    /// <summary>
    /// Port-only (Redux HD): the write begun (<see cref="BeginWrite"/>) once it has ended, taken in (the list as its look
    /// found it), from the game's thread each frame: how it went; none while it runs, or with none begun. A quick
    /// save's (<see cref="MCThen::Nothing"/>) and a screen's are told apart: neither takes the other's.
    /// </summary>
    std::optional<MCWritten> WriteEnded(MCThen then = MCThen::Look);

    /// <summary>Whether a write begun runs, or has ended and waits for <see cref="WriteEnded"/>.</summary>
    bool Writes() const
    {
        return (_Look != nullptr && _Look->Writing.has_value()) ||
               std::ranges::any_of(_Written,
                                   [](const std::optional<MCWritten>& written) { return written.has_value(); });
    }

    /// <summary>The first default name with no save (the game's "savegame%03i", from 0, as today); none past 999.</summary>
    static std::optional<std::string> FreeName();
    /// <summary>
    /// Port-only (SPEC-mission-save.md): the name SAVE GAME's box starts with in a battle: the mission's number and name,
    /// cut at a word to fit the box, and its time ("M3 The Ambush 12.40": no file's name takes a colon).
    /// </summary>
    static std::string BattleName(const MCMissionLaunch& launch, float time);
    /// <summary>The longest name a save's box takes (ui/saves.rml's maxlength).</summary>
    static constexpr size_t MostNameLength = 31;

    /// <summary>
    /// The save the campaign would make now (SAVE GAME's "This save"): <paramref name="campaign"/>'s scenario
    /// <paramref name="mission"/> (the logistics' CurrentMission) with <paramref name="points"/> RP, named, unwritten.
    /// </summary>
    static MCSave Unsaved(MCCampaign campaign, int32_t mission, uint32_t points);
    /// <summary>
    /// Port-only (SPEC-mission-save.md): the save the battle <paramref name="launch"/> began would make
    /// <paramref name="time"/> seconds in, unwritten.
    /// </summary>
    static MCSave Unsaved(const MCMissionLaunch& launch, float time);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): a co-op campaign's mission as HOST GAME and LOAD
    /// GAME name it: the release's own <paramref name="campaign"/>'s scenario <paramref name="mission"/> (a co-op copy's
    /// MCCoopCampaign::Mission), or with none the one its start file opens on (a new co-op campaign's first), named
    /// from the game's own data whichever plays (the main menu holds a fan campaign's). Unread (its Read false) when its
    /// data names no such mission.
    /// </summary>
    static MCSave ReleaseMission(MCCampaign campaign, std::optional<int32_t> mission);
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): the same of package <paramref name="package"/>'s campaign
    /// (none: the release's own), its data read without playing it unless it's in play. With
    /// <paramref name="scenario"/> (the one a copy's save names), the mission is that one, wherever an update of the
    /// package moved it.
    /// </summary>
    static MCSave CampaignMission(MCCampaign campaign, const std::optional<std::string>& package,
                                  std::optional<int32_t> mission, std::string_view scenario = {});

    /// <summary>Port-only (Redux HD): a file's time <paramref name="written"/> (its last write), as SDL tells time.</summary>
    static SDL_Time TimeOf(std::filesystem::file_time_type written);

    /// <summary>
    /// Whether <paramref name="name"/> can name a save's file on every system the game runs on: not empty or blank, no
    /// folder, drive or control character in it, not ending in a dot or a space, and not a name Windows keeps for a
    /// device (CON, PRN, AUX, NUL, COM0-9, LPT0-9, with or without an extension).
    /// </summary>
    static bool CanName(std::string_view name);

    /// <summary>Counts every change of the list, so a view can tell when to read it again.</summary>
    uint64_t Revision() const;

    /// <summary>
    /// Port-only (CAMPAIGNS): campaign <paramref name="campaign"/>'s missions (its master mission file's scenarios up to its
    /// LastScenario, read once), and the scenario its first one plays ("mis0101"); none, and empty, when its data can't be read.
    /// </summary>
    size_t MissionsOf(MCCampaign campaign);
    std::string FirstScenarioOf(MCCampaign campaign);
    /// <summary>
    /// Port-only (SPEC-campaigns.md): the same of package <paramref name="package"/>'s campaign (none: the release's own),
    /// its data read without playing it (MCFanCampaign::MCReader) unless it's in play; none for a package the game
    /// folder hasn't.
    /// </summary>
    size_t MissionsOf(MCCampaign campaign, const std::optional<std::string>& package);
    std::string FirstScenarioOf(MCCampaign campaign, const std::optional<std::string>& package);
    /// <summary>
    /// Port-only (the r16 review): the same, the game folder's packages as <paramref name="installed"/> has them
    /// (MCFanCampaign::Installed's, taken once for all of CAMPAIGNS' rows), not looked at again.
    /// </summary>
    std::string FirstScenarioOf(MCCampaign campaign, const std::optional<std::string>& package,
                                const std::vector<MCFanCampaign::MCPackage>& installed);

    /// <summary>
    /// The campaign's master mission file ("mechcmdr1") and start file ("start0", the save NEW CAMPAIGN opens), as the
    /// game's data and every package name them.
    /// </summary>
    static std::string_view MasterFileOf(MCCampaign campaign);
    static std::string_view StartFileOf(MCCampaign campaign);

    /// <summary>The campaign's name ("Original campaign") and its short one, for a list's column ("Original").</summary>
    static std::string_view CampaignName(MCCampaign campaign);
    static std::string_view CampaignShortName(MCCampaign campaign);

    /// <summary>Resource points as the menus write them, their thousands marked: "325,000".</summary>
    static std::string PointsText(uint32_t points);

    /// <summary>
    /// Port-only (SPEC-mission-save.md): a battle's time <paramref name="seconds"/> as the menus write it, its minutes
    /// and seconds: "12:40".
    /// </summary>
    static std::string BattleTimeText(float seconds);

    /// <summary>When a save was written, for a list: "Today 21:52", "Yesterday 23:05", "18 Nov 23:30", "18 Nov 2025".</summary>
    std::string DateText(SDL_Time saved) const;

    /// <summary>The same in a sentence: "today at 21:52", "yesterday at 23:05", "on 18 Nov at 23:30".</summary>
    std::string DateSentence(SDL_Time saved) const;

    /// <summary>
    /// Port-only (SOLO MISSIONS' WON): the day alone, for a column: "Today", "Yesterday", "18 Nov", "18 Nov 2025".
    /// </summary>
    std::string DayText(SDL_Time saved) const;

    /// <summary>The time now, by the clock the dates are told by (<see cref="SetClock"/>).</summary>
    SDL_Time Now() const;

    /// <summary>Whether the saves' disk has room for a save (Port-only, Redux HD 0.9.1: and for a mission's start).</summary>
    bool HasRoom() const;

    /// <summary>For the tests: the clock the dates are told by (the system's, local time, without one).</summary>
    void SetClock(std::function<SDL_Time()> clock);

    /// <summary>For the tests: the bytes free on the saves' disk (the disk's own without one).</summary>
    void SetRoom(std::function<std::uintmax_t()> room) { _Room = std::move(room); }

    /// <summary>For the tests: how a save's file is deleted, whether it's gone (MCFileSystem::RemoveSave without one).</summary>
    void SetRemove(std::function<bool(std::string_view gamePath)> remove) { _Remove = std::move(remove); }

    /// <summary>
    /// For the tests: how a write begun (<see cref="BeginWrite"/>) packs and commits its save's parts, on the write's own
    /// thread (MCMissionLogisticsBridge::CommitSave without one).
    /// </summary>
    void SetCommit(std::function<int32_t(const MCMissionLogisticsBridge::MCSaveParts&)> commit)
    {
        _Commit = std::move(commit);
    }

    /// <summary>For the tests: the saves read (their files opened) since the game started, by refreshes and looks.</summary>
    uint64_t ReadCount() const { return _Reads; }

    /// <summary>Port-only: how many looks at the save folder were taken in (the tests').</summary>
    uint64_t LookCount() const { return _Looks; }

private:
    /// <summary>The campaigns (<see cref="MCCampaign"/>'s).</summary>
    static constexpr size_t Campaigns = 2;
    /// <summary>The data folders the scenarios and names are read from: the game's and the launcher's.</summary>
    static constexpr size_t DataRoots = 2;

    /// <summary>A campaign's master mission file's scenarios: each one's file and its operation and mission numbers.</summary>
    struct MCScenario
    {
        std::string File;
        int32_t Operation = 0;
        int32_t Mission = 0;
        /// <summary>
        /// Port-only (Redux HD): its operation's name, in UTF-8, where the master file gives one, as a map maker's campaign's
        /// does (logistics/MCCampaignFiles.h); empty for its briefing's.
        /// </summary>
        std::string OperationName;
        /// <summary>
        /// Whether the campaign plays it: up to its <c>LastScenario</c>, where the campaign ends (the original's master
        /// file lists 71 scenarios and plays 30).
        /// </summary>
        bool InCampaign = true;
        /// <summary>
        /// Port-only (SPEC-campaigns.md): a leading scenario whose mission file its data hasn't, which no start plays
        /// (Exodus's and Xenocide's first, placeholders: their start files begin at the next).
        /// </summary>
        bool Absent = false;
        /// <summary>
        /// Port-only (CAMPAIGNS' page): the one its campaign's start file opens on, NEW CAMPAIGN's first mission (X-Ray's
        /// second: its first, on a blank map, is never played).
        /// </summary>
        bool Opens = false;
    };

    /// <summary>
    /// The scenario a campaign's first mission plays: the one its start file opens on, else its first one its data has;
    /// none when it has none.
    /// </summary>
    static std::string FirstOf(const std::vector<MCScenario>& scenarios);
    /// <summary>Its place in <paramref name="scenarios"/> (<see cref="FirstOf"/>'s); none when there are none.</summary>
    static std::optional<size_t> FirstAt(const std::vector<MCScenario>& scenarios);

    /// <summary>
    /// Port-only (CAMPAIGNS' page): marks the one of <paramref name="scenarios"/> that <paramref name="campaign"/>'s start
    /// file opens on (its mission number, as NEW CAMPAIGN plays it), read through <paramref name="reader"/> (none: the
    /// data in play); none marked when it can't be read or names none of them.
    /// </summary>
    static void MarkOpening(std::vector<MCScenario>& scenarios, MCCampaign campaign,
                            MCOptionalRef<MCFanCampaign::MCReader> reader);

    /// <summary>What a scenario's briefing names, read once (the game's data doesn't change while it runs).</summary>
    struct MCNamed
    {
        std::string Operation;
        std::string Mission;
        /// <summary>Port-only (the Astra review's a4-9): the map its mission file names; empty when it names none.</summary>
        std::string Map;
    };

    /// <summary>
    /// Port-only (SPEC-campaigns.md): a campaign's data a look reads saves of: the release's own or a fan campaign's
    /// package (none: the release's), its name as its <c>campaign.json</c> gives it (its version in it: what's kept of its
    /// data is read again once it changes), whether it was removed, and the reader of its data (none: the data in play,
    /// read as the game reads its files).
    /// </summary>
    struct MCLookedCampaign
    {
        std::optional<std::string> Package;
        std::string Name;
        /// <summary>Port-only (the r16 review): its package's campaign.json's stamp; a new version's reads it again.</summary>
        MCFanCampaign::MCManifestStamp Stamp;
        bool Removed = false;
        std::shared_ptr<MCFanCampaign::MCReader> Reader;
        /// <summary>
        /// Port-only (the r16 review): its campaigns whose scenarios aren't kept yet (the slots its package fills), read
        /// by its look off the game's thread (Scenarios) and kept as it's taken in: CAMPAIGNS' first fill reads none of
        /// its package's archives on the game's thread.
        /// </summary>
        std::array<bool, Campaigns> Unread{};
        std::array<std::optional<std::vector<MCScenario>>, Campaigns> Scenarios;
    };

    /// <summary>A campaign's data's scenarios and names, as read once (<see cref="KeptFacts"/>).</summary>
    struct MCFacts
    {
        /// <summary>The package's name and stamp they were read for (MCLookedCampaign's).</summary>
        std::string Name;
        MCFanCampaign::MCManifestStamp Stamp;
        /// <summary>Its campaigns' scenarios, by campaign, and their names by scenario (lower case).</summary>
        std::array<std::optional<std::vector<MCScenario>>, Campaigns> Scenarios;
        std::unordered_map<std::string, MCNamed> Named;
    };

    /// <summary>A save's file as a look found it: its name, where it is, its size and time, and its settings as read.</summary>
    struct MCSeen
    {
        std::string Name;
        bool InUserFolder = false;
        bool InGameFolder = false;
        std::filesystem::path File;
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Written;
        /// <summary>When it was written, as SDL tells time (0 if that can't be told).</summary>
        SDL_Time Saved = 0;
        /// <summary>Its settings; none for a damaged save.</summary>
        std::optional<MCSettings> Settings;
        /// <summary>Port-only: its campaign's package (none: the release's), and whether it was removed.</summary>
        std::optional<std::string> Package;
        bool Removed = false;
        /// <summary>Its package's stamp (MCLookedCampaign's): another version got names its save again.</summary>
        MCFanCampaign::MCManifestStamp Stamp;

        /// <summary>Whether it's the same file as <paramref name="other"/>, unchanged.</summary>
        bool Same(const MCSeen& other) const;
    };

    /// <summary>
    /// What a look found: the save folder it looked in, its saves (and how many it read), whether it has a .sol; the
    /// campaigns it looked at (their readers, their archives opened, name their saves' missions as it's taken in).
    /// </summary>
    struct MCLooked
    {
        std::string Folder;
        std::vector<MCSeen> Saves;
        uint64_t Reads = 0;
        bool Solos = false;
        std::vector<MCLookedCampaign> Campaigns;
    };

    /// <summary>
    /// A look off the game's thread (<see cref="Look"/>): its thread, and what it found once it's done. A write's
    /// (<see cref="BeginWrite"/>) commits the save first: its name, and the commit's result once done.
    /// </summary>
    struct MCLookJob
    {
        std::atomic<bool> Done = false;
        MCLooked Looked;
        std::optional<std::string> Writing;
        int32_t Committed = 0;
        /// <summary>Whether it looks (a write in a battle doesn't: <see cref="MCThen::Nothing"/>).</summary>
        bool Looks = true;
        std::jthread Thread;
    };

    /// <summary>
    /// The saves in save folder <paramref name="folder"/> of each of <paramref name="campaigns"/>, each read unless
    /// <paramref name="known"/> has its file unchanged. From any thread: it reads the save folder's files only, as the
    /// read-ahead's threads do, and opens the archives of a campaign not in play whose saves it read.
    /// </summary>
    static MCLooked LookIn(const std::string& folder, const std::vector<MCSeen>& known,
                           std::vector<MCLookedCampaign> campaigns);

    /// <summary>
    /// The campaigns a look reads saves of (the game's thread's): the data in play's, then the release's own when a fan
    /// campaign is in play, then every other package the game knows (MCFanCampaign::Known), each with a reader.
    /// </summary>
    std::vector<MCLookedCampaign> CampaignsToLook();

    /// <summary>
    /// <paramref name="campaign"/>'s campaigns its look reads the scenarios of: those of <paramref name="fills"/> whose
    /// scenarios aren't kept (MCLookedCampaign::Unread).
    /// </summary>
    void MarkUnread(MCLookedCampaign& campaign, const std::array<bool, Campaigns>& fills);

    /// <summary>The data in play's campaign, read as the game reads its files (no reader).</summary>
    static MCLookedCampaign InPlayCampaign();

    /// <summary>Whether <paramref name="package"/> is the one in play (none: the release's own).</summary>
    static bool InPlay(const std::optional<std::string>& package);

    /// <summary>
    /// Package <paramref name="package"/>'s campaigns (none: the release's own) as looked at without playing them, the
    /// package as <paramref name="installed"/> has it, with no reader yet; none when that hasn't it.
    /// </summary>
    static std::optional<MCLookedCampaign> LookedOf(const std::optional<std::string>& package,
                                                    const std::vector<MCFanCampaign::MCPackage>& installed);

    /// <summary>The scenarios of <paramref name="scenarios"/> its campaign plays, by their files' names, in order.</summary>
    static std::vector<std::string> FilesPlayed(const std::vector<MCScenario>& scenarios);

    /// <summary>What reads the files of <paramref name="package"/>'s data; none for the one in play, read as the game reads its own.</summary>
    static std::optional<MCFanCampaign::MCReader> ReaderOf(const std::optional<std::string>& package);

    /// <summary><paramref name="campaign"/>'s data's scenarios and names as kept, forgotten when its package's name changed.</summary>
    MCFacts& KeptFacts(const MCLookedCampaign& campaign);

    /// <summary>A look taken in: the list made again from it when a save changed; none of it when the folder has since.</summary>
    void TakeIn(MCLooked looked);

    /// <summary>The look running or done, waited for and taken in; nothing without one.</summary>
    void FinishLook();

    /// <summary>
    /// Campaign <paramref name="campaign"/>'s scenarios (its master mission file's), read once, of the data in play or of
    /// <paramref name="data"/>'s.
    /// </summary>
    const std::vector<MCScenario>& ScenariosOf(MCCampaign campaign);
    const std::vector<MCScenario>& ScenariosOf(MCCampaign campaign, const MCLookedCampaign& data);
    /// <summary>The same of package <paramref name="package"/>'s (none: the release's own); none for one not installed.</summary>
    const std::vector<MCScenario>& ScenariosOf(MCCampaign campaign, const std::optional<std::string>& package);
    const std::vector<MCScenario>& ScenariosOf(MCCampaign campaign, const std::optional<std::string>& package,
                                               const std::vector<MCFanCampaign::MCPackage>& installed);
    /// <summary>
    /// Whether the game's data folders changed since the scenarios and names were read (the tests' own installs, a fan
    /// campaign's data changed in place): they're forgotten then, to be read again.
    /// </summary>
    bool DataChanged();

    /// <summary>
    /// The scenarios a campaign's master mission file lists, read as the load reads it (MCMission::ReadMissionLists);
    /// the error when it can't be read (MCFile's, FILE_NOT_FOUND for none; a block or entry the load needs missing;
    /// MCMission::EmptyList for no scenario), the log told naming it. From the data in play, or through
    /// <paramref name="reader"/>.
    /// </summary>
    static std::expected<std::vector<MCScenario>, int32_t> OpenScenarios(
        std::string_view master, MCOptionalRef<MCFanCampaign::MCReader> reader = std::nullopt);
    /// <summary>The same, none when it can't be read.</summary>
    static std::vector<MCScenario> ReadScenarios(std::string_view master,
                                                 MCOptionalRef<MCFanCampaign::MCReader> reader = std::nullopt);
    /// <summary>
    /// <paramref name="save"/>'s mission <paramref name="scenario"/>, named by its briefing (read once), of the data in
    /// play or of <paramref name="data"/>'s.
    /// </summary>
    void NameMission(MCSave& save, const MCScenario& scenario);
    void NameMission(MCSave& save, const MCScenario& scenario, const MCLookedCampaign& data);
    /// <summary>What mission file <paramref name="scenario"/> of <paramref name="data"/>'s campaign names, read once.</summary>
    const MCNamed& NamedOf(const std::string& scenario, const MCLookedCampaign& data);
    /// <summary>
    /// <paramref name="campaign"/>'s scenario <paramref name="mission"/> of <paramref name="data"/>'s campaign as a save
    /// unwritten would show it, with <paramref name="points"/> RP (<see cref="Unsaved"/>, <see cref="ReleaseMission"/>).
    /// </summary>
    MCSave Named(MCCampaign campaign, int32_t mission, uint32_t points, const MCLookedCampaign& data);
    /// <summary>
    /// <paramref name="save"/> told from its <paramref name="settings"/>: its campaign, mission and points, from
    /// <paramref name="data"/>'s campaign; a removed package's by its name's numbers alone.
    /// </summary>
    void ReadSave(MCSave& save, const MCSettings& settings, const MCLookedCampaign& data);
    /// <summary>Why a save can't be written as <paramref name="name"/>, the log told; none when it can.</summary>
    std::optional<MCWritten> Refusal(std::string_view name) const;
    /// <summary>
    /// The same for a battle's <paramref name="save"/>, whose own load must take it: one it would refuse never goes over
    /// a good save.
    /// </summary>
    std::optional<MCWritten> Refusal(std::string_view name, const MCMissionSaveFile& save) const;
    /// <summary>
    /// <paramref name="commit"/> (the save written, 0 or its error) run on a thread of its own, then <paramref name="then"/>.
    /// </summary>
    void StartWrite(std::string_view name, std::function<int32_t()> commit, MCThen then);
    /// <summary>How the write of <paramref name="name"/> went, by its result (0, or the bridge's error).</summary>
    MCWritten WrittenOf(std::string_view name, int32_t result) const;

    std::vector<MCSave> _Saves;
    uint64_t _Revision = 0;
    /// <summary>The save files as the last look found them, in the save folder it looked in.</summary>
    std::vector<MCSeen> _Seen;
    std::string _SeenFolder;
    bool _Solos = false;
    uint64_t _Reads = 0;
    uint64_t _Looks = 0;
    std::unique_ptr<MCLookJob> _Look;
    /// <summary>How the writes begun went, the last with each MCThen, until <see cref="WriteEnded"/> tells it.</summary>
    std::array<std::optional<MCWritten>, 2> _Written;
    /// <summary>
    /// The campaigns' scenarios and names, read once from the game's data folders (the game's, the launcher's): by
    /// package (port-only, SPEC-campaigns.md: the release's own by an empty one).
    /// </summary>
    std::map<std::string, MCFacts> _Facts;
    std::array<std::filesystem::path, DataRoots> _DataRoots;
    std::function<SDL_Time()> _Clock;
    std::function<std::uintmax_t()> _Room;
    std::function<bool(std::string_view gamePath)> _Remove;
    std::function<int32_t(const MCMissionLogisticsBridge::MCSaveParts&)> _Commit;
};
