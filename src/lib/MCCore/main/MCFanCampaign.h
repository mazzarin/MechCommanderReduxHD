#pragma once

#include "gui/MCScreenChange.h"
#include "lib/MCOptionalRef.h"

class MCFitIniFile;
struct MCModSet;
struct MCFoundFile;

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only (Redux HD's fan campaigns, SPEC-campaigns.md): a fan campaign's package played in place of the game's own
/// data. A package is the files a fan release changed (its campaign and start files, missions, archives, art) and its
/// <c>campaign.json</c>, in the game folder's <c>Campaigns\&lt;id&gt;\</c> (tools/campaigns/import_campaign.py in the
/// workspace makes it). Played, it lies over the game's data as its authors copied their files over their game folder
/// (MCFileSystem::SetCampaignRoots), and the game's writes for it (its saves, the temp files) go in the user folder's
/// <c>Campaigns\&lt;id&gt;\</c>. A package may sit on others ("Over other packages": its <c>campaign.json</c>'s
/// <c>"over"</c>), which then lie between it and the game's data; it plays only while the game folder has them all. The game starts in its own data (the command line's <c>--campaign &lt;id&gt;</c> starts it
/// in a campaign instead: the tests'), and CAMPAIGNS, LOAD GAME and CONTINUE change it in place (<see cref="Change"/>).
/// </summary>
namespace MCFanCampaign
{
    /// <summary>The folder a package is in, in the game folder, and its writes, in the user folder.</summary>
    inline constexpr std::string_view Folder = "Campaigns";

    /// <summary>A package's description: its id, version, name, its campaigns and their authors.</summary>
    inline constexpr std::string_view Manifest = "campaign.json";

    /// <summary>The command line's word naming the campaign a start plays.</summary>
    inline constexpr std::string_view Option = "--campaign";

    /// <summary>
    /// The campaigns the player added (logistics/MCAddedMaps.h), each by its id with the folder it's unpacked to, a
    /// package's: known beside those of the game folder from now on, after them, and none of the updater's. One whose id
    /// the game folder has a package by is left out, the log saying so. As the game starts, before <see cref="Choose"/>.
    /// </summary>
    void SetAdded(std::map<std::string, std::filesystem::path, std::less<>> added);

    /// <summary>
    /// Whether package <paramref name="id"/> is one the player added (<see cref="SetAdded"/>), rather than the game
    /// folder's.
    /// </summary>
    bool IsAdded(std::string_view id);

    /// <summary>The slots a campaign fills, as <c>campaign.json</c> names them: MechCommander's and Desperate Measures'.</summary>
    inline constexpr std::string_view OriginalSlot = "original";
    inline constexpr std::string_view ExpansionSlot = "expansion";

    /// <summary>
    /// Whether <paramref name="id"/> can name a package: 1 to 32 of the ASCII letters a-z, digits and '-', not starting
    /// with '-'. It names folders, so nothing else is taken.
    /// </summary>
    bool IsId(std::string_view id);

    /// <summary>
    /// Port-only (SPEC-campaigns.md, CAMPAIGNS' pages): the game path of the picture the release ships for package
    /// <paramref name="id"/>'s campaign in slot <paramref name="slot"/>, shown while the package isn't got:
    /// <c>data\campaigns\&lt;id&gt;.&lt;slot&gt;.tga</c>, its first mission's briefing map as its package has it (the
    /// release script copies it there, outside <see cref="Folder"/>, so a REMOVE keeps it). None for an id
    /// <see cref="IsId"/> refuses or a slot not <see cref="OriginalSlot"/> or <see cref="ExpansionSlot"/>.
    /// </summary>
    std::optional<std::string> PicturePath(std::string_view id, std::string_view slot);

    /// <summary>
    /// A package played: its id and name, its folder, the packages it sits on and the folder its writes go to.
    /// </summary>
    struct MCPlayed
    {
        std::string Id;
        /// <summary>The package's name, as its <c>campaign.json</c> gives it ("Darkest Hours 4.2").</summary>
        std::string Name;
        /// <summary>Its name as the menus give it, its version left off ("Darkest Hours").</summary>
        std::string Title;
        std::filesystem::path Package;
        std::filesystem::path Writes;
        /// <summary>
        /// The ids of the packages it sits on, bottom first, as its <c>campaign.json</c>'s <c>"over"</c> names them; and
        /// their folders, top first, as they're read after its own (MCFileSystem::SetCampaignRoots). None: over the
        /// game's data.
        /// </summary>
        std::vector<std::string> Over;
        std::vector<std::filesystem::path> Bases;
        /// <summary>
        /// Its version, and those of the packages it sits on, in <see cref="Over"/>'s order, as each one's
        /// <c>campaign.json</c> gives it (none when it doesn't): what a save says it was made with
        /// (<see cref="WriteSaveRecord"/>).
        /// </summary>
        std::optional<std::string> Version;
        std::vector<std::optional<std::string>> BaseVersions;
    };

    /// <summary>
    /// The package <paramref name="id"/> in <paramref name="gameFolder"/>, its writes in <paramref name="userFolder"/>:
    /// its folder there, holding a <c>campaign.json</c> that names it, and every package its <c>"over"</c> names there
    /// (each a package naming a campaign, not it, over the game's data itself: one level only). Else why it can't play.
    /// </summary>
    std::expected<MCPlayed, std::string> Find(const std::filesystem::path& gameFolder,
                                              const std::filesystem::path& userFolder, std::string_view id);

    /// <summary>
    /// The package <paramref name="id"/> (the command line's) a start plays, as <see cref="Find"/> finds it. None, and
    /// why logged, when the game folder doesn't have it (removed) or no package can have that name: the game's own data
    /// plays.
    /// </summary>
    std::optional<MCPlayed> Choose(const std::filesystem::path& gameFolder, const std::filesystem::path& userFolder,
                                   std::string_view id);

    /// <summary>
    /// What the game's data is: a package's, or the game's own, with the player's mods (SPEC-mods.md) or without. A fan
    /// campaign plays without mods. The id alone, or none, is without.
    /// </summary>
    struct MCData
    {
        std::optional<std::string> Package;
        std::shared_ptr<const MCModSet> Mods;

        MCData() = default;
        MCData(std::nullopt_t /*own*/) {}
        MCData(std::string id) : Package(std::move(id)) {}
        MCData(std::optional<std::string> id) : Package(std::move(id)) {}
        explicit MCData(std::shared_ptr<const MCModSet> mods) : Mods(std::move(mods)) {}

        /// <summary>The same package, and mods that play the same.</summary>
        bool operator==(const MCData& other) const;
    };

    /// <summary>
    /// Plays <paramref name="played"/>, laid over the game's data (MCFileSystem::SetCampaignRoots), or the game's own data
    /// for none. Before the game opens its data (SystemInit); after, <see cref="Change"/> changes it.
    /// </summary>
    void Play(std::optional<MCPlayed> played);

    /// <summary>The package whose data the game plays now (<see cref="Play"/>'s); none: the game's own.</summary>
    const std::optional<MCPlayed>& InPlay();

    /// <summary>The id of the package in play (<see cref="InPlay"/>); none: the game's own.</summary>
    std::optional<std::string> InPlayId();

    /// <summary>The data in play: the package and the mods.</summary>
    const MCData& InPlayData();

    /// <summary>
    /// Port-only (SPEC-campaigns.md, "One at a time, changed in place"): the game's data changed to
    /// <paramref name="data"/>: a package's laid over the game's own (none: the game's own), with no restart. What reads the game's
    /// files off the game's thread is stopped or waited for (the files and music read ahead, the match maps' look, the
    /// saves' look, the menus' readers, the operation's video opened ahead); the archives are let go of with what was kept
    /// from them (the descriptions, the data hashes, logistics' pictures), the package laid over the data and the
    /// archives opened again; what's kept across missions is read again at its next use (MCReleaseData::Changed: the
    /// component list, logistics' tables), and the menus' game pictures as they're next read ahead (MCRmlArt::
    /// GameDataChanged: the screen fading out keeps drawing its own until <see cref="Shown"/>). Nothing when it plays
    /// already. The game's thread's, between screens: a change of screen's first piece (<see cref="ChangePiece"/>), or a
    /// swap in place over the painting (MULTIPLAYER's, SOLO MISSIONS').
    /// </summary>
    /// <returns>Whether the data is <paramref name="data"/>'s now: false for a package the game folder hasn't (removed),
    /// or whose files the updater is changing (a GET or REMOVE under way, or a REMOVE chosen: MCUpdater's change of sets
    /// checks the campaign in play as it begins, so one started after could have its files moved out under it), the log
    /// saying why, the data as it was; or for one whose saves' folder can't be made, the game's own data then. Port-only
    /// (the Astra review's a3-2): <paramref name="why"/>, given, is set to a sentence saying why for the player ("Darkest
    /// Hours is downloading.").</returns>
    bool Change(const MCData& data, MCOptionalRef<std::string> why = std::nullopt);

    /// <summary>
    /// The change to <paramref name="data"/>'s data (<see cref="Change"/>) as a change of screen's first piece, the rest of
    /// its job, <paramref name="then"/>, run after it once the data is <paramref name="data"/>'s; refused, the data as it
    /// was, <paramref name="refused"/> runs in their place (a load or start left undone, never run in the wrong data),
    /// given the sentence saying why (<see cref="Change"/>'s).
    /// Port-only (the Astra review's a3-6): a change of the data waits for the screen to be dark, so the screen shown
    /// fades out live rather than stopping for it (every archive closed and opened again, 10-15 ms warm on this Mac, more
    /// on a cold disk); with the data <paramref name="data"/>'s already, <paramref name="then"/> runs at once.
    /// </summary>
    MCScreenChange::MCPiece ChangePiece(MCData data, std::vector<MCScreenChange::MCPiece> then,
                                        std::function<void(const std::string&)> refused);

    /// <summary>
    /// A change's screen dark (its show's first step), or a swap in place done: the game's pictures the screen fading out
    /// drew let go of, so their next draws take the new data's (MCRmlArt::ReleaseChangedArt).
    /// </summary>
    void Shown();

    /// <summary>
    /// The package whose campaign the game holds: the one in play when a campaign last started or a save last loaded
    /// (<see cref="Hold"/>), kept while MULTIPLAYER and SOLO MISSIONS play the game's own data and changed back to as the
    /// main menu comes back; none: the game's own.
    /// </summary>
    const std::optional<std::string>& Held();

    /// <summary>The same with its mods: what the campaign held was started or loaded with.</summary>
    const MCData& HeldData();

    /// <summary>A campaign started or a save loaded: the package in play is the one held (<see cref="Held"/>).</summary>
    void Hold();

    /// <summary>
    /// Port-only (SPEC-campaigns.md): what a fan campaign's save says of the mission it opens on: the package it's of, and
    /// the mission's scenario ("mis0203"), which a later version of the package may have at another place.
    /// </summary>
    struct MCSaveRecord
    {
        std::string Package;
        std::string Mission;

        bool operator==(const MCSaveRecord&) const = default;
    };

    /// <summary>
    /// The scenarios a campaign plays of those its master mission file lists (<paramref name="scenarios"/>): up to its
    /// <paramref name="last"/> (its LastScenario; all without one). MechCommander's lists 71 and plays 30.
    /// </summary>
    std::span<const std::string> PlayedScenarios(std::span<const std::string> scenarios, std::optional<uint32_t> last);

    /// <summary>
    /// Port-only (SPEC-campaigns.md): writes the package in play into a save's campaign file <paramref name="file"/>, a
    /// block of its own ([FanCampaign]) older games never look for: its id and version, those of the packages it sits
    /// on, and <paramref name="mission"/>, the scenario the save opens on (left out when empty: the campaign's end).
    /// Nothing for the game's own campaigns, whose saves are as they were.
    /// </summary>
    void WriteSaveRecord(MCFitIniFile& file, std::string_view mission);

    /// <summary>
    /// The record in a save's campaign file <paramref name="file"/> (<see cref="WriteSaveRecord"/>), whose current block
    /// changes; none for the game's own campaigns' saves, those made before there was one, and one at a campaign's end.
    /// </summary>
    std::optional<MCSaveRecord> ReadSaveRecord(MCFitIniFile& file);

    /// <summary>
    /// Where the mission a save names by number <paramref name="number"/> and by scenario <paramref name="mission"/> is
    /// in its campaign's <paramref name="scenarios"/> now (those it plays, <see cref="PlayedScenarios"/>): at its number
    /// when that's still the scenario, else at the nearest place that has it (a campaign may list one twice); none when
    /// the campaign no longer does.
    /// </summary>
    std::optional<int32_t> MissionNow(std::span<const std::string> scenarios, int32_t number, std::string_view mission);

    /// <summary>A campaign a package holds, as its <c>campaign.json</c> gives it.</summary>
    struct MCCampaign
    {
        /// <summary>Its slot: Desperate Measures' (<c>xmechcmdr1</c>, <c>xstart0</c>), else MechCommander's.</summary>
        bool Expansion = false;
        std::string Name;
        /// <summary>
        /// Its credit: its CAMPAIGNS row's ("Akula, remade by RizZen and magicX") and its page's (the row's unless
        /// longer: "RizZen and NimoStar, with Andrew Kato").
        /// </summary>
        std::string Credit;
        std::string PageCredit;
        /// <summary>Its name for LOAD GAME's campaign column ("DH Original"): its name unless it gives a shorter one.</summary>
        std::string Short;
        /// <summary>Its missions; 0 when it doesn't say.</summary>
        size_t Missions = 0;
        /// <summary>
        /// What a merge holds, a sentence for its CAMPAIGNS page ("MechCommander's campaign with X-Ray, Xenocide and
        /// Exodus, in one."); empty for a campaign of its own.
        /// </summary>
        std::string Summary;
    };

    /// <summary>
    /// Port-only (the r16 review): a package's <c>campaign.json</c> as read: its version, and the file's size and time.
    /// Each version got changes it, so what was read of the package's data before is read again.
    /// </summary>
    struct MCManifestStamp
    {
        std::optional<std::string> Version;
        std::uintmax_t Size = 0;
        std::filesystem::file_time_type Written;

        bool operator==(const MCManifestStamp&) const = default;
    };

    /// <summary>A package in the game folder: its id, its names, its folder, its size and its campaigns.</summary>
    struct MCPackage
    {
        std::string Id;
        /// <summary>Its name ("Darkest Hours 4.2"), and as the menus give it, its version left off ("Darkest Hours").</summary>
        std::string Name;
        std::string Title;
        std::filesystem::path Folder;
        /// <summary>Its files' bytes, as its <c>campaign.json</c> counts them.</summary>
        uint64_t Bytes = 0;
        /// <summary>Its campaigns, MechCommander's slot first.</summary>
        std::vector<MCCampaign> Campaigns;
        /// <summary>
        /// The ids of the packages it sits on, bottom first, as its <c>campaign.json</c>'s <c>"over"</c> names them
        /// (SPEC-campaigns.md's "Over other packages"); none: over the game's data.
        /// </summary>
        std::vector<std::string> Over;
        /// <summary>
        /// Whether the game folder no longer has it (<see cref="Known"/>'s): known by what was kept of it as it was played,
        /// its saves left in the user folder.
        /// </summary>
        bool Removed = false;
        /// <summary>Its <c>campaign.json</c>'s stamp (the record's, for a removed one).</summary>
        MCManifestStamp Stamp;
        /// <summary>
        /// What its files that play are: a hash of the names and SHA-256s its <c>campaign.json</c> lists, whatever their
        /// order, without those that only show or sound (its pictures, sounds, movies, HD art, read-ahead lists and
        /// notes). The same in two games when their packages play alike, where the version stays "4.2" as our corrections
        /// change its files. None when it lists none (a map maker's own).
        /// </summary>
        std::optional<uint64_t> PlayedFiles;

        /// <summary>Its campaign in slot <paramref name="expansion"/>; none when it fills only the other.</summary>
        const MCCampaign* CampaignIn(bool expansion) const;
    };

    /// <summary>
    /// The packages in <paramref name="gameFolder"/>'s <c>Campaigns</c> folder that can play, by id, then those the player
    /// added (<see cref="SetAdded"/>), by name: each a folder
    /// holding a <c>campaign.json</c> that names it and a campaign, and every package its <c>"over"</c> names (as
    /// <see cref="Find"/> checks them); one that doesn't is left out, the log saying why (once each time the why
    /// changes). Each <c>campaign.json</c> read once, and again once it changes (its size or time). The game's thread's.
    /// </summary>
    std::vector<MCPackage> Installed(const std::filesystem::path& gameFolder);

    /// <summary>
    /// The packages the game knows: those installed (<see cref="Installed"/>), then those removed whose saves the user
    /// folder keeps (each played once: its <c>Campaigns\&lt;id&gt;\campaign.json</c> there, what <see cref="Play"/> kept of
    /// its own), by id. One the game folder has but that can't play (a package it sits on missing) is a removed one.
    /// The game's thread's.
    /// </summary>
    std::vector<MCPackage> Known(const std::filesystem::path& gameFolder, const std::filesystem::path& userFolder);

    /// <summary>
    /// <see cref="Known"/> from <paramref name="installed"/>, the game folder's packages as <see cref="Installed"/> found
    /// them (port-only, the r16 review: a look's one snapshot, the game folder not looked at again).
    /// </summary>
    std::vector<MCPackage> KnownFrom(std::vector<MCPackage> installed, const std::filesystem::path& userFolder);

    /// <summary>
    /// Port-only (SPEC-campaigns.md: LOAD GAME's ALL, the main menu's CONTINUE, CAMPAIGNS' pages): a campaign's data
    /// read without playing it, as the game's files would be were it in play: the release's own (<paramref name="id"/>
    /// none), or package <paramref name="id"/>'s over it (and over the packages it sits on, as <see cref="Installed"/>
    /// finds them), its writes (its saves) in the user folder, from the folders the game's files are set to now
    /// (MCFileSystem's). Its archives are opened at its first read from them. Any thread's, once made on the game's;
    /// one read at a time.
    /// </summary>
    class MCReader
    {
    public:
        explicit MCReader(std::optional<std::string> id);

        /// <summary>
        /// Port-only (the r16 review): a reader of package <paramref name="id"/>'s data, the packages it sits on as
        /// <paramref name="installed"/> (<see cref="Installed"/>'s, taken once for a look's readers) has them: the game
        /// folder isn't looked at again for each.
        /// </summary>
        MCReader(std::optional<std::string> id, const std::vector<MCPackage>& installed);
        ~MCReader();
        MCReader(const MCReader&) = delete;
        MCReader& operator=(const MCReader&) = delete;

        /// <summary>The package whose data it reads; none: the release's own.</summary>
        const std::optional<std::string>& Id() const { return _Id; }

        /// <summary>The files <paramref name="gamePattern"/> finds (MCFileSystem::FindFileSources's).</summary>
        std::vector<MCFoundFile> FindFileSources(std::string_view gamePattern);

        /// <summary>Where <paramref name="gamePath"/> leads on the disk (MCFileSystem::Resolve's).</summary>
        std::filesystem::path Resolve(std::string_view gamePath);

        /// <summary>A save <paramref name="gamePath"/> deleted (MCFileSystem::RemoveSave's): whether it's gone.</summary>
        bool RemoveSave(std::string_view gamePath);

        /// <summary>
        /// The bytes the game would read for <paramref name="gamePath"/>: a file it made for itself
        /// (MCFileSystem::PutImage), else its loose file, else the archives'.
        /// </summary>
        std::optional<std::vector<uint8_t>> Read(std::string_view gamePath);

        /// <summary>Its archives opened now (a look's, off the game's thread), if they aren't.</summary>
        void OpenArchives();

    private:
        struct MCParts;

        std::optional<std::string> _Id;
        std::unique_ptr<MCParts> _Parts;
    };

    /// <summary>
    /// A package's name as the menus give it, its version <paramref name="version"/> left off its end ("Darkest Hours
    /// 4.2": "Darkest Hours").
    /// </summary>
    std::string TitleOf(const std::string& name, const std::optional<std::string>& version);

    /// <summary>
    /// The credit a campaign's <c>campaign.json</c> gives for one without its own: its authors, each without the note in
    /// brackets after it, joined ("magicX, Salgoth and WolfCross").
    /// </summary>
    std::string CreditOf(const std::vector<std::string>& authors);
}
