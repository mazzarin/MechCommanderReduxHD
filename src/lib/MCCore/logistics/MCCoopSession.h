#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the co-op campaign a game plays in its
// session, the host's or the copy a guest holds, and its seats on the wire. The host's game holds the campaign (a new one
// dealt from a start file, or a kept copy); its room plays the campaign's mission (MCRoomModel::ChooseCoopMission). Each
// guest is told the seat table (CoopSeats) and asks for its seat by its key (CoopSeat); the host seats it by key, never
// by order or name, and sends its save (CoopSave) to every guest that lacks it or holds an older one; a guest whose kept
// copy is newer sends that instead, and the room plays it. A new campaign is dealt again among the seats as each player
// comes, until its first planning begins. Port-only (the workspace's SPEC-coop.md, "Joining"): in a campaign begun, a
// newcomer (a key it keeps no seat for) waits, not in a seat, until the host seats them (SeatPlayer). For the planning each game puts its own seat's company into GlobalLog() (the
// campaign's shop with it); a guest's logistics operations go to the host (CoopOrder, MCCoopOrders), which runs them on
// that seat and sends the seat's state (CoopSeatState), which every game takes whole.

#include "lib/MCOptionalRef.h"
#include "lib/MCRandomId.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopStates.h"
#include "logistics/MCCoopTrade.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "mission/MCMissionResults.h"
#include "network/MCCoopSeatMessages.h"

#include <expected>
#include <functional>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <span>

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the key the copy of the game whose seat
/// secret (MCCoopSeatSecret) is <paramref name="secret"/> is seated by in co-op campaign <paramref name="campaignId"/>:
/// the public half (MCCoopIsKey's spelling) of an Ed25519 key pair made from the SHA-256 of a label, the secret and the
/// campaign's id. The campaign's seats and saves keep it; the private half never leaves the game, which signs with it
/// (MCCoopSignedAsk), so a seat's key is no use to another player. Each campaign's its own.
/// </summary>
std::string MCCoopSeatKey(std::string_view campaignId, std::string_view secret);

/// <summary>This copy's key in co-op campaign <paramref name="campaignId"/> (its own MCCoopSeatSecret()'s).</summary>
std::string MCCoopSeatKey(std::string_view campaignId);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a host's seat table signed: its room's
/// nonce <paramref name="nonce"/> and its key in the table's campaign, the copy whose seat secret is
/// <paramref name="secret"/>, with that key's signature of the two.
/// </summary>
void MCCoopSignTable(MCCoopSeatTable& table, std::string_view nonce, std::string_view secret);

/// <summary>Port-only (Redux HD): whether <paramref name="table"/>'s host key signed its campaign and nonce.</summary>
bool MCCoopTableSigned(const MCCoopSeatTable& table);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): whether a guest asks for a seat in
/// <paramref name="table"/>'s room: its host's key signed its campaign and nonce (MCCoopTableSigned) and, where this
/// game keeps a copy of the campaign (<paramref name="kept"/>, its image; empty: none) as new as the room's or newer,
/// the key is one of the copy's seats'. A room that fails either learns no signature of this game's.
/// </summary>
bool MCCoopAsksIn(const MCCoopSeatTable& table, std::span<const uint8_t> kept);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the ask for a seat in
/// <paramref name="table"/>'s room of the copy whose seat secret is <paramref name="secret"/>, as <paramref name="name"/>,
/// player <paramref name="player"/> there: its key in the table's campaign, signing the campaign, the room's nonce, its
/// host's key and the player, so the ask seats that player in that room alone.
/// </summary>
MCCoopSeatAsk MCCoopSignedAsk(const MCCoopSeatTable& table, std::string_view secret, std::string_view name,
                              uint32_t player);

/// <summary>
/// Port-only (Redux HD): whether <paramref name="ask"/>'s key signed campaign <paramref name="campaignId"/>, room nonce
/// <paramref name="nonce"/>, host key <paramref name="hostKey"/> and player <paramref name="player"/> (MCCoopSignedAsk's).
/// </summary>
bool MCCoopAskSigned(const MCCoopSeatAsk& ask, std::string_view campaignId, std::string_view nonce,
                     std::string_view hostKey, uint32_t player);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): a unit a co-op mission fields from a
/// seat, as its start file wrote it (every game writes the same): whose it is, which of the seat's units, and what the
/// mission calls it and its MechWarrior. A unit handed over in the mission (network/MCMechHandover.h) stays its seat's:
/// its part id and commander don't change.
/// </summary>
struct MCCoopFielded
{
    /// <summary>The seat whose unit it is.</summary>
    size_t Seat = 0;
    /// <summary>A 'Mech or a vehicle, and its place in the seat's force then (ForceMechList, ForceVehicleList).</summary>
    MCCoopUnitKind Kind = MCCoopUnitKind::Mech;
    int32_t Unit = -1;
    /// <summary>
    /// Its number in its seat and its MechWarrior's (0: a vehicle's crew), which its results name them by (the
    /// workspace's SPEC-coop.md, "Planning orders"; MCLogistics::GiveSeatNumbers).
    /// </summary>
    uint32_t Number = 0;
    uint32_t WarriorNumber = 0;
    /// <summary>Its numbers in the start file: its Part&lt;n&gt; (the scenario's Parts[n]) and its pilot's Warrior&lt;n&gt;.</summary>
    int32_t Part = 0;
    int32_t Warrior = 0;
    /// <summary>The mission's unit's part id (GetMoverFromPartId): its commander's group's place (MCScenario::LoadGroups).</summary>
    int32_t PartId = 0;
    /// <summary>Its commander: its seat's player's number in the session then.</summary>
    int32_t Commander = 0;
    /// <summary>
    /// The lance whose place it starts at, and whether that lance is past the mission's zones, beside one of them
    /// (MCCoopLancesBeside).
    /// </summary>
    size_t Lance = 0;
    bool Beside = false;
    /// <summary>
    /// What it was: the unit's name (MCLogPart's FileName) and its MechWarrior's callsign (a 'Mech's; empty for a
    /// vehicle's crew), which single player's results name pilots by.
    /// </summary>
    std::string Name;
    std::string Callsign;

    bool operator==(const MCCoopFielded&) const = default;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): one thing a co-op mission gave a seat beside
/// its own units' results.
/// </summary>
struct MCCoopDealt
{
    enum class MCKind : uint8_t
    {
        /// <summary>A salvaged 'Mech, to the seat of the unit that disabled it.</summary>
        SalvagedMech,
        /// <summary>A salvaged 'Mech no seat's unit disabled (an ally's, the script's), dealt in turn.</summary>
        SalvagedInTurn,
        /// <summary>A copy of a salvaged component, dealt in turn.</summary>
        Part,
        /// <summary>A 'Mech the mission hands over, with its MechWarrior unless a seat has them already, dealt in turn.</summary>
        HandedOver,
    };

    MCKind Kind = MCKind::Part;
    /// <summary>The seat given it.</summary>
    size_t Seat = 0;
    /// <summary>A 'Mech's name (its profile's), or a component's.</summary>
    std::string What;
    /// <summary>A component's master id.</summary>
    uint8_t MasterId = 0;
    /// <summary>A salvaged 'Mech's disabler's part id (0: none known: MCMover::NoDisabler).</summary>
    int32_t Disabler = 0;
    /// <summary>A handed-over 'Mech's MechWarrior's callsign, empty when it came without one.</summary>
    std::string Callsign;
    /// <summary>A 'Mech's own part id in the mission, the same on every game (0 for a component).</summary>
    int32_t Unit = 0;

    bool operator==(const MCCoopDealt&) const = default;
};

/// <summary>Port-only (Redux HD): what a co-op mission gave one player beside their own units' results.</summary>
struct MCCoopSpoilsOf
{
    /// <summary>The player's (their seat's) name.</summary>
    std::string Name;
    std::vector<MCCoopSpoil> Things;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the host's game's results of a co-op
/// mission, gathered at its end (MCCoopSession::GatherResults) and applied to the campaign on its way back
/// (MCCoopSession::ApplyResults).
/// </summary>
struct MCCoopAfterMission
{
    /// <summary>Its result (ScenarioResult), and whether it was won (4 or 5): a loss keeps nothing, as single player's.</summary>
    uint32_t Result = 0;
    bool Won = false;
    /// <summary>The campaign's mission played, and the deal's turn its deal began from.</summary>
    int32_t Mission = 0;
    uint32_t DealTurn = 0;
    /// <summary>The seats whose players finished it (in the session at its end), in seat order.</summary>
    std::vector<size_t> Finishers;
    /// <summary>Its earnings (MCScenario::CalcResourcePointsEarned: a win's objectives and the tonnage bonus), and each seat's share.</summary>
    int32_t Earned = 0;
    std::vector<int32_t> Shares;
    /// <summary>What each seat was given beside its own units' results, in the order given.</summary>
    std::vector<MCCoopDealt> Dealt;
    /// <summary>
    /// By seat: its results file (MCMissionLogisticsBridge::CoopSeatResultsWriter, empty when none was written), the
    /// packet of the first spare MechWarrior in it and how many there are, and the numbers of the vehicles the mission
    /// fielded from it (gone, as single player's are).
    /// </summary>
    std::vector<std::string> ResultsFiles;
    std::vector<int32_t> FirstSpare;
    std::vector<size_t> Spares;
    std::vector<std::vector<uint32_t>> GoneVehicles;
    /// <summary>
    /// By seat: what its file is written from, until the mission goes (<see cref="MCCoopSession::MissionGone"/>): one the
    /// disk didn't take is written again when the save is tried again.
    /// </summary>
    std::vector<MCMissionLogisticsBridge::MCCoopSeatResults> Results;
    /// <summary>
    /// Whether it was the campaign's last: a win finishes the campaign (MCCoopCampaign::Won), which stays at it, as no
    /// mission follows.
    /// </summary>
    bool Last = false;
    /// <summary>Whether the campaign has taken them (ApplyResults).</summary>
    bool Applied = false;
};

/// <summary>A unit of another player's seat's force; null for what it hasn't.</summary>
struct MCCoopSeatUnit
{
    std::shared_ptr<const MCLogMech> Mech;
    /// <summary>The MechWarrior flying it, where it's the one asked for.</summary>
    std::shared_ptr<const MCLogWarrior> Pilot;
    std::shared_ptr<const MCLogVehicle> Vehicle;
    /// <summary>Its records (MCLogistics::MCSavedUnit::Record), and whether they're the ones known: nothing is read then.</summary>
    std::vector<uint8_t> Record;
    bool Same = false;

    /// <summary>Whether the seat has it: the vehicle, or the 'Mech with its MechWarrior.</summary>
    bool Found() const { return Vehicle != nullptr || (Mech != nullptr && Pilot != nullptr); }
};

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the co-op campaign of a game's session.</summary>
class MCCoopSession
{
public:
    /// <summary>
    /// Port-only (the r16 review): what the host's chat says when the campaign's save wasn't kept on its disk (a full
    /// disk): a mission's results that made it are dropped; a planning's changes stay, and it's tried again.
    /// </summary>
    static constexpr std::string_view NotSavedText = "Couldn't save the co-op campaign.";

    MCCoopSession() = default;
    ~MCCoopSession();
    MCCoopSession(const MCCoopSession&) = delete;
    MCCoopSession& operator=(const MCCoopSession&) = delete;

    /// <summary>
    /// Port-only (Redux HD): what a guest's chat says in the host's next room when the campaign's save there is the one
    /// from before a mission they won together: the host's game kept none of its results (<see cref="Apply"/>).
    /// </summary>
    static constexpr std::string_view HostNotSavedText = "The host couldn't save the co-op campaign.";
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): what a guest's chat says when its disk
    /// didn't take its copy of the campaign (<see cref="KeepHosts"/>): once, until a copy is kept again. It plays on.
    /// </summary>
    static constexpr std::string_view CopyNotSavedText = "Your copy of the co-op campaign wasn't saved.";
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): what everyone's chat says of a player
    /// given resource points to field a 'Mech again: their name, then the points (<see cref="TellTopUps"/>).
    /// </summary>
    static constexpr std::string_view TopUpFormat = "{} has nothing left to field. High Command sends {} RP.";

    /// <summary>The session's co-op campaign (MultiPlayer()'s), once the host has one or a guest has been told of one.</summary>
    static MCOptionalRef<MCCoopSession> Current();

    /// <summary>Whether this game plays a co-op campaign now: a co-op room's (MCCoopIds::Played) whose campaign it holds.</summary>
    static bool Playing();

    /// <summary>
    /// The host's: who plays the campaign's mission as it's loaded, the players in the session now, for its word to load;
    /// none out of a co-op campaign, nor beside an earlier build, each game then going by its own session.
    /// </summary>
    static std::optional<MCCoopRoster> RosterNow();

    /// <summary>
    /// The commander of seat <paramref name="seat"/>'s player, as the session has them now: this game's own, or another's by
    /// its number; none for one who isn't in it.
    /// </summary>
    std::optional<int32_t> CommanderNow(size_t seat) const;

    /// <summary>
    /// Whether <paramref name="player"/>'s units are in the mission by its host's word to load, theirs gone since or not.
    /// </summary>
    static bool InRoster(uint32_t player);

    /// <summary>
    /// Whether <paramref name="roster"/>, a host's, is this campaign's: seats it has, each once, its host's among them and
    /// this game's own under its own commander.
    /// </summary>
    static bool HasRoster(const MCCoopRoster& roster);

    /// <summary>
    /// Port-only (the r16 review): whether this game, a guest in a co-op room, was told the room's campaign (its seat
    /// table) but doesn't hold the host's save of it (none came, or one was dropped: another campaign's, one that didn't
    /// read, a piece out of order), so it would plan and play with a company that isn't its seat's.
    /// </summary>
    static bool Unheld();

    // ---- The host's ----

    /// <summary>
    /// Hosts a new co-op campaign in this game's room: start file <paramref name="startFile"/> (NEW CAMPAIGN's,
    /// "start0") dealt to this game's seat (dealt again among the seats as players come, until the first planning), and
    /// the room's mission its first. Whether it could be. Port-only (Redux HD; SPEC-campaigns.md, "ALL"): its tech base
    /// ALL with <paramref name="allTech"/> (none: as Preferences has it, GCampaignAllTech).
    /// </summary>
    static bool HostNew(std::string_view startFile, std::optional<bool> allTech = std::nullopt);

    /// <summary>Hosts the copy this game keeps of co-op campaign <paramref name="id"/> in its room, at its mission. Whether it could be.</summary>
    static bool HostKept(std::string_view id);

    /// <summary>The host: chooses the campaign's mission in its room (its mission file's scenario), every player told the seats again.</summary>
    bool ChooseMission();
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): CAMPAIGNS' and LOAD GAME's co-op HOST GAME once its room is
    /// up (logistics/MCCoopHostWindow): this game put on the room's first team's first place, as the co-op room's start
    /// wants its players (MCRoomModel's: no one on the second team), a launcher's room for more made one for a campaign's
    /// seats (refused with more in; its size again if the campaign isn't hosted), then the copy it keeps of campaign
    /// <paramref name="kept"/> hosted (<see cref="HostKept"/>), or with none a new campaign from start file
    /// <paramref name="startFile"/> (<see cref="HostNew"/>, ALL with <paramref name="allTech"/>). The campaign is of the
    /// fan campaign's package <paramref name="package"/>, laid over the game's data from here until the room plays
    /// something else or is left (<see cref="LetGo"/>); none: 1998's, on the game's own data. Whether it could be
    /// (logged when not: the data as they were).
    /// </summary>
    static bool HostInRoom(std::string_view startFile, const std::optional<std::string>& kept,
                           std::optional<bool> allTech = std::nullopt,
                           const std::optional<std::string>& package = std::nullopt);

    // ---- Every game's ----

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Leaving"): in a room another game hosts, the campaign this game hosted
    /// in the room it left before is let go of: a host who joins its room again, or another's, is a guest there as any
    /// player is.
    /// </summary>
    static void ForgetRoomLeft();

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Leaving"): this game has left its room for the games: the campaign it
    /// held there, its own or its host's, is let go of, this game's seat out of the logistics. The next room it hosts or
    /// joins starts with none. (On its own way to the room's next session, a rematch's, it keeps the campaign.) And its
    /// room, the campaign called off there, plays a match instead (MCRoomModel::ChooseMission).
    /// </summary>
    static void LetGo();
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): each frame of the menus: a campaign let go of
    /// (<see cref="LetGo"/>) whose last write the disk refused is said in a dialog, once the screens have changed: its
    /// room's chat has gone.
    /// </summary>
    static void TendLastWrite();
    /// <summary>
    /// The room's tick (MCRoomModel::Tend): the host tells the newcomers the seats, and frees a gone player's seat.
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): it puts every player on the room's first team, as the co-op
    /// room's start wants them (MCRoomModel::CheckGoodToGo), and tells everyone the seats again when its Preferences'
    /// difficulty changed.
    /// </summary>
    static void TendRoom();

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining": the host's seat button): player <paramref name="player"/>
    /// seated in seat <paramref name="seat"/>: one not in a seat (by the key it asked with) in an absent player's seat or
    /// the campaign's next new one (MCCoopCampaign::SeatAt); one seated moved there, whoever had it taking theirs
    /// (MCCoopCampaign::MoveSeat). The campaign saved, kept and shared. Whether it was done (logged when not).
    /// <paramref name="replacing"/> is the key of the absent player the host agreed to replace
    /// (MCCoopRoomModel::ReplaceQuestion), who loses the seat's company for good: asked a while ago, so it's done only
    /// while the seat is still that player's and they're still away, and changes nothing otherwise.
    /// </summary>
    static bool SeatPlayer(uint32_t player, size_t seat, std::optional<std::string_view> replacing = std::nullopt);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "The room and the door"): the difficulty this game plays a co-op mission
    /// at, every game's: the host's, as its last seat table told it (the host's own, as it last sent it). None when this
    /// game has no co-op campaign's table.
    /// </summary>
    static std::optional<int32_t> PlayedDifficulty();

    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest: "for coop difficulty, can you make it adjustable"): whether this game may
    /// set the co-op campaign's difficulty from its room: it hosts the campaign, and may change the room
    /// (MCRoomModel::CanChangeTeams). Asked by the room's screens alone, which BEGIN PLANNING closes.
    /// </summary>
    static bool CanSetDifficulty();
    /// <summary>
    /// Port-only (the 0.8.6 trial's playtest): the host's DIFFICULTY set to <paramref name="difficulty"/> from its co-op
    /// room: Preferences' own setting, saved as Preferences' ACCEPT saves it, and the seats told to every game at once,
    /// as a change in Preferences is (<see cref="TendRoom"/>). Whether it changed: nothing when this game may not
    /// (<see cref="CanSetDifficulty"/>), for a difficulty past Preferences' three, or one it already has.
    /// </summary>
    static bool SetDifficulty(int32_t difficulty);
    /// <summary>
    /// The host's DIFFICULTY stepped <paramref name="steps"/> round Preferences' three (CLASSIC's MATCH OPTIONS row: a
    /// press on, the right button back), as <see cref="SetDifficulty"/>. Whether it changed.
    /// </summary>
    static bool StepDifficulty(int32_t steps);

    /// <summary>
    /// The host's START waits for this: every player of the room <paramref name="players"/> seated and sent the
    /// campaign's save. True when this game hosts no co-op campaign.
    /// </summary>
    static bool EveryoneSeated(std::span<const uint32_t> players);
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): whether every seated guest has taken the
    /// last save this host sent it: a mission starts only then (a save after a mission may still be on its way to a
    /// guest already planning). True on any game that hosts no co-op campaign.
    /// </summary>
    static bool SavesTaken();

    /// <summary>
    /// The planning begins (MCLogistics::LoadMatchMission, its match's file read): this game's seat's company put into
    /// GlobalLog() for it, the campaign's shop with it, from the seat's image. False (logged) when there's no seat to.
    /// </summary>
    static bool PutOwnSeatIn();

    /// <summary>The logistics goes (a mission's start): this game's seat's company taken back out of it, into the campaign.</summary>
    static void TakeOwnSeatOut();

    // ---- After the mission (the workspace's SPEC-coop.md, "After the mission") ----

    /// <summary>The host's mission ends (its end sent, MCMultiPlayer::SendEndScenario): the seats whose players finish it noted.</summary>
    static void MissionEnded();

    /// <summary>
    /// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "After the mission"): the host's mission ends
    /// (MCMultiPlayer::SendEndScenario, after <see cref="MissionEnded"/>; nothing of the battle runs after it): each
    /// fielded 'Mech's MechWarrior (its 'Mech woken) given the experience <paramref name="scenarioResult"/> brings once,
    /// as single player's results give its pilots theirs (ApplyMissionExperience: a won mission's skill-ups), and each
    /// seat's share of the earnings, the tonnage bonus set up first (MCScenario::SetupBonus): its results
    /// (<see cref="Awarded"/>), which it sends every guest. None outside a co-op host's mission.
    /// </summary>
    static std::optional<MCCoopResults> AwardExperience(uint32_t scenarioResult);

    /// <summary>
    /// A co-op campaign's mission's results screen (MCMissionEnd::Gather, every game's): each seat's fielded 'Mechs'
    /// MechWarriors with the experience <paramref name="scenarioResult"/> brings them, as single player's results give
    /// its pilots theirs (ApplyMissionExperience: a won mission's skill-ups), before the host gathers its results. This
    /// game's own seat's are its results' lines, as single player's (PilotResult), in their order; none outside co-op.
    /// Port-only (the 0.8.6 trial's review): with the host's results (<see cref="Awarded"/>), theirs: the host's given
    /// already, a guest's shown as the host gave them (its battle, which doesn't count a guest's hits, would give less).
    /// Port-only (the 0.8.6 trial's playtest: "in a coop i want to see how the other player(s) did"): every seat's lines,
    /// each under its seat's name, this game's own first (empty when it fielded none), the others' in their seats' order.
    /// </summary>
    static std::vector<MCMissionPilotGroup> GiveExperience(uint32_t scenarioResult);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): this game's seat's share of a co-op
    /// mission's earnings (MCScenario::CalcResourcePointsEarned split as the host's results pay it,
    /// MCCoopCampaign::SplitEarnings, among the seats whose players are there at its end), its results screen's RP
    /// earned: the host's share for it once it has the host's results (<see cref="Awarded"/>: a player gone between the
    /// host's end and a guest's counts on the host's). None outside co-op.
    /// </summary>
    static std::optional<int32_t> OwnEarnings();

    /// <summary>
    /// The host's way back from a co-op mission begins, the mission still there (MCMission::EndScenarioLeavingWayBack):
    /// a win's results gathered as single player's are (<see cref="AfterMission"/>), each seat's file written: its own
    /// units' 'Mechs and MechWarriors as they ended (a unit handed over mid-mission still its seat's), its share of the
    /// earnings, each salvaged 'Mech whose disabler is its unit; then dealt in turn among the finishers from the deal's
    /// turn, the salvaged parts, the salvaged 'Mechs no seat's unit disabled, and the 'Mechs and MechWarriors the mission
    /// hands over. A loss's nothing.
    /// </summary>
    static void GatherResults();

    /// <summary>
    /// Every game's way back from a co-op mission (MCMission::BackToLogistics, its logistics new): its session ready for
    /// the next room. The host's game applies its results (<see cref="GatherResults"/>) to the campaign: each seat read
    /// back from its image with its file, as single player's company after a won mission (MCCoopCompany::FromImage), the
    /// mission's vehicles gone, the spare MechWarriors handed over joining; the campaign at its next mission, the deal's
    /// turn a seat on, saved (its serial on), kept and sent. A loss leaves the campaign as it was, as single player's.
    /// </summary>
    static void ApplyResults();
    /// <summary>
    /// The host, before a won mission's results show (MCMission::KeepWin): its results gathered
    /// (<see cref="GatherResults"/>) applied and saved, as <see cref="ApplyResults"/> has them, with a logistics made to
    /// read the seats: whether they were, or there were none. Asked again after a disk that didn't take the save, it
    /// tries the same results again.
    /// </summary>
    static bool SaveWin();

    /// <summary>The mission is about to go: what it alone holds (<see cref="MCCoopAfterMission::Results"/>) let go of.</summary>
    static void MissionGone();
    /// <summary>Whether this game hosts the co-op mission won, its save the one every game takes.</summary>
    static bool HoldsWin();
    /// <summary>
    /// The host's saved win sent to every guest, as its results come up, so one that leaves them first has it in its copy.
    /// </summary>
    static void TellWin();
    /// <summary>A guest at a won mission's results: whether the host's save with the win is still to come.</summary>
    static bool AwaitsWin();
    /// <summary>
    /// Whether the co-op mission played was its campaign's last and is won: the ending follows its results on every game,
    /// not a room (MCRoomEnd::OffersRematch).
    /// </summary>
    static bool CampaignWon();

    /// <summary>
    /// The host's room hosted again after a co-op mission (network/MCRoomEnd.h's rematch, the session new), or port-only
    /// (a launcher's session, which can't be hosted again) opened again in the same session: its own seat taken again by
    /// its key, every other seat away until its player is seated again by theirs, and the room's mission the campaign's
    /// (the next after a win, the same after a loss).
    /// </summary>
    static void RoomReopened();

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): the host of this game's co-op room has gone and the
    /// room is this game's (MCRoomModel::TakeOverRoom): the campaign hosted here from the last whole save the host sent it
    /// in the room, byte for byte (never this game's own copy, which may have been played on apart and look the same), in a
    /// room of its own (<see cref="OpenAnew"/>): everyone asks for their seat again, the host gone among
    /// them should it come back. A new campaign stays one, dealt again as players come. This game's own line of it
    /// (<see cref="KeepHosts"/>) stays its copy until the planning begins or the campaign changes, backed up then. Whether
    /// it could be: this game holds such a save, with a seat kept for its key (logged when not; nothing is hosted, or read:
    /// a save's shop comes into the logistics with it).
    /// </summary>
    static bool TakeOverRoom();
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Leaving"): the room taken over and shown to everyone again
    /// (MCRoomModel::WatchRoom): this game on its first team as every player is, and its mission the campaign's (the host
    /// may have gone with another just chosen).
    /// </summary>
    static void RoomTakenOver();
    /// <summary>
    /// Port fix (Redux HD): the room's host has loaded a match's map: the co-op campaign a guest was told of goes, with
    /// its data, as the host's went (MCRoomModel::ChooseMission). A room left by its host then is a match's to take over.
    /// </summary>
    static void RoomPlaysMatch();

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Leaving"): whether this game's room is a co-op campaign's by its host's
    /// word (a seat table), which can come before the room's mission has loaded here.
    /// </summary>
    static bool RoomTold();
    /// <summary>Port-only (the workspace's SPEC-coop.md, "Leaving"): whether the room's seat table, as last told, seats this game's player.</summary>
    static bool SeatTold();

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "After the mission"), the host: guest <paramref name="player"/>'s room
    /// opened again in the same session after the room's (it was still on its results): told the seats again as a
    /// newcomer is (<see cref="TendRoom"/>), what it was told meanwhile lost in its mission.
    /// </summary>
    static void TellSeatsAgain(uint32_t player);

    // ---- The messages (MCMultiPlayerHandlers), each checked as it was read ----

    /// <summary>The host takes guest <paramref name="from"/>'s ask for its seat (MCMPMessageType::CoopSeat).</summary>
    static void TakeSeatAsk(uint32_t from, const MCCoopSeatAsk& ask);
    /// <summary>A guest takes the host's seat table (CoopSeats).</summary>
    static void TakeSeatTable(const MCCoopSeatTable& table);
    /// <summary>
    /// A piece of a save from <paramref name="from"/> (CoopSave): the host's to a guest. False when the save can't be
    /// taken (logged): the host's room waits for this game's word that it has it, so the caller leaves.
    /// </summary>
    static bool TakeSavePiece(uint32_t from, MCCoopImagePiece piece);
    /// <summary>
    /// The host takes guest <paramref name="from"/>'s logistics operation (CoopOrder): done and answered at once; what it
    /// changed goes to the disk later (<see cref="SaveIfDue"/>).
    /// </summary>
    static void TakeOrder(uint32_t from, const MCCoopOrder& order);
    /// <summary>A guest takes a piece of a seat's state from the host (CoopSeatState).</summary>
    static void TakeSeatStatePiece(MCCoopImagePiece piece);
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a guest takes a piece of what changed in a
    /// seat's state (CoopSeatChange).
    /// </summary>
    static void TakeSeatChangePiece(MCCoopImagePiece piece);
    /// <summary>
    /// Port-only (the 0.8.6 trial's review): a guest takes the host's results of its mission (CoopResults) for its results
    /// screen (<see cref="Awarded"/>); refused (logged) outside a co-op guest's mission, or for other seats than its.
    /// </summary>
    static void TakeResultsSent(const MCCoopResults& results);
    /// <summary>Port-only (Redux HD): a guest takes what its host's won mission gave each seat (CoopSpoils).</summary>
    static void TakeSpoils(std::vector<MCCoopSpoil> spoils);
    /// <summary>
    /// Port-only (Redux HD): what the mission gave each player who got anything beside their own units' results, as every
    /// game's results list it: this game's own first, the others' in their seats' order; none till a guest's host has
    /// said.
    /// </summary>
    static std::optional<std::vector<MCCoopSpoilsOf>> Spoils();

    /// <summary>A seat's state read (<see cref="ReadSeatState"/>): its company, and its save with what that leaves out.</summary>
    struct MCSeatRead
    {
        MCCoopCompany Company;
        MCCoopSeatState State;
    };

    /// <summary>
    /// A seat's state whole, as the host sends it (MCCoopStateImage), read as a guest takes it: its save read into a
    /// company (the seat's next number <paramref name="next"/>) and given what the save leaves out (MCCoopUnsaved). Why
    /// not: cut short, or its save refused.
    /// </summary>
    static std::expected<MCSeatRead, std::string> ReadSeatState(std::span<const uint8_t> state, uint32_t next);
    /// <summary>
    /// Port-only (Redux HD): whether this game's own seat holds <paramref name="state"/> (a CoopSeatState's,
    /// <paramref name="head"/> its) already, given what its save leaves out: a guest's order is done here as it's sent, so
    /// the host's answer to its last mostly says what this seat is, and nothing is read again. Not while anything of this
    /// game's is still on its way (MCPlanningActions::AnswersAll), nor with one byte of its save another.
    /// </summary>
    bool TakeStateAsHeld(const MCCoopImageHead& head, std::span<const uint8_t> state);
    /// <summary>
    /// Port-only (Redux HD): whether the host's answer to an order of this game's (<paramref name="head"/>, with
    /// <paramref name="state"/>) is taken with the seat left as shown: done, as every one held with it, and a later order
    /// still out, whose own answer says whether the seat is the host's (<see cref="TakeStateAsHeld"/>). So quick clicks
    /// read the seat once at most, not once each.
    /// </summary>
    bool TakeStateBetween(const MCCoopImageHead& head, std::span<const uint8_t> state);
    /// <summary>
    /// Port-only (the user's, 9 Dec): a guest's seat states held while its screen was busy (MCPlanningActions::Holding)
    /// taken now, in the order they came; with <paramref name="launch"/>, whatever the screen holds: the mission starts.
    /// </summary>
    void TakeHeldSeatStates(bool launch = false);
    /// <summary>
    /// Port-only (Redux HD): a guest: whether it holds each seat as its host told it last: none asked for whole and still to
    /// come (<see cref="TakeSeatChange"/>). The mission can't start from it otherwise.
    /// </summary>
    bool HoldsEverySeat() const;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): how long a change of the planning's waits at
    /// most before it's written to this game's copy of the campaign (<see cref="SaveIfDue"/>), in ms.
    /// </summary>
    static constexpr uint64_t WriteGap = 60'000;
    /// <summary><see cref="WriteGap"/>, or a test's shorter.</summary>
    uint64_t WriteAfter = WriteGap;
    /// <summary>The campaign held changed, its copy on the disk not yet (<see cref="SaveIfDue"/>).</summary>
    void NoteUnwritten();
    /// <summary>Whether the oldest change not yet on the disk has waited <see cref="WriteAfter"/>.</summary>
    bool SaveDue() const;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host's and a guest's, each frame of the
    /// planning (MCPlanningActions::Tend) and of the room: the campaign as this game holds it in memory written to its copy,
    /// off the game's thread, once its oldest change not yet there has waited <see cref="WriteAfter"/>; with
    /// <paramref name="now"/>, any change at once (the planning over: <see cref="TakeOwnSeatOut"/>). One the disk refused is
    /// said, once until one is written, and tried again as a change is; it undoes nothing. A guest's waits while a seat it
    /// asked for whole is still to come: the others' newer shop beside that seat's older company is no save of the host's.
    /// </summary>
    void SaveIfDue(bool now);
    /// <summary>
    /// The host, each frame of its planning (MCPlanningActions::Tend): the seats topped up after the last mission
    /// (<see cref="MCCoopTopUp"/>) said in everyone's chat, once.
    /// </summary>
    void TellTopUps();

    // ---- TRADE (the workspace's SPEC-coop.md, "Trades and ComStar"): MCCoopSessionTrades.cpp ----

    /// <summary>
    /// What a player reads when their trade wasn't made (<see cref="MCCoopTradeAct::Refused"/>), and the lines everyone's
    /// chat has of the others: an offer out, a gift, a swap, an offer declined, taken back, and one gone.
    /// </summary>
    static constexpr std::string_view TradeRefusedText = "The trade wasn't made: something in it has changed.";
    static constexpr std::string_view TradeOfferedFormat = "{} offers {} a trade.";
    static constexpr std::string_view TradeGivenFormat = "{} gives {}: {}.";
    static constexpr std::string_view TradeSwappedFormat = "{} and {} trade: {} for {}.";
    static constexpr std::string_view TradeDeclinedFormat = "{} declines {}'s trade.";
    static constexpr std::string_view TradeTakenBackFormat = "{} takes back the trade offered to {}.";
    static constexpr std::string_view TradeOffFormat = "{}'s trade with {} is off.";
    /// <summary>What ComStar charged this game's seat for the last mission: from its points, and onto its debt.</summary>
    static constexpr std::string_view TakenFormat = "ComStar takes {} RP for the last mission.";
    static constexpr std::string_view DebtGrownFormat = "Your debt to ComStar grows by {} RP.";

    /// <summary>Whether this planning has TRADE: this game's seat is in it, and every game in the room has trades.</summary>
    bool TradesHere() const;

    /// <summary>The seats whose players are in the session now (this game's own always), in seat order.</summary>
    std::vector<size_t> SeatsHere() const;

    /// <summary>
    /// Another player's seat's company for TRADE to show, as the host last told it: a guest reads one it hasn't yet, but
    /// for under its player's hand. None for this game's own seat, or no such seat.
    /// </summary>
    MCOptionalRef<const MCCoopCompany> SeatToShow(size_t seat);
    /// <summary>What the seats are at here, another number as any of them is told anew: by a state of it, one held under
    /// the player's hand (MCPlanningActions::HandBusy) too, or by the host's whole save.</summary>
    uint64_t SeatsToldAt() const;
    /// <summary>Player <paramref name="from"/>'s seat, when it's another player's than this game's.</summary>
    std::optional<size_t> OtherSeatOf(uint32_t from) const;

    /// <summary>A trade out as an offer, and the players it's between (the host's: gone as either leaves their seat).</summary>
    struct MCOffer
    {
        MCCoopTrade Trade;
        uint32_t Maker = 0;
        uint32_t Other = 0;
    };

    /// <summary>The offers out in this planning, by their makers' seats.</summary>
    const std::map<size_t, MCOffer>& Offers() const { return _Trades.Offers; }

    /// <summary>
    /// This game's player's word on a trade: one made (its number and maker filled in here), one accepted, declined or
    /// taken back. The host's own does it at once; a guest's goes to the host. The trade's number; none when it can't be said now:
    /// TRADE isn't here, or the last word's answer hasn't come.
    /// </summary>
    std::optional<uint32_t> SayOfTrade(MCCoopTradeAct act, MCCoopTrade trade);
    /// <summary>Whether this game's last word on a trade is still to be answered.</summary>
    bool TradeUnanswered() const { return _Trades.Said.has_value(); }
    /// <summary>What was last said of this game's own trade <paramref name="number"/> of this planning; none when nothing yet.</summary>
    std::optional<MCCoopTradeAct> WordOnOwnTrade(uint32_t number) const;

    /// <summary>
    /// How many times what TRADE shows of the others has changed: an offer made or gone, a state of a seat taken (a screen
    /// showing them reads them again as it moves).
    /// </summary>
    uint64_t TradesChanged() const { return _Trades.Changes; }

    /// <summary>A trade's message: a guest's word, or the host's (MCMPMessageType::CoopTradeAsk, CoopTradeTold).</summary>
    static void TakeTrade(uint32_t from, MCCoopTradeAct act, const MCCoopTrade& trade);

    /// <summary>
    /// The planning's trades each frame (MCPlanningActions::Tend), a guest's too: what ComStar charged for the last mission
    /// is said, once; and the host, once its screens hold nothing, does what waited for that, and offers that no longer
    /// stand go.
    /// </summary>
    void TendTrades();
    /// <summary>A guest: whether a state of seat <paramref name="seat"/> waits behind its busy screen (<see cref="TakeHeldSeatStates"/>).</summary>
    bool HoldsStateOf(size_t seat) const;

    // ---- The orders (MCCoopOrders) ----

    /// <summary>The host's own seat changed here (an operation of its own): its state to every guest.</summary>
    void OwnSeatChanged();

    /// <summary>A guest's operation sent to the host, numbered (<see cref="OrdersSent"/>).</summary>
    void SendOrder(MCCoopOrder order);

    /// <summary>
    /// The host changed seat <paramref name="seat"/> itself (its own order): the campaign's newest state from now on
    /// (<see cref="HoldChange"/>), the seat's sent to every guest at once, the seat kept as it is.
    /// </summary>
    void SeatChanged(size_t seat);

    // ---- The drop (MCLogistics' deploy messages) ----

    /// <summary>
    /// The planning of a mission whose weight is <paramref name="tons"/> (its MaxTonnage) begins (MCLogistics::
    /// GetCurrentMission): the drop's limit (MaxDeployTonnage) is its own, raised where it can't give each player present
    /// one unit (<see cref="Reweigh"/>).
    /// </summary>
    static void Weigh(int32_t tons);

    /// <summary>
    /// The drop's limit worked out again from the seats as this game holds them (MCCoopDropWeight of each present seat's
    /// MCCoopLightestDrop), once a seat changed or a player came or left: the same on every game once each holds the
    /// host's seats. A drop over a lowered limit is picked again (MCDeploy::TeamChanged). Nothing outside a planning.
    /// </summary>
    void Reweigh();

    /// <summary>The weight of the mission being planned (<see cref="Weigh"/>); 0 outside a planning.</summary>
    int32_t MissionTons = 0;

    /// <summary>
    /// Player <paramref name="from"/>'s game put unit <paramref name="unit"/> of its seat's force (a 'Mech's place in
    /// its ForceMechList when <paramref name="mech"/>, else a vehicle's in its ForceVehicleList) in drop place
    /// <paramref name="place"/> of lance <paramref name="lance"/> (MCMPMessageType::DeployForce): recorded as that
    /// seat's drop.
    /// </summary>
    static void TakeDropPlaced(uint32_t from, size_t lance, size_t place, bool mech, uint32_t number);

    /// <summary>
    /// The 'Mech (<paramref name="mech"/>) or vehicle numbered <paramref name="number"/> (MCLogPart::SeatNumber) of another
    /// player <paramref name="from"/>'s seat's force, as the host last told it, the 'Mech's MechWarrior where its name
    /// index's low byte is <paramref name="pilotNameIndex"/>, as their message says. A guest reads it alone from the
    /// seat's image (MCLogistics::ReadSavedUnit), unless its records are <paramref name="known"/>: never the company, nor the
    /// shop, whatever the player's hand is on. None outside a co-op campaign.
    /// </summary>
    static MCCoopSeatUnit SeatUnit(uint32_t from, bool mech, uint32_t number, uint8_t pilotNameIndex,
                                   std::span<const uint8_t> known = {});
    /// <summary>Player <paramref name="from"/>'s drop place <paramref name="slot"/> (lance * 4 + place) emptied (RemoveForce).</summary>
    static void TakeDropEmptied(uint32_t from, int32_t slot);

    /// <summary>
    /// The drop of seat <paramref name="seat"/> as this game holds it: its own seat's, GlobalLog()'s while it's in for
    /// the planning; another's, as its player's game told it (<see cref="TakeDropPlaced"/>), each unit at its row in
    /// the seat's force now. Empty when there's none.
    /// </summary>
    MCCoopDrop DropOf(size_t seat) const;

    /// <summary>The unit the mission fields from a seat as part id <paramref name="partId"/> (<see cref="Fielded"/>); none for another.</summary>
    MCOptionalRef<const MCCoopFielded> FieldedPart(int32_t partId) const;

    // ---- What it holds ----

    /// <summary>This game's seat in the campaign (its player's, while there); none before it's seated.</summary>
    std::optional<size_t> OwnSeat() const;

    /// <summary>A guest's: the host's seat table as last told (its campaign and serial, each seat's player); the host's: as last sent.</summary>
    const MCCoopSeatTable& Table() const { return _Table; }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): the seat table as the room shows it: the host's as it stands
    /// now, a guest's as last told.
    /// </summary>
    MCCoopSeatTable TableShown();

    /// <summary>Port-only (the workspace's SPEC-coop.md, "Joining"): the host's: whether player <paramref name="player"/> asked for a seat (its key known).</summary>
    bool Asked(uint32_t player) const { return _Guests.contains(player); }

    /// <summary>
    /// Port fix (Redux HD): the host's: whether player <paramref name="player"/>, who asked for a seat, may be given seat
    /// <paramref name="seat"/>: not while its key's is another (MCCoopCampaign::HasOtherSeat): a player's old connection,
    /// once they're back in their seat, or a game with another's key.
    /// </summary>
    bool CanSeat(uint32_t player, size_t seat) const;

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the host's: whether guest
    /// <paramref name="player"/> said its disk didn't take the last save it has taken (MCCoopCopyKept::NotKept): it plays
    /// on, but its copy of the campaign isn't that save.
    /// </summary>
    bool CopyNotKept(uint32_t player) const
    {
        const auto guest = _Guests.find(player);
        return guest != _Guests.end() && guest->second.NotKept;
    }

    /// <summary>
    /// The campaign's save as this game holds it now (MCCoopCampaign::Image, its own seat taken out of GlobalLog() while
    /// it's made; a seat's state not read yet read first: <see cref="ReadSeats"/>): the same on every game of the session.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> MakeSave();
    /// <summary>Port-only (Redux HD): <see cref="MakeSave"/>'s companies packed (MCCoopCampaign::Pack), its own seat's too.</summary>
    std::expected<MCCoopPacked, std::string> PackSeats();
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a guest's: the host's save at the serial it
    /// follows, made of the seats' images as the host sent them (nothing of this game's own still unanswered in it), those
    /// its busy screen holds back (<see cref="HoldsStateOf"/>) too.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> HeldSave();
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a guest's: each other seat's company read from
    /// the last state its host sent, if that waits unread (<see cref="TakeStateUnread"/>): before the mission's start file
    /// is written from them (MCLogistics::CoopSeatsForceText).
    /// </summary>
    void ReadSeats();

    /// <summary>Whether this game hosts the campaign (else it's a guest's copy).</summary>
    bool Hosting = false;
    /// <summary>The campaign (a guest's: its copy of the host's; none dealt or taken yet: no Id).</summary>
    MCCoopCampaign Campaign;
    /// <summary>
    /// Each seat's image (MCCoopCompany::Image), as last made or taken: what a seat is loaded from. The host's: what its
    /// planning's orders changed since they were packed, packed now (<see cref="EvenShops"/>).
    /// </summary>
    const std::vector<std::vector<uint8_t>>& SeatImages();
    /// <summary>The seats' images as a save holds them (<see cref="SeatImages"/>): what they leave out is nothing known.</summary>
    void HoldImages(MCCoopImages images);
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host: the campaign as a planning's change of
    /// seat <paramref name="seat"/> left it is its save from now on, in memory, nothing of it packed: that waits until the
    /// save is written (<see cref="SaveIfDue"/>) or asked for (<see cref="Save"/>). An order changes its own seat and the
    /// shop alone. False when no save could be made of it (logged): the seat and the shop are read back as they were.
    /// </summary>
    bool HoldChange(size_t seat);
    /// <summary>
    /// <see cref="HoldChange"/> of every one of <paramref name="seats"/> together, in one save's serial (a trade's two): all
    /// of them, or none, each then as it was.
    /// </summary>
    bool HoldChanges(std::span<const size_t> seats);
    /// <summary>The seat put into GlobalLog() for the planning, while it is (<see cref="PutOwnSeatIn"/>).</summary>
    std::optional<size_t> OwnSeatIn;
    /// <summary>
    /// A guest's: the orders it has sent and those the host has answered (its seat states naming them, those it could
    /// read), and the last answer.
    /// </summary>
    uint16_t OrdersSent = 0;
    uint16_t OrdersAnswered = 0;
    MCCoopAnswer LastAnswer = MCCoopAnswer::None;
    /// <summary>The host's count of seat states sent; a guest's, the last it took.</summary>
    uint32_t Revision = 0;
    /// <summary>
    /// The other seats' drops, by seat, as their players' games told them (<see cref="TakeDropPlaced"/>): each place's
    /// unit of that seat's force. Begun again with each planning.
    /// </summary>
    std::map<size_t, MCCoopDrop> Drops;
    /// <summary>
    /// The units the last co-op mission's start file fielded from the seats, in its parts' order (the same on every
    /// game; MCLogistics::CoopForceText): which seat's each mission unit and MechWarrior is, for its results.
    /// </summary>
    std::vector<MCCoopFielded> Fielded;
    /// <summary>The host's: the last co-op mission's results (<see cref="GatherResults"/>), kept once applied.</summary>
    std::optional<MCCoopAfterMission> AfterMission;
    /// <summary>
    /// Port-only (the 0.8.6 trial's review): the last co-op mission's MechWarriors' gains and seats' shares as its host
    /// awarded them at its end (<see cref="AwardExperience"/>): the host's own, a guest's as the host sent them
    /// (<see cref="TakeResultsSent"/>), which every game's results show. None from a host that sends none; gone with the
    /// results (<see cref="ApplyResults"/>).
    /// </summary>
    std::optional<MCCoopResults> Awarded;
    /// <summary>
    /// Port-only (Redux HD): what the last co-op mission gave the seats (<see cref="Spoils"/>): the host's as it gathered
    /// it (<see cref="GatherResults"/>), a guest's as its host told it; gone with <see cref="Awarded"/>.
    /// </summary>
    std::optional<std::vector<MCCoopSpoil>> Given;

private:
    /// <summary>The host's: what it knows of a guest seated or asking.</summary>
    struct MCGuest
    {
        /// <summary>The key it asked with, which signed its ask (MCCoopAskSigned).</summary>
        std::string Key;
        std::string Name;
        /// <summary>Port-only (Redux HD): when another name of a player in its seat is taken next (TakeSeatAsk).</summary>
        std::chrono::steady_clock::time_point NameFrom;
        /// <summary>
        /// The serial of the campaign's save last sent it; none: none. Port-only (the workspace's SPEC-coop.md, "Seats
        /// and the save"): never the serial of a copy it keeps, which the room doesn't play: two copies of one serial
        /// may differ (a campaign played on apart).
        /// </summary>
        std::optional<uint32_t> Serial;
        /// <summary>
        /// The serial of the last save it said it took (MCCoopOp::SaveTaken); none: none. Taken, which is what the
        /// planning and a mission wait for, isn't kept: see <see cref="NotKept"/>.
        /// </summary>
        std::optional<uint32_t> Taken;
        /// <summary>Whether it said that save isn't its copy of the campaign, its disk not having taken it.</summary>
        bool NotKept = false;
    };

    /// <summary>While it lives, this game's seat is out of GlobalLog() (if it was in), back in after.</summary>
    class MCOwnSeatOut
    {
    public:
        explicit MCOwnSeatOut(MCCoopSession& session);
        ~MCOwnSeatOut();
        MCOwnSeatOut(const MCOwnSeatOut&) = delete;
        MCOwnSeatOut& operator=(const MCOwnSeatOut&) = delete;

    private:
        MCCoopSession& _Session;
        /// <summary>The logistics the seat was taken out of; none when it wasn't in.</summary>
        std::shared_ptr<MCLogistics> _Logistics;
    };

    /// <summary>What a planning knows of its trades (the workspace's SPEC-coop.md, "Trades and ComStar").</summary>
    struct MCTradesOut
    {
        std::map<size_t, MCOffer> Offers;
        /// <summary>How many trades this game's player has made: the last one's number.</summary>
        uint32_t Made = 0;
        /// <summary>This game's last word on a trade, not yet answered.</summary>
        std::optional<std::pair<MCCoopTradeAct, MCCoopTrade>> Said;
        /// <summary>What was last said of each trade this game's player made in this planning, by its number.</summary>
        std::map<uint32_t, MCCoopTradeAct> OwnWords;
        /// <summary><see cref="TradesChanged"/>.</summary>
        uint64_t Changes = 0;
        /// <summary>The host's: words on its own seat's trades that wait for its screen to hold nothing, oldest first.</summary>
        std::deque<std::pair<MCCoopTradeAct, MCCoopTrade>> Waiting;
    };

    /// <summary>What <paramref name="seat"/> holds, as the planning has it: this game's own in GlobalLog(), or its company.</summary>
    MCCoopHoldings HoldingsOf(size_t seat) const;
    /// <summary>The host's: a player's word on a trade done, or put to wait, and answered.</summary>
    void DoTradeWord(MCCoopTradeAct act, const MCCoopTrade& trade);
    /// <summary>The host's: the word <paramref name="act"/> on a trade refused, told to the player whose word it is alone.</summary>
    void RefuseTradeWord(MCCoopTradeAct act, const MCCoopTrade& trade);
    /// <summary>The host's: a trade made: done at once when it asks for nothing, else out as an offer.</summary>
    void MakeTrade(const MCCoopTrade& trade);
    /// <summary>The host's: a trade done between its two seats, saved and sent; false, nothing done, when it can't be.</summary>
    bool DoTrade(const MCCoopTrade& trade);
    /// <summary>The host's: whether an offer's players still sit where they did, and hold all it names.</summary>
    bool StillStands(const MCOffer& offer) const;
    /// <summary>
    /// The host's: the offers <paramref name="seat"/> hasn't a thing of to hand over any more, as an order has just left it,
    /// off: each order's, whatever the host's own hand holds, or a 'Mech put in the force, stripped and taken out again
    /// went for the one that was offered.
    /// </summary>
    void DropOffersOf(size_t seat);
    /// <summary>The host's: offer <paramref name="trade"/> off, and told so.</summary>
    void EndOffer(const MCCoopTrade& trade);
    /// <summary>The host's: its word on a trade, told to every game, this one's too, with <paramref name="line"/> in their chat.</summary>
    void TellOfTrade(MCCoopTradeAct act, const MCCoopTrade& trade, std::string_view line = {});
    /// <summary>The host's word on a trade taken on this game.</summary>
    void HearOfTrade(MCCoopTradeAct act, const MCCoopTrade& trade);
    /// <summary>The name of <paramref name="seat"/>'s player, as a chat line has it.</summary>
    std::string TraderName(size_t seat) const;
    /// <summary>
    /// What ComStar charged this game's seat for the last mission, said to its player once a session (<see cref="TendTrades"/>):
    /// at a planning's start, in one the host's save reaches late, or the day the campaign is taken up again.
    /// </summary>
    void TellComStar();

    /// <summary>The session's (MultiPlayer()'s), made for a host or a guest when there is none.</summary>
    static MCOptionalRef<MCCoopSession> Make(bool hosting);

    /// <summary>The host's: its table's nonce, key and signature for the campaign, signed again when either changes.</summary>
    const MCCoopSeatTable& Signed();
    /// <summary>
    /// The host: the campaign saved again (its serial a step on when the save changed), kept, and each seat's image
    /// taken from it. Whether it was made and kept (logged when not; its serial as it was, the save before it held,
    /// and a disk that didn't take it to be said in the chat: <see cref="TellNotSaved"/>).
    /// </summary>
    bool Commit();
    /// <summary>The host's: the campaign's next save as made, before it's kept and held (<see cref="HoldSave"/>).</summary>
    struct MCMadeSave
    {
        uint32_t Serial = 0;
        std::vector<uint8_t> Save;
        /// <summary>Each seat's image in it and each opening's, and what the seats' leave out (<see cref="SeatImages"/>, <see cref="_SeatUnsaved"/>).</summary>
        MCCoopImages Images;
        std::vector<MCCoopUnsaved> Unsaved;
    };

    /// <summary>
    /// The host: the campaign as it stands made into a save, its serial a step on when it changed; the campaign as it was.
    /// None when it wasn't made (logged).
    /// </summary>
    std::optional<MCMadeSave> MakeNextSave();
    /// <summary>The host: <paramref name="made"/> is the campaign's save from now on.</summary>
    void HoldSave(MCMadeSave made);
    /// <summary>
    /// The host's: the campaign's save as it holds it, packed now if a planning's order changed it since
    /// (<see cref="HoldChange"/>); empty when there's none, or it couldn't be made (logged).
    /// </summary>
    std::span<const uint8_t> Save();
    /// <summary>
    /// <paramref name="shop"/> is the newest (<see cref="_Newer"/>), each opening's with it (MCCoopShopFor): made now, of the
    /// openings its images are of. (One given a player is gone from the campaign before its next save is made.)
    /// </summary>
    void HoldShop(std::vector<uint8_t> shop);
    /// <summary><paramref name="shop"/> as each opening's image holds it (MCCoopShopFor).</summary>
    std::vector<std::vector<uint8_t>> OpeningShops(std::span<const uint8_t> shop) const;
    /// <summary>
    /// The host's: seat <paramref name="seat"/>'s save's parts (MCCoopCompany::Parts) as the campaign's newest holds them,
    /// the shop too; or why its image doesn't read.
    /// </summary>
    std::expected<std::reference_wrapper<const MCCoopParts>, std::string> HeldParts(size_t seat);
    /// <summary>
    /// The campaign not kept on the disk, or no save made of it: said once until one is kept, on the room's or the
    /// planning's next frame (at the results there is no chat), and tried again as a change is.
    /// </summary>
    void NoteNotKept();
    /// <summary>Whether the disk has all this game holds of the campaign: nothing unwritten, nothing on its way.</summary>
    bool Written() const;
    /// <summary>The host's: its save on its way to its copy (<see cref="SaveIfDue"/>).</summary>
    void KeepOwn();
    /// <summary>A guest's: the host's save as this game holds it (<see cref="HeldSave"/>) on its way to its copy.</summary>
    void KeepHeld();
    /// <summary>A guest's order done on its seat, or refused, and answered to every guest: its seat as it now stands.</summary>
    void DoOrder(uint32_t from, const MCCoopOrder& order);
    /// <summary>The host's: guest <paramref name="from"/> asks for seat <paramref name="seat"/>'s state whole (MCCoopOp::StateWanted): sent to every guest.</summary>
    void SendWhole(uint32_t from, int32_t seat);
    /// <summary>The host's: whether the copy kept may be this game's own line, to back up before another takes its place.</summary>
    bool OwnLineKept() const;
    /// <summary>
    /// The host: <paramref name="save"/>, its campaign's, kept as this game's copy of it: over this game's own line,
    /// backed up first, in a room taken over (<see cref="TakeOverRoom"/>). Whether the disk took it (said in the chat when
    /// not: <see cref="TellNotSaved"/>).
    /// </summary>
    bool KeepSave(std::span<const uint8_t> save);
    /// <summary>
    /// The host: its room a new one: a nonce of its own, nobody asked or told yet, no drops, and every seat kept for its
    /// key, away, but this game's own, taken by its key. Whether this game has a seat.
    /// </summary>
    bool OpenAnew();
    /// <summary>
    /// The host's: guest <paramref name="from"/> has taken the save of serial <paramref name="serial"/>
    /// (MCCoopOp::SaveTaken), and what became of its copy of the campaign, <paramref name="copy"/> (its Value:
    /// MCCoopCopyKept; any but 0 isn't kept).
    /// </summary>
    void TakeSaveTaken(uint32_t from, std::string_view serial, int16_t copy);
    /// <summary>
    /// A save this game's disk didn't take, not yet said, said in the chat: the host's (Commit: <see
    /// cref="NotSavedText"/>), a guest's copy (KeepHosts: <see cref="CopyNotSavedText"/>).
    /// </summary>
    void TellNotSaved();
    /// <summary>
    /// The room plays <paramref name="made"/>, its mission's packet written, its campaign saved and its mission chosen.
    /// Whether it could be: a room where it couldn't goes on with the campaign it had, or none.
    /// </summary>
    static bool HostMade(const std::shared_ptr<MCCoopSession>& made);
    /// <summary>
    /// The scenario of the campaign's mission, which its room plays (<see cref="ChooseMission"/>); none for a mission its
    /// campaign hasn't (logged).
    /// </summary>
    std::optional<std::string> PlayedScenario() const;
    /// <summary>The host: player <paramref name="player"/>, gone from the room, is out of their seat, kept for its key, and its drop.</summary>
    void LeaveSeat(uint32_t player);
    /// <summary>A player in a seat: which one (never by its key: an earlier build could save two under one), and who sits in it.</summary>
    struct MCSeated
    {
        size_t Seat = 0;
        uint32_t Player = 0;
    };

    std::vector<MCSeated> SeatedNow() const;
    /// <summary>
    /// The host: a seating its disk didn't take undone, or a CHANGE that failed (<see cref="HostInRoom"/>): the campaign as
    /// last saved, which every guest holds, read again, with <paramref name="seated"/> in their seats as before it, and the
    /// player told of a save not kept (<see cref="TellNotSaved"/>).
    /// </summary>
    void UndoSeating(const std::vector<MCSeated>& seated);
    /// <summary>The host: the seat table to everyone, the save to every guest seated that holds another, the room's start checked.</summary>
    void Share();
    /// <summary>The host: a new campaign dealt again among its seats, its id and serial kept. Whether it read.</summary>
    bool Deal();
    /// <summary>The host: the seat table to everyone.</summary>
    void SendTable();
    /// <summary>Port-only (the workspace's SPEC-coop.md, "Joining"): the host: the seat table as it stands.</summary>
    MCCoopSeatTable TableNow();
    /// <summary>The host: the save to guest <paramref name="player"/>, which then holds it.</summary>
    void SendSave(uint32_t player);
    /// <summary>How a seat's state goes out: what changed in it, to the games that take that (MCMatchFeature::CoopChanges), or whole.</summary>
    enum class MCSentAs : uint8_t
    {
        Change,
        Whole,
    };

    /// <summary>
    /// The host: seat <paramref name="seat"/>'s state to everyone, answering order <paramref name="order"/> (0: none). With
    /// <paramref name="more"/>, another seat's of the same change follows, and this one goes as of the save before: a
    /// guest's copy written between the two, with half a trade in it, is no newer than a whole one.
    /// </summary>
    void SendSeatState(size_t seat, uint16_t order, MCCoopAnswer answer, MCSentAs as = MCSentAs::Change,
                       bool more = false);
    /// <summary>The tons of seat <paramref name="seat"/>'s lightest unit that could drop (MCCoopLightestDrop), as its host told them for one not read.</summary>
    std::optional<float> LightestOf(size_t seat) const;
    /// <summary>
    /// The number seat <paramref name="seat"/> gives next as this game holds it (the workspace's SPEC-coop.md, "Planning
    /// orders"), and it raised to <paramref name="next"/>, the host's.
    /// </summary>
    uint32_t NextNumber(size_t seat) const;
    void RaiseNextNumber(size_t seat, uint32_t next);
    /// <summary>
    /// The campaign replaced by <paramref name="campaign"/> read from save <paramref name="save"/> (its seats' images
    /// taken from it), this game's seat put back into GlobalLog() if it was in.
    /// </summary>
    bool TakeCampaign(MCCoopCampaign campaign, std::span<const uint8_t> save);
    /// <summary>A guest: the save the host sent taken.</summary>
    bool TakeHostSave(std::span<const uint8_t> save);
    /// <summary>
    /// A guest: the host's save <paramref name="save"/> of campaign <paramref name="id"/> kept as its copy of it, off the game's thread
    /// (MCCoopCampaign::KeepLater; what became of it: <see cref="TendKeeping"/>): once the planning has begun
    /// in this room, whatever the serial of the copy kept (backed up first if it's this game's own line: as far on as
    /// the room's first save from the host or further, and not it); before, only a newer one
    /// (<see cref="MCCoopCampaign::KeepCopy"/>), and none over this game's own line. With <paramref name="taken"/>, the
    /// host is told it was taken at that serial once the disk has it, or has refused it (MCCoopOp::SaveTaken), and at once
    /// for one held back over this game's own line.
    /// </summary>
    void KeepHosts(std::string_view id, std::span<const uint8_t> save, std::optional<uint32_t> taken = std::nullopt);
    /// <summary>
    /// What became of the save this game is keeping off its thread (<see cref="KeepHosts"/>, <see cref="KeepOwn"/>). One
    /// the disk didn't take is to be said in the chat (<see cref="TellNotSaved"/>), once until one is kept again, and is
    /// tried again (<see cref="SaveIfDue"/>).
    /// </summary>
    void TendKeeping();
    /// <summary>A guest: the host that waited to hear of the save on its way to the disk is no longer its host.</summary>
    void OweNoWord();
    /// <summary>A guest: the host told that its save of serial <paramref name="serial"/> was taken, and what became of the copy.</summary>
    static void SendSaveTaken(uint32_t serial, MCCoopCopyKept copy);
    /// <summary>A guest: <paramref name="word"/>, an order that is no operation, to the host.</summary>
    static void SendWord(MCCoopOrder word);
    /// <summary>A guest: the seats' players as the host's table last told them.</summary>
    void SeatAsTold();
    /// <summary>Port-only (Redux HD): a guest's: a seat's state as its host told it.</summary>
    struct MCToldState
    {
        MCCoopImageHead Head;
        /// <summary>The state (MCCoopStateImage); as it comes, what changed in it (MCCoopChangeImage).</summary>
        std::vector<uint8_t> State;
        /// <summary>This game's orders answered by changes it couldn't take, which this state (sent whole) holds.</summary>
        std::vector<std::pair<uint16_t, MCCoopAnswer>> Answers;
        /// <summary>Whether its host told the seat's lightest drop with it (a change's), and that; none: none.</summary>
        bool Weighed = false;
        std::optional<float> Lightest;
        /// <summary>Another seat's held under the player's hand: the state read and its image checked, for <see cref="SeatUnit"/>; none where it isn't one.</summary>
        std::optional<MCCoopSeatState> Read;
    };

    /// <summary>The session, a guest's; none (logged) when this game hosts or holds none.</summary>
    static MCOptionalRef<MCCoopSession> AsGuest();
    /// <summary><paramref name="piece"/> of a seat's state or change added to <paramref name="pieces"/>: it whole, once it is.</summary>
    static std::optional<MCToldState> PutTogether(MCCoopAssembly& pieces, MCCoopImagePiece piece);
    /// <summary>Whether <paramref name="head"/>'s seat is one of the campaign this game holds (logged when not).</summary>
    bool HoldsSeatOf(const MCCoopImageHead& head) const;
    /// <summary>
    /// A guest: the state <paramref name="told"/>'s change makes of the seat's last taken (<see cref="TakeSeatState"/>); or
    /// when it makes none, that seat asked for whole, what comes of it till then dropped but for the answers.
    /// </summary>
    void TakeSeatChange(MCToldState told);
    /// <summary>
    /// A guest: the seat <paramref name="told"/> names is as the host has it: at once, or with <paramref name="mayWait"/>
    /// once the screen holds nothing.
    /// </summary>
    void TakeSeatState(MCToldState told, bool mayWait = true);
    /// <summary>
    /// A guest: another player's seat is as <paramref name="told"/> has it, its company not read now but once it's needed
    /// (<see cref="ReadSeats"/>), and the shop read only when it changed. False with nothing done when it's this game's own
    /// seat, came without its lightest drop, or doesn't read.
    /// </summary>
    bool TakeStateUnread(const MCToldState& told);
    /// <summary>A guest: seat <paramref name="seat"/>'s image, what it leaves out and the shop are <paramref name="state"/>'s, the newest.</summary>
    void HoldState(size_t seat, MCCoopSeatState state);
    /// <summary>
    /// The newest shop (<see cref="_Newer"/>) in every image held, as the host's save has it: a guest's, a seat's state
    /// brings its own image alone; the host's, each seat changed since they were packed packed again with it. False when an
    /// image doesn't take it (logged): it's still newer than them, tried again as they're next asked for.
    /// </summary>
    bool EvenShops();
    /// <summary>A guest: no state is waited for whole any more.</summary>
    void ForgetStatesAsked();
    /// <summary>
    /// A guest's seat states come while its screen held something (a deal's window, a carried thing, a knob): each
    /// seat's newest, in the order the newest came, taken once it holds none (<see cref="TakeHeldSeatStates"/>), so
    /// nothing is swapped under the player's hand (every seat's image holds the shop). Taken in that order, the last
    /// is the newest: the campaign's serial and shop are never an older state's. The orders this game's own states
    /// replaced answered (at most <c>MostHeldAnswers</c>), for their refusals.
    /// </summary>
    std::vector<MCToldState> _HeldSeatStates;
    std::vector<std::pair<uint16_t, MCCoopAnswer>> _HeldAnswers;
    /// <summary>
    /// This game's seat, in GlobalLog() for the planning, replaced by <paramref name="company"/>; its drop (this game's
    /// own, never in a save) kept by unit and put back (MCDeploy::Keep, PutBackKept), which tells the other games each
    /// unit's place in the seat's force again, and each place it no longer fills. What else is to be done to the seat
    /// (<paramref name="replaced"/>: a guest's orders still out shown on it) is done before the drop goes back.
    /// </summary>
    void ReplaceOwnSeat(MCCoopCompany company, const std::function<void()>& replaced = {});
    /// <summary>
    /// This game's orders answered: those its held states replaced had answered, then the one <paramref name="head"/>
    /// names. With <paramref name="replaced"/> its seat is the host's as of <paramref name="head"/>, the orders still out
    /// to be done again on it (MCPlanningActions::Reconcile).
    /// </summary>
    void TakeAnswers(const MCCoopImageHead& head, bool replaced);
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Planning orders"): what each seat's image leaves out (MCCoopUnsaved), taken
    /// with it (the host's: <see cref="HoldChange"/>, sent with the seat; a guest's: <see cref="HoldState"/>), and given
    /// back to the seat as it's read. None for a planning's seats until its first order, held as their images read.
    /// </summary>
    std::vector<MCCoopUnsaved> _SeatUnsaved;
    /// <summary>The whole saves the images held came from, counted (<see cref="SeatsToldAt"/>).</summary>
    uint32_t _SavesHeld = 0;
    /// <summary>Seat <paramref name="seat"/> as last saved: its image read, with what it leaves out; none when it doesn't read (logged).</summary>
    std::optional<MCCoopCompany> SeatAsSaved(size_t seat);
    /// <summary>
    /// Seat <paramref name="seat"/> held as last saved again (<see cref="SeatAsSaved"/>), the shop with it: an order undone
    /// that no save could be made of. An order done is never read back.
    /// </summary>
    void ReadSeatBack(size_t seat);
    /// <summary>A guest: the campaign it holds is the host's as of serial <paramref name="serial"/>; never an older one's.</summary>
    void FollowSerial(uint32_t serial);
    /// <summary>
    /// The host: a won mission's results gathered into <paramref name="after"/>, each seat's file written (<see
    /// cref="GatherResults"/>).
    /// </summary>
    void Gather(MCCoopAfterMission& after);
    /// <summary>The same: each seat's file that isn't there yet written from its results.</summary>
    void WriteResults(MCCoopAfterMission& after);
    /// <summary>
    /// The results gathered (<see cref="AfterMission"/>) applied with GlobalLog(), saved and sent: whether they were. To
    /// every seat, a player's there or away, or to none: one whose results weren't written or don't read leaves the
    /// campaign and each seat as before the mission, as a save not made does, and the player is told.
    /// </summary>
    bool Apply(MCCoopAfterMission& after);
    /// <summary>
    /// A mission's MechWarriors no seat's shop offers from then on, by their description (MCPurPilotData::DescIndex): those
    /// killed in it, and those it handed over to a seat.
    /// </summary>
    struct MCPilotsGone
    {
        std::set<int32_t> Killed;
        std::set<int32_t> HandedOver;
    };

    /// <summary>The seats' results files (<see cref="Gather"/>) deleted, done with.</summary>
    void DropResultsFiles();
    /// <summary>
    /// The host: seat <paramref name="seat"/>'s company after the mission, read from its image with its results file (<see
    /// cref="ApplyResults"/>), the shop's MechWarriors killed or handed over there added to <paramref name="gone"/>; none
    /// when they don't read (logged). The campaign's own seat is left as it is.
    /// </summary>
    std::optional<MCCoopCompany> SeatAfter(size_t seat, const MCCoopAfterMission& after, MCPilotsGone& gone);
    /// <summary>
    /// After a mission, the campaign moved on and saved or kept where it was (a lost mission, a seat's results unread, a
    /// save not made): every seat read from its image, which also leaves the logistics, made new on the way back from the
    /// mission, at the campaign's mission and shop, so the next room's saves are made (<see cref="ApplyResults"/>).
    /// </summary>
    void ReadSeatsBack();

    /// <summary>The host's: the seats whose players finished the mission, noted at its end (<see cref="MissionEnded"/>).</summary>
    std::optional<std::vector<size_t>> _Finishers;

    /// <summary>A new campaign's start file (the host's), dealt again as players come while <see cref="_Fresh"/>.</summary>
    std::string _StartFile;
    /// <summary>The host's: a new campaign whose first planning hasn't begun.</summary>
    bool _Fresh = false;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): the host's: when its copy's file, which the room plays, was
    /// written; a new campaign's none.
    /// </summary>
    int64_t _CopySaved = 0;
    /// <summary>The host's: the campaign's save as last made, and the guests it knows (by session id).</summary>
    std::vector<uint8_t> _Save;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Leaving"): a guest's: the host's last whole save in this room, as its
    /// bytes came, or as a planning's seat states made it (<see cref="KeepHeld"/>); none until then.
    /// </summary>
    std::vector<uint8_t> _HostsSave;
    /// <summary>
    /// Port-only (Redux HD): a guest's: the logistics <see cref="_HostsSave"/> was read in, no planning begun since: the
    /// same save sent again (as each player sits down, or after the results') isn't read again.
    /// </summary>
    std::weak_ptr<MCLogistics> _HostsSaveReadIn;
    /// <summary>
    /// The host's, its room taken over (<see cref="TakeOverRoom"/>): that save isn't this game's copy yet (its own line is,
    /// or its disk didn't take the host's): kept as the planning begins, or with the campaign's next change.
    /// </summary>
    bool _SaveUnkept = false;
    std::map<uint32_t, MCGuest> _Guests;
    /// <summary>The host's: the players in the room told the seat table.</summary>
    std::set<uint32_t> _Told;
    /// <summary>A guest's: the host's last table, and the room it asked its seat in (its campaign's id, nonce and host's key) and
    /// the player it asked as.</summary>
    MCCoopSeatTable _Table;
    std::string _AskedIn;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the host's: its room's nonce (each room's own,
    /// made again when the room is hosted again), and the table's campaign, nonce, key and signature as last signed
    /// (<see cref="Signed"/>).
    /// </summary>
    std::string _Nonce = MCRandomId();
    MCCoopSeatTable _Signed;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a guest's: the room these are of (its campaign,
    /// nonce and host's key), and whether the planning has begun in it (so the host's saves are kept whatever the serial
    /// of the copy kept: <see cref="KeepHosts"/>).
    /// </summary>
    std::string _KeepingIn;
    bool _Played = false;
    /// <summary>A save this game's disk didn't take, the host's or a guest's copy, not yet said (<see cref="TellNotSaved"/>).</summary>
    bool _NotSavedUntold = false;
    /// <summary>The host's: a seat topped up after the last mission, and by how much, not yet said (<see cref="TellTopUps"/>).</summary>
    struct MCTopUp
    {
        size_t Seat = 0;
        int32_t Points = 0;
    };

    MCTradesOut _Trades;
    /// <summary>The seat this game's player was last told of, and how many missions had charged it (MCComStarAccount::Charges).</summary>
    struct MCComStarSeen
    {
        std::string CampaignId;
        size_t Seat = 0;
        uint32_t Charges = 0;
    };

    std::optional<MCComStarSeen> _ComStarSeen;

    std::vector<MCTopUp> _TopUps;
    /// <summary>The campaign they're of.</summary>
    std::string _TopUpsOf;
    /// <summary>This game's disk didn't take the last copy tried off the game's thread (<see cref="TendKeeping"/>), which is said once.</summary>
    bool _CopyNotKept = false;
    /// <summary>
    /// A guest's: the copy kept against the room's host's saves (whether it's this game's own line, and the last save of a
    /// host's it kept: its copy while that's the one), and whether this room has judged it (by its first save from the
    /// host: <see cref="KeepHosts"/>).
    /// </summary>
    std::shared_ptr<MCCoopLine> _Line = std::make_shared<MCCoopLine>();
    bool _LineJudged = false;
    /// <summary>A save on its way to the disk, and the serial a guest's host waits to hear it took (none: no one waits).</summary>
    struct MCKeeping
    {
        uint64_t Write = 0;
        std::optional<uint32_t> Taken;
    };

    std::optional<MCKeeping> _Keeping;
    /// <summary>When the oldest change held but not yet on its way to the disk was made (SDL_GetTicks); none: none is (<see cref="SaveIfDue"/>).</summary>
    std::optional<uint64_t> _UnwrittenSince;
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the seats' states as last told, the host's and
    /// a guest's alike, and a guest's pieces of the next change.
    /// </summary>
    MCCoopStates _States;
    MCCoopAssembly _ChangePieces;
    /// <summary>A guest's: the seats whose state it asked for whole, and its own orders' answers dropped till it comes (<see cref="TakeSeatChange"/>).</summary>
    std::set<size_t> _StatesAsked;
    std::vector<std::pair<uint16_t, MCCoopAnswer>> _AnswersAsked;
    /// <summary>A guest's: the other seats whose last state isn't read yet (<see cref="TakeStateUnread"/>), each with its lightest drop.</summary>
    std::map<size_t, std::optional<float>> _Unread;
    /// <summary>Each seat's image (<see cref="SeatImages"/>), the host's as of the last time they were packed.</summary>
    std::vector<std::vector<uint8_t>> _SeatImages;
    /// <summary>
    /// What's newer than the images held, until <see cref="EvenShops"/>: the shop of the last state told (a guest's), or of
    /// the last change held (the host's: <see cref="HoldChange"/>), none while every image has the same; and the host's
    /// seats changed since, or told from, as their saves' parts (<see cref="HeldParts"/>).
    /// </summary>
    MCCoopNewer _Newer;
    /// <summary>
    /// The host's: its save's header as of the last change held, while the save's bytes are from before it (<see cref="Save"/>);
    /// none: they're its newest. (As of then: the campaign is changed, a seat's player or its mission, before the save with
    /// that is made, and the one before it is what that is judged newer than, and put back from.)
    /// </summary>
    std::optional<MCCoopHeader> _SaveBehind;
    /// <summary>
    /// A guest's: the shop shown was read from another seat's state with this game's orders out: its next own answer reads
    /// its seat too, the orders still out shown on it again (<see cref="TakeStateBetween"/>).
    /// </summary>
    bool _ShopReadAnew = false;
    /// <summary>The openings' images of the campaign's save, which a planning's orders change nothing of but the shop.</summary>
    std::vector<std::vector<uint8_t>> _OpeningImages;
    /// <summary>The host's: the mission's results applied already, as they came up (<see cref="TakeResults"/>).</summary>
    bool _TookResults = false;
    /// <summary>
    /// A guest's: the host's save that came at the results, where no logistics is up to read its seats with: kept on the
    /// disk as it comes, taken on the way back (<see cref="ApplyResults"/>).
    /// </summary>
    std::vector<uint8_t> _WinSave;
    /// <summary>
    /// A guest's, back from a mission won without the host's save of the win: the serial of the campaign's save from
    /// before it, until the host's next room says its own (<see cref="TakeSeatTable"/>).
    /// </summary>
    std::optional<uint32_t> _WinUnheard;
    /// <summary>The logistics this game's seat is in for the planning (<see cref="OwnSeatIn"/>).</summary>
    std::weak_ptr<MCLogistics> _SeatLogistics;
    /// <summary>The saves being put together, by sender, and the seat states (the host's).</summary>
    std::map<uint32_t, MCCoopAssembly> _SavePieces;
    MCCoopAssembly _SeatPieces;
};
