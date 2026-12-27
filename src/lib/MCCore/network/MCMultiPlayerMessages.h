#pragma once

// Original source: mcx\network\multplyr.cpp: the game's message types and the fixed layouts its send functions build
// in MultiPlayer's message buffer. The struct names are the port's (the original wrote through raw pointers). The
// update messages (mover, turret, weapon fire, hits, world state) are arrays of packed chunks and are built in place.

#include "linkup/MCLinkupMessages.h"
#include <algorithm>
#include <array>
#include <optional>
#include <span>

/// <summary>
/// The game's message types (bits 0-9 of the linkup header), handled by MultiPlayerApplicationCallback. 6, 9 and 12
/// are the linkup layer's, passed on.
/// </summary>
/// <remarks>The names are the port's (after the handlers); the values are the original's (wire format).</remarks>
enum class MCMPMessageType : uint16_t
{
    NewServer = 6,
    PlayerRemoved = 9,
    Latency = 12,
    Chat = 13,
    PlayerCheckIn = 15,
    PlayerSetup = 16,
    PlayerCheckInReceipt = 17,
    StartPlanning = 19,
    StartScenario = 20,
    EndScenario = 21,
    PlayerOrder = 22,
    PlayerMoverGroup = 23,
    PlayerArtillery = 24,
    MoverUpdate = 25,
    TurretUpdate = 26,
    MoverWeaponFireUpdate = 27,
    TurretWeaponFireUpdate = 28,
    MoverCriticalHitUpdate = 29,
    WeaponHitUpdate = 30,
    WorldStateUpdate = 31,
    DeployForce = 32,
    RemoveForce = 33,
    PlayerUpdate = 34,
    PrepareScenario = 35,
    ReadyForBattle = 36,
    FileInquiry = 37,
    FileReport = 38,
    LoadMission = 39,
    Start = 40,
    JoinTeam = 41,
    SwitchScreen = 42,
    RPUpdate = 43,
    TechbaseChange = 44,
    SessionCheckIn = 45,
    /// <summary>Port: a configured match (<c>MPGameConfiguration</c>): teams, tech bases, points and the mission in one.</summary>
    StartMatch = 46,
    /// <summary>
    /// Port: a player's build's gameplay rules beyond the original and the match options it plays (<c>MCMatchRule</c>
    /// bits, a long), to the server as the session screen opens, with its answer to a file inquiry and before its
    /// check-in. A build without them sends none, and ignores both rule messages. Port-only (Redux HD): then the
    /// features it has (<c>MCMPPlayerRulesMessage</c>), which an earlier build doesn't read.
    /// </summary>
    PlayerRules = 47,
    /// <summary>
    /// Port: the rules the match plays by (a long), from the server before the scenario starts: its own choices that
    /// every player's build plays by.
    /// </summary>
    MatchRules = 48,
    /// <summary>
    /// Port: what the match plays of the host's match options (<c>MCMPMatchOptionsMessage</c>), to everyone as it
    /// changes and before the match starts. A build without them ignores it, and shows the mission's own weather and
    /// time of day.
    /// </summary>
    MatchOptions = 49,
    /// <summary>
    /// Port: the rules each player's build plays by as the host heard them (<c>MCMPPlayersRulesMessage</c>), to everyone
    /// as they come: every player's MATCH OPTIONS names whose game lacks an option. A build without it ignores it.
    /// </summary>
    PlayersRules = 50,
    /// <summary>
    /// Port: the sender's game restarts into an update and joins again (a guest) or hosts the room again (the host):
    /// the room keeps its place (network/MCLobbyUpdate.h). A header alone. The host sends it to the guests whose rules
    /// have MCMatchRule::RejoinsHost; a build without it ignores it.
    /// </summary>
    Updating = 51,
    /// <summary>
    /// Port: the sender's restart into an update is off after its Updating (the update failed, or the match started
    /// first): it stays, and the room no longer keeps its place (network/MCLobbyUpdate.h). A header alone; a build
    /// without it ignores it.
    /// </summary>
    RestartOff = 52,
    /// <summary>
    /// Port-only (Redux HD): a player's LIGHTS (<c>MCMPLightsMessage</c>), to the server, which turns them and sends it on
    /// to everyone (mission/MCNightLights.h). Sent only in a match whose rules have MCMatchRule::NightLights, so every
    /// game in it knows it.
    /// </summary>
    Lights = 53,
    /// <summary>
    /// Port-only (Redux HD): a dropped player's units handed to its teammates (<c>MCMPHandoverMessage</c>), from the
    /// server to everyone as the player's leave reaches it in a mission (network/MCMechHandover.h): each unit's new
    /// player and slot. A build without it ignores it, and goes on showing the units as the dropped player's.
    /// </summary>
    Handover = 54,
    /// <summary>
    /// Port-only (Redux HD): the host's room ends (<c>MCMPLongMessage</c>, its value an <c>MCRoomEnd::MCHow</c>): the host
    /// closes it (its EXIT), or hosts it again for a rematch (REMATCH at the results), which its guests join again
    /// (network/MCRoomEnd.h). Sent to everyone; a build without MCMatchRule::Rematch ignores it.
    /// </summary>
    RoomEnds = 55,
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md): the host's internet game is an MCO room too
    /// (<c>MCMPMcoRoomMessage</c>), to each guest whose build has MCMatchRule::Rematch (Redux HD's), which sits in it
    /// quietly (network/MCMcoSeats.h). A build without seats ignores it.
    /// </summary>
    McoRoom = 56,
    /// <summary>
    /// Port-only (Redux HD): a guest's seat in its host's MCO room (<c>MCMPMcoSeatMessage</c>), to the host: asked for
    /// as the room's word comes, then taken (its MCO id) or not as MCO answers.
    /// </summary>
    McoSeat = 57,
    /// <summary>
    /// Port-only (Redux HD): MCO's players waiting in the host's internet game's room (<c>MCMPMcoWaitingMessage</c>), to
    /// each guest told the room as they change: the room's WAITING cards.
    /// </summary>
    McoWaiting = 58,
    /// <summary>
    /// Port-only (Redux HD): a line of the host's MCO room in its session's chat (<c>MCMPMcoChatMessage</c>), to each
    /// Redux HD guest: a waiting player's line, or MCO's own about one (SPEC-mco-hosting.md's "The chat").
    /// </summary>
    McoChat = 59,
    /// <summary>
    /// Port-only (Redux HD): a guest's word to its host, as its room opens (<c>MCFIGuaranteedMessageHeader</c> alone),
    /// that it seats a player who joins after itself: the host then gives a newcomer the room as it stands, and nobody
    /// else's room opens again (MCRoomModel::WatchRoom). A host without it ignores it; a guest without it is shown the
    /// room again with everyone, by the 1998 game's messages.
    /// </summary>
    SeatsInPlace = 60,
    /// <summary>
    /// Port-only (Redux HD): the turret update of a match whose map needs MCMatchFeature::ManyTurrets
    /// (<c>MCMPWideTurretUpdateMessage</c>): 1998's TurretUpdate from a 16-bit roster index on, as many turrets as a
    /// message holds, each message numbered as an update of its own. Sent only in such a match, so every game in it
    /// knows it.
    /// </summary>
    WideTurretUpdate = 61,
    /// <summary>
    /// Port-only (Redux HD): the turret weapon fire of such a match (<c>MCMPWideTurretFireMessage</c>): each firing
    /// turret's 16-bit roster index and number of chunks, then the chunks, in as many messages as it takes.
    /// </summary>
    WideTurretFire = 62,
    /// <summary>
    /// Port-only (Redux HD): the mover update of a match whose map needs MCMatchFeature::ManyUnits
    /// (<c>MCMPWideMoverUpdateMessage</c>): 1998's MoverUpdate for the movers from a roster index on, as many as a
    /// message holds, each message numbered as an update of its own. Sent only in such a match, so every game in it
    /// knows it.
    /// </summary>
    WideMoverUpdate = 63,
    /// <summary>
    /// Port-only (Redux HD): the mover update of a match whose map needs MCMatchFeature::MoreUnits
    /// (<c>MCMPMoreUnitsMoverUpdateMessage</c>): the wide mover update with its first mover and count in 16 bits. This and
    /// the four after it are sent only in such a match, so every game in it knows them (network/MCMoreUnitsMessages.h).
    /// </summary>
    MoreUnitsMoverUpdate = 64,
    /// <summary>
    /// Port-only (Redux HD): the movers' weapon fire of such a match (<c>MCMPWideTurretFireMessage</c>'s layout): each
    /// firing mover's 16-bit roster index and number of chunks, then the chunks, each its word and its index's rest
    /// (MCMoreUnitsChunkBytes), in as many messages as it takes.
    /// </summary>
    MoreUnitsMoverFire = 65,
    /// <summary>Port-only (Redux HD): the turrets' weapon fire of such a match, as its movers' (MoreUnitsMoverFire).</summary>
    MoreUnitsTurretFire = 66,
    /// <summary>
    /// Port-only (Redux HD): the movers' critical hits and radio lines of such a match
    /// (<c>MCMPMoreUnitsCriticalHitsMessage</c>): each mover's 16-bit roster index and its critical hit and radio counts,
    /// then their bytes, in as many messages as it takes.
    /// </summary>
    MoreUnitsCriticalHits = 67,
    /// <summary>
    /// Port-only (Redux HD): the turret update of such a match (<c>MCMPWideTurretUpdateMessage</c>'s head): each turret's
    /// target as a 16-bit mover roster index (MCMoreUnitsNoTarget for none), from a 16-bit roster index on.
    /// </summary>
    MoreUnitsTurretUpdate = 68,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "The script"): a co-op mission's script's effects, the host's
    /// to its guests (<c>MCMPCoopEffectsMessage</c>, network/MCCoopMessages.h).
    /// </summary>
    CoopEffects = 69,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op host's digest of the objectives and each
    /// unit's state (<c>MCMPCoopDigestMessage</c>, network/MCCoopDrift.h), every few seconds.
    /// </summary>
    CoopDigest = 70,
    /// <summary>Port-only (Redux HD): a co-op guest's ask for the units that drifted (<c>MCMPCoopDriftMessage</c>).</summary>
    CoopDrift = 71,
    /// <summary>Port-only (Redux HD): a co-op host's resend of units' states in full (<c>MCMPCoopUnitsMessage</c>).</summary>
    CoopUnits = 72,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a co-op player's drop, its tons and units
    /// and whether it is ready (<c>MCMPCoopDropMessage</c>), to every player each time it changes: the mission's weight
    /// is one pool.
    /// </summary>
    CoopDrop = 73,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op guest's ask for its seat in the
    /// room's campaign (<c>MCMPCoopSeatMessage</c>, network/MCCoopSeatMessages.h), to the host: its key, its name, and
    /// the serial of the copy it keeps of that campaign. Sent only in a co-op room, so every game in it knows it.
    /// </summary>
    CoopSeat = 74,
    /// <summary>
    /// Port-only (Redux HD): a co-op host's seat table (<c>MCMPCoopSeatsMessage</c>), to everyone as it changes: the
    /// campaign's id and serial, then each seat's key, name, player and whether the player is there; port-only (the
    /// workspace's SPEC-coop.md, "Joining"): the copy played and its mission, each seat's company in numbers, a new
    /// seat's, and the host's difficulty.
    /// </summary>
    CoopSeats = 75,
    /// <summary>
    /// Port-only (Redux HD): a piece of a co-op campaign's save (<c>MCMPCoopImageMessage</c>), from the host to a guest
    /// that lacks it or holds an older one, or from a guest whose kept copy is newer to the host.
    /// </summary>
    CoopSave = 76,
    /// <summary>
    /// Port-only (Redux HD): a co-op guest's logistics operation (<c>MCMPCoopOrderMessage</c>), to the host, which runs
    /// it on the guest's seat as single player's logistics would and answers with the seat's state.
    /// </summary>
    CoopOrder = 77,
    /// <summary>
    /// Port-only (Redux HD): a piece of one seat's company's image (<c>MCMPCoopImageMessage</c>), from the host to
    /// everyone after a change to it: every game takes the seat whole.
    /// </summary>
    CoopSeatState = 78,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): a co-op host's pause for
    /// everyone (<c>MCMPLongMessage</c>, its value 1) or its end (0), from the host to every guest, in the mission.
    /// </summary>
    CoopPause = 79,
    /// <summary>
    /// Port-only (Redux HD): a co-op player's mark on the map (<c>MCMPCoopMarkMessage</c>), from any seated player to
    /// everyone, in the mission.
    /// </summary>
    CoopMark = 80,
    /// <summary>
    /// Port-only (Redux HD): a ready co-op guest's ask to pick again (<c>MCMPLongMessage</c>, its value unused), to the
    /// host, whose game starts the mission; the same back, from the host, when it may: its check-in cleared, the mission
    /// not started till it's ready again. None back once the start is sent: the guest's drop goes as it was ready.
    /// </summary>
    CoopUnready = 81,
    /// <summary>
    /// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "After the mission"): a co-op host's results of
    /// its mission (<c>MCMPCoopResultsMessage</c>, network/MCCoopSeatMessages.h), to every guest just before its end: each
    /// seat's share of the earnings and every fielded MechWarrior's gains, which every game's results show. A guest whose
    /// host sends none shows its own.
    /// </summary>
    CoopResults = 82,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): what a co-op host's won mission gave each
    /// seat beside its own units (<c>MCMPCoopSpoilsMessage</c>, network/MCCoopSeatMessages.h), to every guest as its
    /// results come up, just before the campaign's save with it: who got which salvage, on every game's results.
    /// </summary>
    CoopSpoils = 83,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a piece of what changed in one seat's state
    /// (<c>MCMPCoopImageMessage</c>, whose image is a <c>MCMPCoopSeatChange</c> and Zstandard's change after it), in
    /// CoopSeatState's place to a game with MCMatchFeature::CoopChanges: against the last state of that seat told to it, or
    /// with none told since, the seat in the campaign's save it took.
    /// </summary>
    CoopSeatChange = 84,
    /// <summary>
    /// Port-only (Redux HD; SPEC-rematch.md): a player's choice on its match's results (<c>MCMPLongMessage</c>, its value
    /// an <c>MCRematch::MCChoice</c>), sent to everyone as it's made, and again by each game as it joins the room's next
    /// session (network/MCRematch.h). Only between builds with MCMatchFeature::RematchAll; 69-89 are co-op's.
    /// </summary>
    RematchChoice = 90,
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "Handing the room to an MCO player and back"): the host's MCO room went
    /// to an MCO player (<c>MCMPMcoHandedOnMessage</c>), to each Redux HD guest just before the room ends
    /// (network/MCRoomEnd.h's ToMco): its quiet seat there is kept (network/MCMcoSeats.h). A build without it ignores it.
    /// </summary>
    McoHandedOn = 91,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): a co-op guest's trade to the host, made,
    /// accepted, declined or taken back (<c>MCMPCoopTradeMessage</c>, network/MCCoopSeatMessages.h). This and the next only
    /// where every game has MCMatchFeature::CoopTrades.
    /// </summary>
    CoopTradeAsk = 92,
    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): what a co-op host says of a trade, to every
    /// guest: it's out as an offer, or how it ended (<c>MCMPCoopTradeMessage</c>).
    /// </summary>
    CoopTradeTold = 93
};

/// <summary>The header word of a guaranteed game message of <paramref name="type"/>.</summary>
constexpr uint16_t GuaranteedHeader(MCMPMessageType type)
{
    return static_cast<uint16_t>(FIMSG_GUARANTEED | static_cast<uint16_t>(type));
}

/// <summary>The header word of a plain game message of <paramref name="type"/>.</summary>
constexpr uint16_t PlainHeader(MCMPMessageType type)
{
    return static_cast<uint16_t>(type);
}

#pragma pack(push, 1)

/// <summary>Chat (guaranteed): a flag, then the zero-terminated text; sent as strlen(text) + 10 bytes.</summary>
/// <remarks>Fixed layout; the text follows it.</remarks>
struct MCMPChatMessage : public MCFIGuaranteedMessageHeader
{
    /// <summary>1 when sent to everyone (receiver 0).</summary>
    uint8_t ToAll = 0;
};

static_assert(sizeof(MCMPChatMessage) == 9);

/// <summary>
/// Port-only (Redux HD): what a chat line is, said in two bytes after its text's NUL (<see cref="MCChatTrailerMark"/>,
/// then the kind): a player's line, or the game's own notice sent as its player's line ("Ann has left the game."),
/// which the room shows as the game's, with no sender. Every receiver (1998's, upstream's, earlier Redux HD's) reads
/// the text to its NUL, so takes none of it; a line without them (from those builds) is read by its text, as before.
/// </summary>
enum class MCChatKind : uint8_t
{
    Said = 'S',
    Notice = 'N',
};

/// <summary>The first of the two bytes after a chat line's NUL that say its kind (<see cref="MCChatKind"/>).</summary>
inline constexpr uint8_t MCChatTrailerMark = 0xc7;
/// <summary>The bytes after a chat line's NUL: the mark, then the kind.</summary>
inline constexpr size_t MCChatTrailerSize = 2;

/// <summary>
/// The kind <paramref name="message"/> (a chat message, its header too) says after its text's NUL; none without it (an
/// earlier build's or 1998's line, or bytes that aren't a kind).
/// </summary>
inline std::optional<MCChatKind> MCChatKindOf(std::span<const uint8_t> message)
{
    if (message.size() <= sizeof(MCMPChatMessage))
    {
        return std::nullopt;
    }

    const std::span<const uint8_t> text = message.subspan(sizeof(MCMPChatMessage));
    const auto end = std::ranges::find(text, uint8_t{0});

    if (static_cast<size_t>(text.end() - end) <= MCChatTrailerSize || end[1] != MCChatTrailerMark)
    {
        return std::nullopt;
    }

    const auto kind = static_cast<MCChatKind>(end[2]);
    return kind == MCChatKind::Said || kind == MCChatKind::Notice ? std::optional(kind) : std::nullopt;
}

/// <summary>Player check-in and ready-for-battle (guaranteed): the sender's check-in id and home team.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPPlayerCheckInMessage : public MCFIGuaranteedMessageHeader
{
    int8_t CheckInId = 0;
    int8_t HomeTeam = 0;
};

static_assert(sizeof(MCMPPlayerCheckInMessage) == 10);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The mission's start file"): who plays a co-op campaign's mission,
/// as its host had them at the word to load.
/// </summary>
struct MCCoopRoster
{
    /// <summary>No seat: nobody has the commander.</summary>
    static constexpr int8_t NoSeat = -1;

    /// <summary>The commander the mission's scripts know as the player's: the host's.</summary>
    int8_t Host = 0;
    /// <summary>The campaign's seat each player's commander plays.</summary>
    std::array<int8_t, MaxLinkupPlayers> Seats = {NoSeat, NoSeat, NoSeat, NoSeat, NoSeat, NoSeat};

    bool operator==(const MCCoopRoster&) const = default;
};

/// <summary>
/// Port-only (Redux HD): a co-op campaign's word to load (MCMPMessageType::PrepareScenario) with its roster, so every
/// game's start file fields the same seats, whoever has left by then on one and not yet on another. An earlier build
/// reads the header alone, as a match's is.
/// </summary>
struct MCMPPrepareCoopMessage : public MCFIGuaranteedMessageHeader
{
    MCCoopRoster Roster;
};

static_assert(sizeof(MCMPPrepareCoopMessage) == 15);

/// <summary>Player setup (guaranteed): the server's group ids.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPPlayerSetupMessage : public MCFIGuaranteedMessageHeader
{
    uint32_t AllPlayerGroupID = 0;
    uint32_t ClanGroupID = 0;
    uint32_t InnerSphereGroupID = 0;
};

static_assert(sizeof(MCMPPlayerSetupMessage) == 0x14);

/// <summary>
/// Port-only (Redux HD): MCMPMessageType::McoRoom: the MCO room's id, its name, password (a private game's code) and
/// most players, as the host hosted it; each text zero-terminated in its field.
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPMcoRoomMessage : public MCFIGuaranteedMessageHeader
{
    std::array<char, 33> RoomId{};
    std::array<char, 25> Name{};
    std::array<char, 9> Password{};
    int8_t MaxPlayers = 0;
};

static_assert(sizeof(MCMPMcoRoomMessage) == 0x4c);

/// <summary>
/// Port-only (Redux HD): MCMPMessageType::McoSeat: the guest's seat (an <c>MCMcoSeats::MCSeat</c>) and, taken, its MCO
/// id, zero-terminated.
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPMcoSeatMessage : public MCFIGuaranteedMessageHeader
{
    uint8_t Seat = 0;
    std::array<char, 33> ClientId{};
};

static_assert(sizeof(MCMPMcoSeatMessage) == 0x2a);

/// <summary>
/// Port-only (Redux HD): MCMPMessageType::McoHandedOn: the MCO room's id and its new host's MCO name, each
/// zero-terminated.
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPMcoHandedOnMessage : public MCFIGuaranteedMessageHeader
{
    std::array<char, 33> RoomId{};
    std::array<char, 17> Host{};
};

static_assert(sizeof(MCMPMcoHandedOnMessage) == 0x3a);

/// <summary>
/// Port-only (Redux HD): MCMPMessageType::McoWaiting: how many of MCO's players wait, each its MCO name (zero-terminated)
/// and whether it's READY.
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPMcoWaitingMessage : public MCFIGuaranteedMessageHeader
{
    struct Player
    {
        std::array<char, 17> Name{};
        uint8_t Ready = 0;
    };

    uint8_t Count = 0;
    std::array<Player, 6> Players{};
};

static_assert(sizeof(MCMPMcoWaitingMessage) == 0x75);

/// <summary>
/// Port-only (Redux HD): MCMPMessageType::McoChat: the line as the chat holds it (the 1998 bytes, no SMUTI codes),
/// zero-terminated: the chat's longest (MCLogChat::MaxLength) and its zero.
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPMcoChatMessage : public MCFIGuaranteedMessageHeader
{
    std::array<char, 256> Line{};
};

static_assert(sizeof(MCMPMcoChatMessage) == 0x108);

/// <summary>Check-in receipt (guaranteed, to the server): the check-in id; also end scenario: the result.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPLongMessage : public MCFIGuaranteedMessageHeader
{
    int32_t Value = 0;
};

static_assert(sizeof(MCMPLongMessage) == 0xc);

/// <summary>
/// Port-only (Redux HD): a player's rules message (MCMPMessageType::PlayerRules) with its second word, the features its
/// build has (<c>MCMatchFeature</c> bits). A build that reads the rules alone (MCMPLongMessage) reads the first word and
/// leaves the rest; an earlier build's message, the first word alone, says no feature.
/// </summary>
struct MCMPPlayerRulesMessage : public MCMPLongMessage
{
    uint32_t Features = 0;
};

static_assert(sizeof(MCMPPlayerRulesMessage) == 0x10);

/// <summary>
/// Port: what the match plays of the host's match options (guaranteed, <c>MCMatchOptions</c>, as far as every player's
/// build plays them): the weather and time of day every player sees (<see cref="MissionOwn"/>: the mission's own; else an
/// <c>MCWeatherKind</c>, an <c>MCTimeOfDay</c>) and the rules (<c>MCMatchRule</c> bits). A longer message (a later
/// build's) is read as far as this one goes.
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPMatchOptionsMessage : public MCFIGuaranteedMessageHeader
{
    /// <summary>The weather or time of day of a mission's own choosing.</summary>
    static constexpr int8_t MissionOwn = -1;

    int8_t Weather = MissionOwn;
    int8_t TimeOfDay = MissionOwn;
    uint32_t Rules = 0;
};

static_assert(sizeof(MCMPMatchOptionsMessage) == 0xe);

/// <summary>
/// Port-only (Redux HD): the match options message with what the match's map needs of every game after it
/// (MCMatchOptions::Features, <c>MCMatchFeature</c> bits); an earlier build reads the options and leaves it, and an
/// earlier host's message says none.
/// </summary>
struct MCMPMatchFeaturesMessage : public MCMPMatchOptionsMessage
{
    uint32_t Features = 0;
};

static_assert(sizeof(MCMPMatchFeaturesMessage) == 0x12);

/// <summary>Port: the players' rules as the host heard them (MCMPMessageType::PlayersRules), the first Count used.</summary>
struct MCMPPlayersRulesMessage : public MCFIGuaranteedMessageHeader
{
    /// <summary>A player's id and its build's rules (MCMatchRule bits).</summary>
    struct Said
    {
        uint32_t PlayerId = 0;
        uint32_t Rules = 0;
    };

    uint8_t Count = 0;
    std::array<Said, MaxLinkupPlayers> Players{};
};

static_assert(sizeof(MCMPPlayersRulesMessage) == 0x39);

/// <summary>
/// Port-only (Redux HD): the players' rules message with each player's features after it (<c>MCMatchFeature</c> bits),
/// in the players' order; an earlier build reads the rules and leaves them, and an earlier host's message says none.
/// </summary>
struct MCMPPlayersFeaturesMessage : public MCMPPlayersRulesMessage
{
    std::array<uint32_t, MaxLinkupPlayers> Features{};
};

static_assert(sizeof(MCMPPlayersFeaturesMessage) == 0x51);

/// <summary>The most units a Lights message names: a player's movers (MCMultiPlayer::MaxLocalMovers).</summary>
inline constexpr size_t MaxLightsParts = 12;

/// <summary>Port-only: a player's units' headlights turned on or off (MCMPMessageType::Lights), the first Count used.</summary>
struct MCMPLightsMessage : public MCFIGuaranteedMessageHeader
{
    /// <summary>The player whose units they are.</summary>
    int8_t CheckInId = 0;
    /// <summary>1: on; 0: off.</summary>
    uint8_t On = 0;
    uint8_t Count = 0;
    /// <summary>The units' part ids.</summary>
    std::array<uint16_t, MaxLightsParts> Parts{};
};

static_assert(sizeof(MCMPLightsMessage) == 0x23);

/// <summary>The most units a Handover message names: a player's movers (MCMultiPlayer::MaxLocalMovers).</summary>
inline constexpr size_t MaxHandoverUnits = 12;

/// <summary>
/// Port-only: player <see cref="Leaver"/>'s units handed on (MCMPMessageType::Handover), the first Count used: each
/// by its part id, with its new player (number) and slot in that player's roster.
/// </summary>
struct MCMPHandoverMessage : public MCFIGuaranteedMessageHeader
{
    struct Unit
    {
        uint16_t Part = 0;
        int8_t Player = 0;
        int8_t Slot = 0;
    };

    /// <summary>The player who left (its number).</summary>
    int8_t Leaver = 0;
    uint8_t Count = 0;
    std::array<Unit, MaxHandoverUnits> Units{};
};

static_assert(sizeof(MCMPHandoverMessage) == 0x3a);

/// <summary>Player order (guaranteed, to the server): a tactical order packed into two words.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPPlayerOrderMessage : public MCFIGuaranteedMessageHeader
{
    /// <summary><see cref="Flags"/>' bit 5.</summary>
    static constexpr uint8_t FromGroup = 0x20;

    int8_t CheckInId = 0;
    /// <summary>Bit 0: queued; bit 5: the order came from a group; bits 1-4: 1 &lt;&lt; (group id + 1) per group.</summary>
    uint8_t Flags = 0;
    /// <summary>
    /// The way point of an order to a point (MCTacticalOrder::IsToPoint), its x and y as float bits; any other order's
    /// hold nothing: zeros, or an older game's leftover bytes.
    /// </summary>
    uint32_t OrderParam1 = 0;
    uint32_t OrderParam2 = 0;
    /// <summary>TacticalOrder::Pack's two words.</summary>
    std::array<uint32_t, 2> PackedOrder{};
};

static_assert(sizeof(MCMPPlayerOrderMessage) == 0x1a);

/// <summary>Player mover group (guaranteed): which movers form a group and its point man.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPPlayerMoverGroupMessage : public MCFIGuaranteedMessageHeader
{
    int8_t CheckInId = 0;
    int8_t GroupId = 0;
    /// <summary>(1 &lt;&lt; local index per mover) &lt;&lt; 4 | the point man's local index.</summary>
    uint16_t Members = 0;
};

static_assert(sizeof(MCMPPlayerMoverGroupMessage) == 0xc);

/// <summary>
/// Port-only (Redux HD): what a mover group's message says of a lance: made anew (all an earlier build's says), units
/// taken out of it, or broken up. Sent as its number.
/// </summary>
enum class MCLanceChange : uint8_t
{
    Made = 0,
    UnitsOut = 1,
    BrokenUp = 2,
};

/// <summary>
/// Port-only (Redux HD): the player mover group message with what became of the lance after it. Units taken out leave
/// the others' orders running, where a lance made anew clears them. An earlier build reads the group and leaves it.
/// </summary>
struct MCMPPlayerLanceMessage : public MCMPPlayerMoverGroupMessage
{
    MCLanceChange Change = MCLanceChange::Made;
};

static_assert(sizeof(MCMPPlayerLanceMessage) == 0xd);

/// <summary>Player artillery (guaranteed): the target's x and y and the packed ArtilleryChunk.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPPlayerArtilleryMessage : public MCFIGuaranteedMessageHeader
{
    float TargetX = 0;
    float TargetY = 0;
    uint32_t ArtilleryData = 0;
};

static_assert(sizeof(MCMPPlayerArtilleryMessage) == 0x14);

/// <summary>
/// Start scenario (guaranteed, to everyone): per player a value (the caller's array), per mover a flag byte (bit 0:
/// the pilot escapes by ejecting), then the mission name; sent as strlen(name) + 0x39 bytes.
/// </summary>
/// <remarks>Fixed layout; the name follows it.</remarks>
struct MCMPStartScenarioMessage : public MCFIGuaranteedMessageHeader
{
    std::array<int32_t, MaxLinkupPlayers> PlayerValues{};
    std::array<uint8_t, 24> MoverFlags{};
};

static_assert(sizeof(MCMPStartScenarioMessage) == 0x38);

/// <summary>
/// Load mission, start and file report (guaranteed): a word, then a file name; sent as strlen(name) + 0xd bytes.
/// The word is a file report's checksum and is not written by the others.
/// </summary>
/// <remarks>Fixed layout; the name follows it.</remarks>
struct MCMPFileNameMessage : public MCFIGuaranteedMessageHeader
{
    int32_t Value = 0;
};

static_assert(sizeof(MCMPFileNameMessage) == 0xc);

/// <summary>Join team (guaranteed, from the host): the player, the team (0 = none) and the slot on it.</summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPJoinTeamMessage : public MCFIGuaranteedMessageHeader
{
    uint32_t PlayerID = 0;
    int8_t Team = 0;
    int8_t Slot = 0;
};

static_assert(sizeof(MCMPJoinTeamMessage) == 0xe);

/// <summary>
/// Two longs (guaranteed, from the session screen): switch screen (the screen; the second unused), RP update (the
/// points, then the team) and tech base change (the team, then the tech base).
/// </summary>
/// <remarks>Fixed layout.</remarks>
struct MCMPTwoLongMessage : public MCFIGuaranteedMessageHeader
{
    int32_t Value1 = 0;
    int32_t Value2 = 0;
};

static_assert(sizeof(MCMPTwoLongMessage) == 0x10);

/// <summary>One player of a configured match: the id, the team (1 or 2) and the slot on it.</summary>
struct MCMPMatchPlayer
{
    uint32_t PlayerID = 0;
    int8_t Team = 0;
    int8_t Slot = 0;
};

static_assert(sizeof(MCMPMatchPlayer) == 6);

/// <summary>
/// Start match (guaranteed, from the host): the whole of a configured match. A guest that gets it puts the players on
/// their teams, sets the tech bases and points and goes to the mech bay, without the session screen.
/// </summary>
/// <remarks>Fixed layout; the mission's bare name (zero-terminated) follows it.</remarks>
struct MCMPStartMatchMessage : public MCFIGuaranteedMessageHeader
{
    static constexpr size_t MaxMatchPlayers = 6;

    /// <summary>Each team's resource point pool.</summary>
    int32_t Team1Points = 0;
    int32_t Team2Points = 0;
    int8_t Team1TechBase = 1;
    int8_t Team2TechBase = -1;
    uint8_t NumPlayers = 0;
    std::array<MCMPMatchPlayer, MaxMatchPlayers> Players{};
};

static_assert(sizeof(MCMPStartMatchMessage) == 0x37);

/// <summary>
/// Port-only (Redux HD): a wide turret update's head (MCMPMessageType::WideTurretUpdate, plain): then, to the message's
/// end, a byte per turret from roster index <see cref="First"/> on, as 1998's TurretUpdate has for each from 0.
/// </summary>
struct MCMPWideTurretUpdateMessage
{
    uint16_t Header = 0;
    /// <summary>The message's number (receivers drop older ones, as 1998's update's).</summary>
    uint16_t Sequence = 0;
    uint16_t First = 0;
};

static_assert(sizeof(MCMPWideTurretUpdateMessage) == 6);

/// <summary>
/// Port-only (Redux HD): a wide turret weapon fire's head (MCMPMessageType::WideTurretFire): then <see cref="Count"/>
/// entries (<c>MCMPWideTurretFireEntry</c>), then their chunks in the entries' order.
/// </summary>
struct MCMPWideTurretFireMessage : public MCFIGuaranteedMessageHeader
{
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPWideTurretFireMessage) == 0xa);

/// <summary>Port-only (Redux HD): a firing turret in a wide turret weapon fire: its roster index and its chunks' number.</summary>
struct MCMPWideTurretFireEntry
{
    uint16_t Index = 0;
    uint8_t Chunks = 0;
};

static_assert(sizeof(MCMPWideTurretFireEntry) == 3);

/// <summary>
/// Port-only (Redux HD): a wide mover update's head (MCMPMessageType::WideMoverUpdate, plain): then, as 1998's
/// MoverUpdate has them for every mover, the move chunks of the <see cref="Count"/> movers from roster index
/// <see cref="First"/> on (a word each), their status chunks (a word each) and their pilots' order ids (a byte each).
/// </summary>
struct MCMPWideMoverUpdateMessage
{
    uint16_t Header = 0;
    /// <summary>The message's number (receivers drop older ones, as 1998's update's).</summary>
    uint16_t Sequence = 0;
    uint8_t First = 0;
    uint8_t Count = 0;
};

static_assert(sizeof(MCMPWideMoverUpdateMessage) == 6);

/// <summary>
/// Port-only (Redux HD): a MoreUnits match's mover update's head (MCMPMessageType::MoreUnitsMoverUpdate, plain): the wide
/// mover update's, its first mover and count in 16 bits; then the movers as it has them.
/// </summary>
struct MCMPMoreUnitsMoverUpdateMessage
{
    uint16_t Header = 0;
    /// <summary>The message's number (receivers drop older ones, as 1998's update's).</summary>
    uint16_t Sequence = 0;
    uint16_t First = 0;
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPMoreUnitsMoverUpdateMessage) == 8);

/// <summary>
/// Port-only (Redux HD): a MoreUnits match's critical hits' head (MCMPMessageType::MoreUnitsCriticalHits): then
/// <see cref="Count"/> entries (<c>MCMPMoreUnitsCriticalHitsEntry</c>), then each entry's critical hit bytes and radio
/// bytes in the entries' order.
/// </summary>
struct MCMPMoreUnitsCriticalHitsMessage : public MCFIGuaranteedMessageHeader
{
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPMoreUnitsCriticalHitsMessage) == 0xa);

/// <summary>
/// Port-only (Redux HD): a mover in a MoreUnits match's critical hits: its roster index, then how many critical hit
/// bytes and radio bytes it has, as 1998's update counts them.
/// </summary>
struct MCMPMoreUnitsCriticalHitsEntry
{
    uint16_t Index = 0;
    uint8_t CriticalHits = 0;
    uint8_t Radio = 0;
};

static_assert(sizeof(MCMPMoreUnitsCriticalHitsEntry) == 4);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): a co-op player's mark
/// (MCMPMessageType::CoopMark): the spot on the map, in world units.
/// </summary>
struct MCMPCoopMarkMessage : public MCFIGuaranteedMessageHeader
{
    float X = 0.0f;
    float Y = 0.0f;
};

static_assert(sizeof(MCMPCoopMarkMessage) == 0x10);

/// <summary>
/// Port-only (Redux HD): co-op's effects message's head (MCMPMessageType::CoopEffects): then <see cref="Count"/> effects,
/// each its routine (16 bits) and the numbers it carries (network/MCCoopMessages.h).
/// </summary>
struct MCMPCoopEffectsMessage : public MCFIGuaranteedMessageHeader
{
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPCoopEffectsMessage) == 0xa);

/// <summary>
/// Port-only (Redux HD): co-op's digest (MCMPMessageType::CoopDigest): the objectives' digest, then <see cref="Count"/>
/// units' 32-bit digests from roster index <see cref="First"/> on.
/// </summary>
struct MCMPCoopDigestMessage : public MCFIMessageHeader
{
    uint64_t Objectives = 0;
    uint16_t First = 0;
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPCoopDigestMessage) == 0xe);

/// <summary>
/// Port-only (Redux HD): a co-op guest's ask (MCMPMessageType::CoopDrift): whether the objectives drifted, then
/// <see cref="Count"/> 16-bit roster indexes.
/// </summary>
struct MCMPCoopDriftMessage : public MCFIGuaranteedMessageHeader
{
    uint8_t Objectives = 0;
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPCoopDriftMessage) == 0xb);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a co-op player's drop (MCMPMessageType::
/// CoopDrop): its tons and units in the players' one pool, and whether the player is ready for battle with it.
/// </summary>
struct MCMPCoopDropMessage : public MCFIGuaranteedMessageHeader
{
    int32_t Tons = 0;
    uint8_t Units = 0;
    uint8_t Ready = 0;
};

static_assert(sizeof(MCMPCoopDropMessage) == 0xe);

/// <summary>
/// Port-only (Redux HD): a co-op host's resend (MCMPMessageType::CoopUnits): then <see cref="Count"/> units' states
/// (network/MCCoopDrift.h).
/// </summary>
struct MCMPCoopUnitsMessage : public MCFIGuaranteedMessageHeader
{
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPCoopUnitsMessage) == 0xa);

/// <summary>Port-only (Redux HD): an id as co-op's messages carry a campaign's or a room's (MCRandomId's 32 digits; none: zeros).</summary>
using MCMPCoopId = std::array<char, 32>;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op seat's key as co-op's messages
/// carry it (an Ed25519 public key's 32 bytes; none: zeros), and a signature by one (Ed25519's 64 bytes).
/// </summary>
using MCMPCoopKey = std::array<uint8_t, 32>;
using MCMPCoopSignature = std::array<uint8_t, 64>;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op guest's ask for its seat
/// (MCMPMessageType::CoopSeat): its key and its signature for the room, then its name's <see cref="NameLength"/> bytes.
/// The host's save is the one played, so the guest's copy of the campaign isn't said.
/// </summary>
struct MCMPCoopSeatMessage : public MCFIGuaranteedMessageHeader
{
    MCMPCoopKey Key{};
    MCMPCoopSignature Signature{};
    uint8_t NameLength = 0;
};

static_assert(sizeof(MCMPCoopSeatMessage) == 0x69);

/// <summary>
/// Port-only (Redux HD): a co-op host's seat table (MCMPMessageType::CoopSeats): its campaign's id and serial; port-only
/// (the workspace's SPEC-coop.md, "Joining"): the copy the room plays (its player, 0 for a new campaign, and when its
/// file was written, SDL's time, 0 unknown), the campaign's planet and mission, a new seat's company while it has fewer
/// than three (<see cref="HasOpening"/>: its 'Mechs, MechWarriors and resource points) and the host's difficulty
/// (MCCoopDifficulty), every game's in the mission; then <see cref="Count"/> seats (<c>MCMPCoopSeatsEntry</c>), each
/// followed by its name's bytes; then, for a fan campaign's alone, its package (<c>MCMPCoopSeatsPackage</c>) and its id's
/// bytes.
/// </summary>
struct MCMPCoopSeatsMessage : public MCFIGuaranteedMessageHeader
{
    MCMPCoopId CampaignId{};
    /// <summary>Port-only (SPEC-coop.md, "Seats and the save"): the room's nonce, the host's key and its signature of them.</summary>
    MCMPCoopId Nonce{};
    MCMPCoopKey HostKey{};
    MCMPCoopSignature HostSignature{};
    uint32_t Serial = 0;
    uint32_t CopyPlayer = 0;
    int64_t CopySaved = 0;
    uint16_t Mission = 0;
    uint16_t OpeningMechs = 0;
    uint16_t OpeningPilots = 0;
    int32_t OpeningPoints = 0;
    uint8_t Difficulty = 0;
    uint8_t Planet = 0;
    uint8_t HasOpening = 0;
    uint8_t Count = 0;
};

static_assert(sizeof(MCMPCoopSeatsMessage) == 0xc6);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the fan campaign's package a co-op host's seat table is
/// of, after its seats: its key (MCCoopPackage) and its id's length. Only games with MCMatchFeature::CoopPackages are in
/// such a room.
/// </summary>
struct MCMPCoopSeatsPackage
{
    uint32_t Key = 0;
    uint8_t IdLength = 0;
};

static_assert(sizeof(MCMPCoopSeatsPackage) == 0x5);

/// <summary>
/// Port-only (Redux HD): a seat in a co-op host's seat table: its player and whether there, its name's length (not its
/// key: MCCoopSeatRow);
/// port-only (the workspace's SPEC-coop.md, "Joining"): its company's 'Mechs, MechWarriors and resource points.
/// </summary>
struct MCMPCoopSeatsEntry
{
    uint32_t Player = 0;
    uint8_t Present = 0;
    uint8_t NameLength = 0;
    uint16_t Mechs = 0;
    uint16_t Pilots = 0;
    int32_t Points = 0;
};

static_assert(sizeof(MCMPCoopSeatsEntry) == 0x0e);

/// <summary>Port-only (the 0.8.6 trial's review): the skills a MechWarrior's gains carry (MCMechWarrior::NumSkills).</summary>
inline constexpr size_t MCMPCoopSkills = 4;

/// <summary>
/// Port-only (the 0.8.6 trial's review): a co-op host's results of its mission (MCMPMessageType::CoopResults): then
/// <see cref="Seats"/> seats' shares of the resource points earned (an int32_t each), then <see cref="Pilots"/>
/// MechWarriors' gains (<c>MCMPCoopGainsEntry</c>).
/// </summary>
struct MCMPCoopResultsMessage : public MCFIGuaranteedMessageHeader
{
    uint8_t Seats = 0;
    uint8_t Pilots = 0;
};

static_assert(sizeof(MCMPCoopResultsMessage) == 0x0a);

/// <summary>
/// Port-only (the 0.8.6 trial's review): a MechWarrior's gains in a co-op host's results: its unit's place in the
/// mission's fielded units (MCCoopSession::Fielded), its skills before and after (whole), its rank before and after.
/// </summary>
struct MCMPCoopGainsEntry
{
    uint16_t Fielded = 0;
    std::array<uint8_t, MCMPCoopSkills> Before{};
    std::array<uint8_t, MCMPCoopSkills> After{};
    uint8_t OldRank = 0;
    uint8_t Rank = 0;
};

static_assert(sizeof(MCMPCoopGainsEntry) == 0x0c);

/// <summary>
/// Port-only (Redux HD): what a co-op mission gave the seats (MCMPMessageType::CoopSpoils): then <see cref="Count"/>
/// things (<c>MCMPCoopSpoilEntry</c>).
/// </summary>
struct MCMPCoopSpoilsMessage : public MCFIGuaranteedMessageHeader
{
    uint16_t Count = 0;
};

static_assert(sizeof(MCMPCoopSpoilsMessage) == 0x0a);

/// <summary>
/// Port-only (Redux HD): a thing a co-op mission gave a seat: a 'Mech by its part id in the mission (the same on every
/// game), or (0) how many of the component <see cref="MasterId"/>.
/// </summary>
struct MCMPCoopSpoilEntry
{
    int32_t Unit = 0;
    uint16_t Count = 0;
    uint8_t Seat = 0;
    uint8_t MasterId = 0;
};

static_assert(sizeof(MCMPCoopSpoilEntry) == 0x08);

/// <summary>
/// Port-only (Redux HD): a piece of a co-op image (MCMPMessageType::CoopSave: a campaign's save; CoopSeatState: one
/// seat's company; CoopSeatChange: what changed in one): its campaign's id and serial, the host's count of seat states sent (a seat state's), where the
/// piece goes in the image and the image's length, the piece's <see cref="Count"/> bytes (which follow), the guest's
/// order a seat state answers (0: none) and how, the seat, and the number the seat gives next (a seat state's).
/// </summary>
struct MCMPCoopImageMessage : public MCFIGuaranteedMessageHeader
{
    MCMPCoopId CampaignId{};
    uint32_t Serial = 0;
    uint32_t Revision = 0;
    uint32_t Offset = 0;
    uint32_t Total = 0;
    uint16_t Count = 0;
    uint16_t Order = 0;
    uint8_t Seat = 0;
    uint8_t Answer = 0;
    uint32_t Next = 0;
};

static_assert(sizeof(MCMPCoopImageMessage) == 0x42);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): how a seat state's image (CoopSeatState)
/// begins: how many of its 'Mechs and vehicles say what the seat's save leaves out (MCCoopUnsaved), each a <see
/// cref="MCMPCoopUnsavedMech"/> or <see cref="MCMPCoopUnsavedVehicle"/> after it, then the seat's save.
/// </summary>
struct MCMPCoopUnsavedCounts
{
    uint16_t Mechs = 0;
    uint16_t Vehicles = 0;
};

static_assert(sizeof(MCMPCoopUnsavedCounts) == 4);

/// <summary>
/// Port-only (Redux HD): a 'Mech's unsaved parts: its number in its seat, its chassis's price and battle rating, the
/// armour, internal structure and engine damage it arrived with, and its repair sliders' places (on the 1998 panel, in
/// pixels).
/// </summary>
struct MCMPCoopUnsavedMech
{
    uint32_t Number = 0;
    int32_t Price = 0;
    int32_t Rating = 0;
    std::array<uint8_t, 11> Armor{};
    std::array<uint8_t, 8> Internals{};
    uint8_t EngineHits = 0;
    int16_t ArmorSlider = 0;
    int16_t InternalSlider = 0;
    int16_t EngineSlider = 0;
};

static_assert(sizeof(MCMPCoopUnsavedMech) == 0x26);

/// <summary>Port-only (Redux HD): a vehicle's unsaved part: its number in its seat, and its price with no components.</summary>
struct MCMPCoopUnsavedVehicle
{
    uint32_t Number = 0;
    int32_t Price = 0;
};

static_assert(sizeof(MCMPCoopUnsavedVehicle) == 8);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): how a seat's change (CoopSeatChange) begins: the
/// digest of the state it changes as laid out for it (MCCoopLaidOut) and of the state it makes (MCCoopStateImage), both
/// XXH3's 64 bits; how many bytes the state it makes is laid out in; and the tons of the seat's lightest unit that could
/// drop (MCCoopLightestDrop; below 0: none). Then the change.
/// </summary>
struct MCMPCoopSeatChange
{
    uint64_t Base = 0;
    uint64_t Made = 0;
    uint32_t Size = 0;
    float Lightest = 0.0f;
};

static_assert(sizeof(MCMPCoopSeatChange) == 0x18);

/// <summary>
/// Port-only (Redux HD): a co-op guest's logistics operation (MCMPMessageType::CoopOrder): its number (the guest's
/// count), what it is (MCCoopOp), on what (a kind, an index and another) and how many, a 'Mech bay order's place
/// (MCCoopBayList) and setting, its seat, its thing's number there and its other thing's, the first number a purchase
/// takes and the number of the MechWarrior moved or taken out (0: none), then its thing's name's bytes and its other thing's, which the host checks.
/// </summary>
struct MCMPCoopOrderMessage : public MCFIGuaranteedMessageHeader
{
    uint16_t Number = 0;
    uint8_t Op = 0;
    uint8_t Kind = 0;
    int16_t Index = 0;
    int16_t Other = 0;
    int16_t Count = 0;
    uint8_t Place = 0;
    int16_t Value = 0;
    uint8_t Seat = 0;
    uint32_t Unit = 0;
    uint32_t OtherUnit = 0;
    uint32_t First = 0;
    uint32_t Pilot = 0;
    uint8_t NameLength = 0;
    uint8_t OtherNameLength = 0;
};

static_assert(sizeof(MCMPCoopOrderMessage) == 0x28);

/// <summary>
/// Port-only (Redux HD): a co-op trade (MCMPMessageType::CoopTradeAsk, CoopTradeTold): its number (its maker's count), the
/// resource points given and asked for, what is said of it (MCCoopTradeAct), the seat that made it and the one it's to,
/// then <see cref="Gives"/> things given and <see cref="Asks"/> asked for (<c>MCMPCoopTradedEntry</c>).
/// </summary>
struct MCMPCoopTradeMessage : public MCFIGuaranteedMessageHeader
{
    uint32_t Number = 0;
    int32_t GivesPoints = 0;
    int32_t AsksPoints = 0;
    uint8_t Act = 0;
    uint8_t From = 0;
    uint8_t To = 0;
    uint8_t Gives = 0;
    uint8_t Asks = 0;
};

static_assert(sizeof(MCMPCoopTradeMessage) == 0x19);

/// <summary>
/// Port-only (Redux HD): a thing in a co-op trade: its kind (MCCoopThing), its number in the seat that has it (a part's: its
/// master component) and how many.
/// </summary>
struct MCMPCoopTradedEntry
{
    uint32_t Thing = 0;
    uint16_t Count = 0;
    uint8_t Kind = 0;
};

static_assert(sizeof(MCMPCoopTradedEntry) == 0x07);

#pragma pack(pop)

/// <summary>A zero-terminated text at <paramref name="offset"/> of a message, read no further than its end.</summary>
inline std::string_view MessageText(std::span<const uint8_t> bytes, size_t offset)
{
    if (bytes.size() <= offset)
    {
        return {};
    }

    const std::string_view rest(reinterpret_cast<const char*>(bytes.data()) + offset, bytes.size() - offset);
    return rest.substr(0, rest.find('\0'));
}
