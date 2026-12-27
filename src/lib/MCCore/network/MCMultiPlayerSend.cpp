#include "stdafx.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "abl/MCAblRoutines.h"
#include "abl/MCAblRuntime.h"
#include "ai/MCTacticalOrder.h"
#include "lib/MCFatal.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "iface/MCTacticalInterface.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCRoomModel.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "main/MCTelemetry.h"
#include "mission/MCCoopIds.h"
#include "mission/MCScenario.h"
#include "network/MCCoopDrift.h"
#include "network/MCCoopMessages.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCGameDataHash.h"
#include "network/MCMoreUnitsMessages.h"
#include "network/MCWideMoverMessages.h"
#include "network/MCWideTurretMessages.h"
#include "object/MCArtilleryChunk.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectSystem.h"
#include "object/MCTurret.h"
#include "sprite/MCMechStops.h"

#include <algorithm>
#include <bit>
#include <numeric>
#include <utility>

// The multiplayer game's sends: the session messages (chat, check-in, setup, the scenario's start and end), the
// players' orders, and the server's updates of movers, turrets, weapons and the world, each packed into the message
// buffer.

namespace
{
    /// <summary>Where CoopChangeOf puts whether a train car's train stands, and the speed it drives toward.</summary>
    constexpr uint64_t CarStandsBit = 1u << 8;
    constexpr uint32_t CarDesiredSpeedShift = 32;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): what of a unit's state beside its status a co-op host
    /// resends as it changes (MCMultiPlayer::SendCoopChanges): a mover's pilot's status; a train car's (the units with a
    /// place) flags, whether its train stands and the speed the train drives toward, the host's game alone deciding the
    /// first two and its stops for a collision, and a guest's having the third from the script's effect a moment apart.
    /// </summary>
    uint64_t CoopChangeOf(const MCCoopUnitState& state)
    {
        if (state.Place.size() != MCCoopMaxPlace)
        {
            return static_cast<uint32_t>(state.PilotStatus);
        }

        const float speed = state.Place[static_cast<size_t>(MCCoopPlace::Speed)];
        const float desired = state.Place[static_cast<size_t>(MCCoopPlace::DesiredSpeed)];
        return state.DamageStates.front() | (speed == 0.0f ? CarStandsBit : 0) |
               static_cast<uint64_t>(std::bit_cast<uint32_t>(desired)) << CarDesiredSpeedShift;
    }

    /// <summary>scenarioTime of a client's next player update to the server.</summary>
    /// <remarks>Original behaviour: a file static, so it carries over from one game to the next.</remarks>
    float NextPlayerUpdateTime = 0.0f;

    /// <summary>The most mover weapon-fire chunks one update message holds.</summary>
    constexpr int32_t MoverFireChunksPerMessage = 0x77;
    /// <summary>The most weapon-hit chunks one update message holds.</summary>
    constexpr size_t HitChunksPerMessage = 0x7d;
    /// <summary>Where a world-state update's chunks start: past the header, their count and a byte none reads.</summary>
    constexpr size_t WorldStateChunkOffset = 10;
    /// <summary>The most world-state chunks one update message holds.</summary>
    constexpr size_t WorldStateChunksPerMessage = 0x7d;
    static_assert(WorldStateChunkOffset + WorldStateChunksPerMessage * sizeof(uint32_t) <=
                      MCMultiPlayer::MaxWireMessage,
                  "a world-state update's page fits in a message");

    /// <summary>Writes <paramref name="value"/> at <paramref name="offset"/> of <paramref name="buffer"/>.</summary>
    template <class T> void Put(std::span<uint8_t> buffer, size_t offset, const T& value)
    {
        std::memcpy(buffer.data() + offset, &value, sizeof(T));
    }

    /// <summary>
    /// A turret's byte in a turret update: its target's mover roster index, or 0xff for none (asleep, or no target).
    /// </summary>
    uint8_t TurretTargetByte(MCTurret& turret)
    {
        const std::shared_ptr<MCGameObject> target = LockObject(turret.Target);

        if (turret.GetAwake() == 0 || target == nullptr)
        {
            return 0xff;
        }

        if (IsMoverClass(target->ObjectClass))
        {
            return static_cast<uint8_t>(std::static_pointer_cast<MCMover>(target)->NetRosterIndex);
        }

        // Original behaviour (OB-106): a building's part id less 0x48, which the receivers read as a mover's roster index
        // or as no target.
        return static_cast<uint8_t>(target->PartId - 0x48);
    }

    /// <summary>
    /// Port-only (Redux HD): a turret's target in a MoreUnits turret update: its target's mover roster index, or none
    /// (asleep, no target, or a building, which 1998's byte misnamed, OB-106).
    /// </summary>
    uint16_t TurretTargetIndex(MCTurret& turret)
    {
        const std::shared_ptr<MCGameObject> target = LockObject(turret.Target);

        if (turret.GetAwake() == 0 || target == nullptr || !IsMoverClass(target->ObjectClass))
        {
            return MCMoreUnitsNoTarget;
        }

        return static_cast<uint16_t>(std::static_pointer_cast<MCMover>(target)->NetRosterIndex);
    }

    /// <summary>
    /// Writes <paramref name="chunks"/>, packed weapon fire chunks, at <paramref name="offset"/> of
    /// <paramref name="buffer"/> as 1998's messages carry them: a word each, all a chunk of a roster of 64 holds.
    /// </summary>
    void PutFireChunkWords(std::span<uint8_t> buffer, size_t offset, std::span<const uint64_t> chunks)
    {
        for (const uint64_t chunk : chunks)
        {
            Assert(chunk >> 32 == 0, 0, " a weapon fire chunk wider than a word in 1998's message ");
            Put(buffer, offset, static_cast<uint32_t>(chunk));
            offset += sizeof(uint32_t);
        }
    }

    /// <summary>
    /// Port-only (Redux HD): sends each of <paramref name="messages"/>, built apart, to the other games: to the group of
    /// all of them (<paramref name="guaranteed"/>), or broadcast.
    /// </summary>
    void SendEach(MCMultiPlayer& game, const std::vector<std::vector<uint8_t>>& messages, bool guaranteed)
    {
        for (const std::vector<uint8_t>& message : messages)
        {
            Assert(message.size() <= game.MsgBuffer.size(), static_cast<int32_t>(message.size()),
                   " SendEach: a message longer than the buffer ");
            std::ranges::copy(message, game.MsgBuffer.begin());

            if (guaranteed)
            {
                game.SessionManager->SendMessageToGroup(0, game.Outgoing(message.size()));
            }
            else
            {
                game.SessionManager->BroadcastMessage(game.Outgoing(message.size()));
            }
        }
    }

    /// <summary>
    /// Whether a thing not found this round (<paramref name="differs"/>) is asked for: on its second round running, the
    /// first perhaps a change still on its way. <paramref name="last"/> keeps whether it differed and isn't asked yet.
    /// </summary>
    template <class Flag> bool AskOnSecond(Flag& last, bool differs)
    {
        const bool ask = differs && last;
        last = differs && !ask;
        return ask;
    }

    /// <summary>A mover's byte in the start-scenario message: 1 when its pilot escapes by ejecting.</summary>
    uint8_t EscapeFlag(MCMover& mover)
    {
        std::shared_ptr<const MCMechWarrior> pilot = mover.GetPilot();
        Assert(pilot != nullptr, 0, " sendStartScenario: no pilot ");
        return pilot != nullptr && pilot->EscapesThruEjection != 0 ? 1 : 0;
    }

    /// <summary>An artillery chunk as the original's locals start (every field -1).</summary>
    MCArtilleryChunk EmptyArtilleryChunk()
    {
        MCArtilleryChunk chunk;
        chunk.CommanderId = -1;
        chunk.StrikeType = -1;
        chunk.CellRow = -1;
        chunk.CellCol = -1;
        chunk.Seconds = -1;
        chunk.Data = 0;
        return chunk;
    }
}

std::span<uint8_t> MCMultiPlayer::Outgoing(size_t size)
{
    uint16_t header = 0;
    std::memcpy(&header, MsgBuffer.data(), sizeof(header));
    const auto type = static_cast<MCMPMessageType>(header & FIMSG_TYPE_MASK);

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op mission's messages, and its start, name it.
    if ((MCCoopInMission(type) || type == MCMPMessageType::StartScenario) && MCCoopIds::InForce())
    {
        header = MCCoopTagged(header, CoopMission);
        std::memcpy(MsgBuffer.data(), &header, sizeof(header));
    }

    MCTelemetry::MessageOut(header & FIMSG_TYPE_MASK, size);
    return std::span(MsgBuffer).first(size);
}

uint32_t MCMultiPlayer::BuildChat(uint32_t toID, std::string_view text, MCChatKind kind)
{
    constexpr size_t textOffset = sizeof(MCMPChatMessage);
    text = text.substr(0, MsgBufferSize - textOffset - 1 - MCChatTrailerSize);
    StartGuaranteedMessage(MCMPMessageType::Chat);
    MsgBuffer[textOffset - 1] = toID == 0 ? 1 : 0;
    std::memcpy(MsgBuffer.data() + textOffset, text.data(), text.size());
    const size_t end = textOffset + text.size();
    MsgBuffer[end] = 0;
    // Port-only (Redux HD): the line's kind after its NUL (MCChatKind), which every receiver's text ends before.
    MsgBuffer[end + 1] = MCChatTrailerMark;
    MsgBuffer[end + 2] = static_cast<uint8_t>(kind);
    return static_cast<uint32_t>(end + 1 + MCChatTrailerSize);
}

void MCMultiPlayer::ShowBuiltChat(uint32_t size)
{
    ReceiveChat(SessionManager->MyPlayer()->Id, Built(size));
}

void MCMultiPlayer::ReceiveChat(uint32_t fromID, std::span<const uint8_t> message)
{
    Chat.HandleNetworkMessage(fromID, message);

    if (BattleOpen())
    {
        TacticalInterface()->NoteChatLine();
    }
    else if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
    {
        logistics->NoteChatLine();
    }
}

int8_t MCMultiPlayer::ChatTeam() const
{
    return SessionManager != nullptr && !TeamMates().empty() ? TeamOf(SessionManager->MyPlayerID) : MCRoomModel::NoTeam;
}

MCMultiPlayer::MCSent MCMultiPlayer::SayInChat(std::string_view line, bool toTeam)
{
    if (line.empty() || SessionManager == nullptr || SessionManager->MyPlayer() == nullptr ||
        (toTeam && ChatTeam() == MCRoomModel::NoTeam))
    {
        return MCSent::Nobody;
    }

    if (toTeam)
    {
        for (const uint32_t mate : TeamMates())
        {
            SessionManager->SendMessageToPlayerGuaranteed(mate, Outgoing(BuildChat(mate, line, MCChatKind::Said)),
                                                          true);
        }
    }
    else
    {
        SendChat(0, line, MCChatKind::Said);
    }

    Chat.ProcessChatString(SessionManager->MyPlayer()->Id, line,
                           toTeam ? MCLogChat::ToTeamColour : MCLogChat::ToAllColour, MCChatKind::Said);
    return toTeam ? MCSent::Team : MCSent::Everyone;
}

int32_t MCMultiPlayer::SendChat(uint32_t toID, std::string_view text, MCChatKind kind)
{
    if (SessionManager == nullptr)
    {
        return -1;
    }

    const uint32_t size = BuildChat(toID, text, kind);
    SessionManager->SendMessageToGroup(toID, Outgoing(size));

    if (HandleOwnMessages)
    {
        ShowBuiltChat(size);
    }

    return 0;
}

std::optional<uint64_t> MCMultiPlayer::ShowChat(std::string_view text, MCChatKind kind)
{
    if (SessionManager == nullptr || SessionManager->MyPlayer() == nullptr)
    {
        SDL_Log("MCMultiPlayer: chat line not shown, no session: %.*s", static_cast<int>(text.size()), text.data());
        return std::nullopt;
    }

    ShowBuiltChat(BuildChat(0, text, kind));
    return Chat.Lines.back().Id;
}

int32_t MCMultiPlayer::SendPlayerRules()
{
    // Port-only (Redux HD): the features after the rules, which an earlier server doesn't read.
    auto rules = StartGuaranteedMessage<MCMPPlayerRulesMessage>(MCMPMessageType::PlayerRules);
    rules.Value = static_cast<int32_t>(MCMatchRule::Said);
    rules.Features = MCOwnFeatures();
    PutMessage(rules);

    if (!IsServer)
    {
        SessionManager->SendMessageToServerGuaranteed(Outgoing(sizeof(MCMPPlayerRulesMessage)));
    }
    else
    {
        constexpr std::string_view own = "this game's own build";
        LearnRules(SessionManager->MyPlayer()->Id, MCMatchRule::Supported, own);
        LearnFeatures(SessionManager->MyPlayer()->Id, MCOwnFeatures(), own);
    }

    return 0;
}

uint32_t MCMultiPlayer::WantedRules() const
{
    return MCWantedRules(MatchOptions.Rules);
}

int32_t MCMultiPlayer::SendMatchRules()
{
    // Those the match options last played (else the server's own PREFS), as far as every player's build plays by them:
    // a build that said its rules only at check-in plays none that the host's screen didn't show.
    auto rules = StartGuaranteedMessage<MCMPLongMessage>(MCMPMessageType::MatchRules);
    rules.Value = static_cast<int32_t>(AgreedRules(Played.Rules.value_or(WantedRules())));
    PutMessage(rules);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPLongMessage)));
    MatchRules = static_cast<uint32_t>(rules.Value);
    return 0;
}

int32_t MCMultiPlayer::SendMatchOptions(uint32_t having)
{
    // What every player's build plays of the host's choices, so a build without the host's weather (one that never
    // said its rules, as the original's) keeps every player to the mission's own.
    Played = PlayedOptions();
    auto options = StartGuaranteedMessage<MCMPMatchFeaturesMessage>(MCMPMessageType::MatchOptions);
    options.Weather =
        Played.Weather.has_value() ? static_cast<int8_t>(*Played.Weather) : MCMPMatchOptionsMessage::MissionOwn;
    options.TimeOfDay =
        Played.TimeOfDay.has_value() ? static_cast<int8_t>(*Played.TimeOfDay) : MCMPMatchOptionsMessage::MissionOwn;
    options.Rules = Played.Rules.value_or(0);
    // Port-only (Redux HD): what the map needs, after the options, which an earlier build doesn't read.
    options.Features = Played.Features;
    PutMessage(options);

    if (having == 0)
    {
        SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPMatchFeaturesMessage)));
        return 0;
    }

    for (const uint32_t player : SessionManager->OtherIds())
    {
        if ((FeaturesOf(player) & having) == having)
        {
            SessionManager->SendMessageToPlayerGuaranteed(player, Outgoing(sizeof(MCMPMatchFeaturesMessage)), true);
        }
    }

    return 0;
}

void MCMultiPlayer::SendPlayersRules(bool starting)
{
    // Every field set: the buffer holds the last message's bytes past the header. Port-only (Redux HD): each player's
    // features after the rules, which an earlier build doesn't read.
    auto said = StartGuaranteedMessage<MCMPPlayersFeaturesMessage>(MCMPMessageType::PlayersRules);
    said.Count = 0;
    said.Players = {};
    said.Features = {};
    // Only the players in the session: PlayerRules keeps a player who left, and the message holds MaxLinkupPlayers, so a
    // room's comings and goings would cut the newest (the highest ids) off the end. A joiner is in the session as its
    // join is handled, and a leaver goes once its leave has been.
    std::map<uint32_t, uint32_t> players;

    for (const auto& [id, rules] : PlayerRules)
    {
        if (SessionManager->GetPlayer(id) != nullptr)
        {
            players[id] = rules;
        }
    }

    players[SessionManager->MyPlayer()->Id] = MCMatchRule::Said;
    // Port fix (Redux HD): a launcher's host says it takes no REMATCH for every player, its game ending after its results:
    // the menus' guests were offered one that never came. (A launcher's guest still says it: a host takes a guest that
    // doesn't for an older build's, and hosts no next session until someone chooses REMATCH.)
    uint32_t own = LaunchedFromLobby ? MCOwnFeatures() & ~MCMatchFeature::RematchAll : MCOwnFeatures();

    // Port-only (Redux HD): the room isn't kept with a starter whose game said nothing. Said in the host's own features,
    // not by listing that game as one with none: an earlier build takes any game listed for a Redux HD one.
    if (starting &&
        !std::ranges::all_of(SessionManager->OtherIds(), [this](uint32_t id) { return PlayerFeatures.contains(id); }))
    {
        own &= ~MCMatchFeature::KeepsRoom;
    }

    for (const auto& [id, rules] : players)
    {
        if (said.Count == said.Players.size())
        {
            break;
        }

        const auto features = PlayerFeatures.find(id);
        said.Features[said.Count] = id == SessionManager->MyPlayer()->Id ? own
                                    : features != PlayerFeatures.end()   ? features->second
                                                                         : 0;
        said.Players[said.Count++] = {.PlayerId = id, .Rules = rules};
    }

    PutMessage(said);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPPlayersFeaturesMessage)));

    // Port-only (Redux HD): the host goes by what it said, as its guests do.
    if (starting)
    {
        PlayerFeatures.clear();

        for (size_t at = 0; at < said.Count; ++at)
        {
            PlayerFeatures.insert_or_assign(uint32_t{said.Players[at].PlayerId}, said.Features[at]);
        }
    }
}

void MCMultiPlayer::UpdateMatchOptions()
{
    MCMatchOptions playing = IsHost ? PlayedOptions() : Played;

    if (playing != Played)
    {
        // Port-only (Redux HD): how a match tells of its ejections, and whether co-op's third lance is shared, are
        // nothing to an earlier game: when that alone changes, as one comes or goes, only the games that take it are
        // told, and the earlier ones hear what they did.
        const uint32_t changed =
            (playing.Features ^ Played.Features) & (MCMatchFeature::HitsInOrder | MCMatchFeature::CoopLances);
        playing.Features ^= changed;
        SendMatchOptions(playing == Played ? changed : 0);
    }
}

int32_t MCMultiPlayer::SendPlayerCheckIn()
{
    SendPlayerRules();
    auto checkIn = StartGuaranteedMessage<MCMPPlayerCheckInMessage>(MCMPMessageType::PlayerCheckIn);
    checkIn.CheckInId = static_cast<int8_t>(CheckInId);
    checkIn.HomeTeam = static_cast<int8_t>(HomeTeam);
    PutMessage(checkIn);

    if (!IsServer)
    {
        SessionManager->SendMessageToServerGuaranteed(Outgoing(sizeof(MCMPPlayerCheckInMessage)));
    }
    else
    {
        HandleAppPlayerCheckIn(SessionManager->MyPlayer()->Id, Built(sizeof(MCMPPlayerCheckInMessage)));
    }

    return 0;
}

int32_t MCMultiPlayer::SendPlayerSetup(uint32_t toID, uint32_t setupInnerSphereGroupID, uint32_t setupClanGroupID)
{
    auto setup = StartGuaranteedMessage<MCMPPlayerSetupMessage>(MCMPMessageType::PlayerSetup);
    setup.AllPlayerGroupID = AllPlayerGroupID;
    setup.ClanGroupID = setupClanGroupID;
    setup.InnerSphereGroupID = setupInnerSphereGroupID;
    PutMessage(setup);

    if (NumPlayers() > 1)
    {
        if (toID == 0)
        {
            SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPPlayerSetupMessage)));
        }
        else
        {
            SessionManager->SendMessageToPlayerGuaranteed(toID, Outgoing(sizeof(MCMPPlayerSetupMessage)), true);
        }
    }

    if (HandleOwnMessages)
    {
        HandleAppPlayerSetup(SessionManager->MyPlayer()->Id, MsgBuffer);
    }

    return 0;
}

int32_t MCMultiPlayer::SendReadyForBattle()
{
    auto ready = StartGuaranteedMessage<MCMPPlayerCheckInMessage>(MCMPMessageType::ReadyForBattle);
    ready.CheckInId = static_cast<int8_t>(CheckInId);
    ready.HomeTeam = static_cast<int8_t>(HomeTeam);
    PutMessage(ready);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPPlayerCheckInMessage)));
    HandleAppReadyForBattle(SessionManager->MyPlayer()->Id, Built(sizeof(MCMPPlayerCheckInMessage)));
    return 0;
}

int32_t MCMultiPlayer::SendPrepareScenario()
{
    CoopRoster = MCCoopSession::RosterNow();

    if (CoopRoster.has_value())
    {
        auto prepare = StartGuaranteedMessage<MCMPPrepareCoopMessage>(MCMPMessageType::PrepareScenario);
        prepare.Roster = *CoopRoster;
        PutMessage(prepare);
        SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPPrepareCoopMessage)));
    }
    else
    {
        StartGuaranteedMessage(MCMPMessageType::PrepareScenario);
        SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCFIGuaranteedMessageHeader)));
    }

    if (IsHost)
    {
        PlayerCheckedIn.fill(0);

        // Port fix: only a match's mission loaded is started (MCLogistics::HandlePrepareScenarioMessage).
        PrepareScenarioReceived = GlobalLog() == nullptr || GlobalLog()->HandlePrepareScenarioMessage();
    }

    return 0;
}

void MCMultiPlayer::SendPrepareScenarioAgain(uint32_t leaving)
{
    for (const std::shared_ptr<MCFidpPlayer>& player : SessionManager->OtherPlayers())
    {
        if (player->Id != leaving && (FeaturesOf(player->Id) & MCMatchFeature::TeamsBySlots) != 0)
        {
            StartGuaranteedMessage(MCMPMessageType::PrepareScenario);
            SessionManager->SendMessageToPlayerGuaranteed(player->Id, Outgoing(sizeof(MCFIGuaranteedMessageHeader)),
                                                          true);
        }
    }
}

int32_t MCMultiPlayer::SendStartScenario(std::span<const int32_t> playerValues, std::string_view missionName)
{
    // Port: the rules first, so that every player plays the scenario by them from its start.
    SendMatchRules();

    // Port-only (Redux HD): a co-op mission is the next one, its check from its start.
    if (MCCoopIds::InForce())
    {
        CoopMission = (CoopMission + 1) & MCCoopMissionBits;
        CoopCheck = {};
        CoopDropSent.reset();
    }

    constexpr size_t nameOffset = sizeof(MCMPStartScenarioMessage);
    auto start = StartGuaranteedMessage<MCMPStartScenarioMessage>(MCMPMessageType::StartScenario);
    const size_t numValues =
        std::min({static_cast<size_t>(std::max(NumPlayers(), 0)), playerValues.size(), start.PlayerValues.size()});

    for (size_t i = 0; i < numValues; i++)
    {
        start.PlayerValues[i] = playerValues[i];
    }

    for (int32_t i = 0; i < std::min(NumMovers, MaxMovers1998); i++)
    {
        start.MoverFlags[i] = EscapeFlag(*LockObject(MoverRoster[i]));
    }

    PutMessage(start);

    // Port-only (Redux HD): the flags of the movers past 1998's 24 (MCMatchFeature::ManyUnits, MoreUnits) follow the
    // name's end, all within what a message carries (the name cut to fit: 256 movers leave it 223 characters).
    const auto pastFlags = static_cast<size_t>(std::max(NumMovers - MaxMovers1998, 0));
    Assert(nameOffset + 1 + pastFlags <= MaxWireMessage, NumMovers, " sendStartScenario: too many movers' flags ");
    missionName = missionName.substr(0, std::min(missionName.size(), MaxWireMessage - nameOffset - 1 - pastFlags));
    std::memcpy(MsgBuffer.data() + nameOffset, missionName.data(), missionName.size());
    size_t size = nameOffset + missionName.size();
    MsgBuffer[size++] = 0;

    for (int32_t i = MaxMovers1998; i < NumMovers; i++)
    {
        MsgBuffer[size++] = EscapeFlag(*LockObject(MoverRoster[i]));
    }

    SessionManager->SendMessageToGroup(0, Outgoing(static_cast<uint32_t>(size)));

    if (HandleOwnMessages)
    {
        HandleAppStartScenario(SessionManager->MyPlayer()->Id, MsgBuffer);
    }

    PlayerCheckedIn.fill(0);
    return 0;
}

void MCMultiPlayer::SendCoopEffects()
{
    const std::vector<MCAblEffect> effects = MCAblEffects::TakeKept();

    if (!effects.empty())
    {
        SendEach(*this, MCCoopEffectsMessages(effects), true);
    }
}

std::vector<uint32_t> MCMultiPlayer::CoopUnitDigests()
{
    std::vector<uint32_t> digests;

    for (size_t i = 0; i < CoopUnitCount(); i++)
    {
        const std::optional<MCCoopUnitState> state = CoopUnitState(i);
        digests.push_back(state.has_value() ? MCCoopUnitDigest(*state) : 0);
    }

    return digests;
}

uint64_t MCMultiPlayer::CoopObjectivesDigest()
{
    std::vector<uint32_t> statuses;
    std::vector<uint32_t> types;

    if (Scenario() != nullptr)
    {
        const MCObjectiveList& objectives = Scenario()->Objectives;

        for (int32_t i = 0; i < objectives.Count(); i++)
        {
            statuses.push_back(objectives.Status(i));
            types.push_back(objectives.Type(i));
        }
    }

    return MCCoopObjectivesDigest(statuses, types);
}

void MCMultiPlayer::SendCoopDrop(int32_t tons, int32_t units, bool ready)
{
    if (CoopDropSent == std::tuple(tons, units, ready))
    {
        return;
    }

    CoopDropSent = std::tuple(tons, units, ready);
    auto drop = StartGuaranteedMessage<MCMPCoopDropMessage>(MCMPMessageType::CoopDrop);
    drop.Tons = tons;
    drop.Units = static_cast<uint8_t>(units);
    drop.Ready = ready ? 1 : 0;
    PutMessage(drop);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPCoopDropMessage)));
}

void MCMultiPlayer::SendCoopUnready(uint32_t to)
{
    PutMessage(StartGuaranteedMessage<MCMPLongMessage>(MCMPMessageType::CoopUnready));
    SessionManager->SendMessageToPlayerGuaranteed(to, Outgoing(sizeof(MCMPLongMessage)), true);
}

namespace
{
    /// <summary>Port-only (Redux HD): sends each of <paramref name="messages"/>, built apart, to the server (the room's host).</summary>
    void SendEachToServer(MCMultiPlayer& game, const std::vector<std::vector<uint8_t>>& messages)
    {
        for (const std::vector<uint8_t>& message : messages)
        {
            std::ranges::copy(message, game.MsgBuffer.begin());
            game.SessionManager->SendMessageToServerGuaranteed(game.Outgoing(message.size()));
        }
    }
}

void MCMultiPlayer::SendCoopSeat(const MCCoopSeatAsk& ask)
{
    SendEachToServer(*this, {MCCoopSeatMessage(ask)});
}

void MCMultiPlayer::SendCoopSeats(const MCCoopSeatTable& table)
{
    SendEach(*this, {MCCoopSeatsMessage(table)}, true);
}

void MCMultiPlayer::SendCoopSave(uint32_t to, const MCCoopImageHead& head, std::span<const uint8_t> save)
{
    SessionManager->SendInTurn(to, MCCoopImageMessages(MCMPMessageType::CoopSave, head, save));
}

bool MCMultiPlayer::CoopChangesTaken(bool taken) const
{
    return std::ranges::any_of(SessionManager->Players,
                               [this, taken](const std::shared_ptr<MCFidpPlayer>& other)
                               {
                                   return other != nullptr && other->Id != SessionManager->MyPlayerID &&
                                          ((FeaturesOf(other->Id) & MCMatchFeature::CoopChanges) != 0) == taken;
                               });
}

void MCMultiPlayer::SendCoopSeatState(const MCCoopImageHead& head, std::span<const uint8_t> image,
                                      std::span<const uint8_t> change)
{
    const std::vector<std::vector<uint8_t>> whole =
        image.empty() ? std::vector<std::vector<uint8_t>>{}
                      : MCCoopImageMessages(MCMPMessageType::CoopSeatState, head, image);
    const std::vector<std::vector<uint8_t>> changed =
        change.empty() ? std::vector<std::vector<uint8_t>>{}
                       : MCCoopImageMessages(MCMPMessageType::CoopSeatChange, head, change);

    for (const std::shared_ptr<MCFidpPlayer>& other : SessionManager->Players)
    {
        if (other != nullptr && other->Id != SessionManager->MyPlayerID)
        {
            const bool takesChanges = !changed.empty() && (FeaturesOf(other->Id) & MCMatchFeature::CoopChanges) != 0;
            SessionManager->SendInTurn(other->Id, takesChanges ? changed : whole);
        }
    }
}

void MCMultiPlayer::SendCoopOrder(const MCCoopOrder& order)
{
    SendEachToServer(*this, {MCCoopOrderMessage(order)});
}

void MCMultiPlayer::SendCoopTrade(MCCoopTradeAct act, const MCCoopTrade& trade, std::optional<uint32_t> to)
{
    const std::vector<uint8_t> message = MCCoopTradeMessage(act, trade);

    if (MCCoopTradeAsked(act))
    {
        SendEachToServer(*this, {message});
    }
    else if (to.has_value())
    {
        std::ranges::copy(message, MsgBuffer.begin());
        SessionManager->SendMessageToPlayerGuaranteed(*to, Outgoing(message.size()), true);
    }
    else
    {
        SendEach(*this, {message}, true);
    }
}

void MCMultiPlayer::SendCoopDigest()
{
    SendEach(*this, MCCoopDigestMessages(CoopObjectivesDigest(), CoopUnitDigests()), false);
}

void MCMultiPlayer::MatchCoopDigest()
{
    MCCoopCheck& check = CoopCheck;

    for (size_t i = 0; i < check.Matches.size(); i++)
    {
        if (check.Matches[i] == MCCoopMatch::Awaited)
        {
            const std::optional<MCCoopUnitState> state = CoopUnitState(i);
            const uint32_t own = state.has_value() ? MCCoopUnitDigest(*state) : 0;

            if (own == check.HostUnits[i])
            {
                check.Matches[i] = MCCoopMatch::Found;
            }
        }
    }

    if (check.HostObjectives.has_value() && !check.ObjectivesFound)
    {
        check.ObjectivesFound = *check.HostObjectives == CoopObjectivesDigest();
    }
}

void MCMultiPlayer::CheckCoopDrift()
{
    MCCoopCheck& check = CoopCheck;

    if (!check.RoundEnd.has_value())
    {
        return;
    }

    MatchCoopDigest();

    if (ScenarioTime < *check.RoundEnd)
    {
        return;
    }

    // The round's end: what wasn't found, in two rounds running, is asked for.
    MCCoopDriftReport report;
    check.DifferedLast.resize(check.Matches.size());

    for (size_t i = 0; i < check.Matches.size(); i++)
    {
        // A unit this round's digest didn't cover (its page lost) starts its two rounds again.
        if (check.Matches[i] == MCCoopMatch::None)
        {
            check.DifferedLast[i] = 0;
        }
        else if (AskOnSecond(check.DifferedLast[i], check.Matches[i] == MCCoopMatch::Awaited))
        {
            report.Units.push_back(static_cast<uint16_t>(i));

            if (const std::optional<MCCoopUnitState> state = CoopUnitState(i); state.has_value())
            {
                SDL_Log("MCMultiPlayer: co-op drift at %.1f s, here %s", ScenarioTime, MCCoopDescribe(*state).c_str());
            }
        }

        check.Matches[i] = MCCoopMatch::None;
    }

    if (check.HostObjectives.has_value())
    {
        report.Objectives = AskOnSecond(check.ObjectivesDifferedLast, !check.ObjectivesFound);
    }

    check.HostObjectives.reset();
    check.RoundEnd.reset();

    if (!report.Objectives && report.Units.empty())
    {
        return;
    }

    if (!check.Reported)
    {
        MCTelemetry::CoopDrift();
        check.Reported = true;
    }

    check.Asked += static_cast<uint32_t>(report.Units.size()) + (report.Objectives ? 1 : 0);
    SendCoopDrift(report);
}

void MCMultiPlayer::SendCoopDrift(const MCCoopDriftReport& report)
{
    for (const std::vector<uint8_t>& message : MCCoopDriftMessages(report))
    {
        std::ranges::copy(message, MsgBuffer.begin());
        SessionManager->SendMessageToServerGuaranteed(Outgoing(message.size()));
    }
}

void MCMultiPlayer::SendCoopUnits(std::optional<uint32_t> to, std::span<const uint16_t> indexes)
{
    // The hits it holds go first: the states carry them, so a guest that had them after would count them twice (6 Dec's
    // sweep: 3-5's end, a mech's last hits on a guest after the end's resend).
    SendHeldUpdates();
    std::vector<MCCoopUnitState> states;

    for (const uint16_t index : indexes)
    {
        if (std::optional<MCCoopUnitState> state = CoopUnitState(index); state.has_value())
        {
            states.push_back(std::move(*state));
        }
    }

    if (states.empty())
    {
        return;
    }

    if (!to.has_value())
    {
        SendEach(*this, MCCoopUnitMessages(states), true);
        return;
    }

    for (const std::vector<uint8_t>& message : MCCoopUnitMessages(states))
    {
        std::ranges::copy(message, MsgBuffer.begin());
        SessionManager->SendMessageToPlayerGuaranteed(*to, Outgoing(message.size()), true);
    }
}

void MCMultiPlayer::SendCoopChanges()
{
    std::vector<uint16_t> changed;
    CoopCheck.SentStatuses.resize(CoopUnitCount());

    for (size_t i = 0; i < CoopUnitCount(); i++)
    {
        const std::optional<MCCoopUnitState> state = CoopUnitState(i);

        if (!state.has_value())
        {
            continue;
        }

        const std::pair now(state->Status, CoopChangeOf(*state));

        if (std::exchange(CoopCheck.SentStatuses[i], now) != now)
        {
            changed.push_back(static_cast<uint16_t>(i));
        }
    }

    if (!changed.empty())
    {
        SendCoopUnits(std::nullopt, changed);
    }
}

int32_t MCMultiPlayer::SendEndScenario(int32_t result)
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op host's script effects of the end's frame
    // first (with the hits it holds, SendCoopUnits), so a guest ends on the same objectives, and every unit as it ends,
    // so its results (the pilots' fates, which each game works out from the hits it has, the last a moment before the
    // end) are the host's.
    if (MCCoopIds::InForce())
    {
        std::vector<uint16_t> everyUnit(CoopUnitCount());
        std::iota(everyUnit.begin(), everyUnit.end(), uint16_t{0});
        SendCoopUnits(std::nullopt, everyUnit);
        // (SPEC-coop.md, "After the mission"): the players who finish it, for its earnings and deal.
        MCCoopSession::MissionEnded();

        // Port-only (the 0.8.6 trial's review): its MechWarriors' gains and the seats' shares, given once now, so every
        // game's results show the host's.
        if (const std::optional<MCCoopResults> results = MCCoopSession::AwardExperience(static_cast<uint32_t>(result));
            results.has_value())
        {
            SendCoopResults(*results);
        }
    }
    else
    {
        // Port fix: a match's last hits, kills and critical hits, held for the next update, went after the end (or never),
        // when its guests' games take no more: the unit whose loss ended it stood whole in their results.
        SendHeldUpdates();
    }

    auto end = StartGuaranteedMessage<MCMPLongMessage>(MCMPMessageType::EndScenario);
    end.Value = result;
    PutMessage(end);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPLongMessage)));

    if (HandleOwnMessages)
    {
        HandleAppEndScenario(SessionManager->MyPlayer()->Id, MsgBuffer);
    }

    return 0;
}

void MCMultiPlayer::SendCoopResults(const MCCoopResults& results)
{
    SendEach(*this, {MCCoopResultsMessage(results)}, true);
}

void MCMultiPlayer::SendCoopSpoils(std::span<const MCCoopSpoil> spoils)
{
    SendEach(*this, {MCCoopSpoilsMessage(spoils)}, true);
}

void MCMultiPlayer::SendCoopPause(bool paused)
{
    auto pause = StartGuaranteedMessage<MCMPLongMessage>(MCMPMessageType::CoopPause);
    pause.Value = paused ? 1 : 0;
    PutMessage(pause);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPLongMessage)));
}

void MCMultiPlayer::SendCoopMark(const MCVector3D& spot)
{
    auto mark = StartGuaranteedMessage<MCMPCoopMarkMessage>(MCMPMessageType::CoopMark);
    mark.X = spot.X;
    mark.Y = spot.Y;
    PutMessage(mark);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPCoopMarkMessage)));
}

int32_t MCMultiPlayer::SendLights(int32_t checkInId, std::span<const std::shared_ptr<MCMover>> units, bool on)
{
    static_assert(MaxLightsParts == static_cast<size_t>(MaxLocalMovers));

    const auto send = [this, on](int32_t player, std::span<const std::shared_ptr<MCMover>> theirs)
    {
        // Every field set: the buffer holds the last message's bytes past the header.
        auto message = StartGuaranteedMessage<MCMPLightsMessage>(MCMPMessageType::Lights);
        message.CheckInId = static_cast<int8_t>(player);
        message.On = on ? 1 : 0;
        message.Count = 0;
        message.Parts = {};

        for (const std::shared_ptr<MCMover>& unit : theirs)
        {
            if (unit != nullptr && message.Count < message.Parts.size())
            {
                message.Parts[message.Count++] = static_cast<uint16_t>(unit->PartId);
            }
        }

        PutMessage(message);

        if (IsServer)
        {
            SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPLightsMessage)));
        }
        else
        {
            SessionManager->SendMessageToServerGuaranteed(Outgoing(sizeof(MCMPLightsMessage)));
        }
    };

    if (!IsServer)
    {
        send(checkInId, units);
        return 0;
    }

    // Port-only (Redux HD): the server's go to every game by the units' commanders, as every game takes a player's
    // lights only for its own: a player's LIGHTS turn the units handed to it too (network/MCMechHandover.h).
    std::map<int32_t, std::vector<std::shared_ptr<MCMover>>> byCommander;

    for (const std::shared_ptr<MCMover>& unit : units)
    {
        if (unit != nullptr)
        {
            byCommander[unit->GetCommanderId()].push_back(unit);
        }
    }

    for (const auto& [commander, theirs] : byCommander)
    {
        send(commander, theirs);
    }

    return 0;
}

int32_t MCMultiPlayer::SendPlayerOrder(MCTacticalOrder& order, bool queued, std::span<const int32_t> moverParts,
                                       std::span<const std::weak_ptr<MCMoverGroup>> groups, bool fromGroup)
{
    auto message = StartGuaranteedMessage<MCMPPlayerOrderMessage>(MCMPMessageType::PlayerOrder);
    message.CheckInId = static_cast<int8_t>(CheckInId);
    // Port-only (Redux HD): the units told, for the order's times.
    std::vector<MCOrderTimes::MCOrdered> ordered;

    // The client clears its own movers' order queues for a stop order; the server sends the orders themselves. The
    // cleared orders made on the way are the original's (each takes an order id of the pilot).
    for (const int32_t part : moverParts)
    {
        auto mover = std::static_pointer_cast<MCMover>(ObjectList()->FindObjectFromPart(part));

        if (mover == nullptr || mover == LockObject(order.Target))
        {
            continue;
        }

        order.SetGroupFlag(mover->NetPlayerId, true);

        if (!fromGroup)
        {
            MCTacticalOrder clearOrder;
            clearOrder.Reset();
            clearOrder.SetId(*mover->GetPilot());
            ordered.push_back({mover, clearOrder.Id});

            if (order.Code == MCTacticalOrderCode::Stop)
            {
                mover->GetPilot()->ClearTacOrderQueue();
            }
        }
    }

    // Port fix: zeros for an order to no point. The original left the last message's bytes (a chat's letters), and a
    // host that checks the way point of every order drops one they put off the map.
    const MCVector3D wayPoint = order.IsToPoint() ? order.GetWayPoint(0) : MCVector3D(0.0f, 0.0f, 0.0f);
    message.OrderParam1 = std::bit_cast<uint32_t>(wayPoint.X);
    message.OrderParam2 = std::bit_cast<uint32_t>(wayPoint.Y);

    order.Pack();
    message.PackedOrder = {order.Data[0], order.Data[1]};
    uint8_t flags = queued ? 1 : 0;

    if (fromGroup)
    {
        flags |= MCMPPlayerOrderMessage::FromGroup;
    }

    for (const std::weak_ptr<MCMoverGroup>& subject : groups)
    {
        const std::shared_ptr<MCMoverGroup> group = subject.lock();

        if (group == nullptr)
        {
            continue;
        }

        flags |= static_cast<uint8_t>(1 << (group->GetId() + 1));
        const std::vector<std::shared_ptr<MCMover>> groupMovers = group->GetMovers();
        const auto numGroupMovers = static_cast<int32_t>(groupMovers.size());

        for (int32_t j = 0; j < numGroupMovers && !fromGroup; j++)
        {
            MCTacticalOrder clearOrder;
            clearOrder.Reset();
            clearOrder.SetId(*groupMovers[j]->GetPilot());
            ordered.push_back({groupMovers[j], clearOrder.Id});

            if (order.Code == MCTacticalOrderCode::Stop)
            {
                groupMovers[j]->GetPilot()->ClearTacOrderQueue();
            }
        }
    }

    message.Flags = flags;
    PutMessage(message);
    SessionManager->SendMessageToServerGuaranteed(Outgoing(sizeof(MCMPPlayerOrderMessage)));

    if (order.IsMoveOrder())
    {
        OrderTimes.Given(ordered);
    }

    return 0;
}

int32_t MCMultiPlayer::SendPlayerMoverGroup(int32_t groupId, std::span<const std::shared_ptr<MCMover>> movers,
                                            int32_t pointIndex, MCLanceChange change)
{
    if (pointIndex >= static_cast<int32_t>(movers.size()) || pointIndex < 0)
    {
        return 0;
    }

    auto message = StartGuaranteedMessage<MCMPPlayerLanceMessage>(MCMPMessageType::PlayerMoverGroup);
    message.CheckInId = static_cast<int8_t>(CheckInId);
    message.GroupId = static_cast<int8_t>(groupId);
    uint16_t members = 0;

    for (const std::shared_ptr<MCMover>& mover : movers)
    {
        members |= static_cast<uint16_t>(1 << (mover->NetPlayerId & 0x1f));
    }

    message.Members = static_cast<uint16_t>(members << 4 | movers[pointIndex]->NetPlayerId);
    message.Change = change;
    PutMessage(message);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPPlayerLanceMessage)));
    return 0;
}

int32_t MCMultiPlayer::SendPlayerArtillery(int32_t strikeType, const MCVector3D& location, int32_t seconds)
{
    auto message = StartGuaranteedMessage<MCMPPlayerArtilleryMessage>(MCMPMessageType::PlayerArtillery);
    MCArtilleryChunk chunk = EmptyArtilleryChunk();
    chunk.Build(CheckInId, strikeType, location, seconds);
    chunk.Pack();
    MCArtilleryChunk check = EmptyArtilleryChunk();
    check.Data = chunk.Data;
    check.Unpack();

    if (chunk.EqualTo(check) == 0)
    {
        Fatal(0, " MultiPlayer.sendPlayerArtillery: Artillery chunks don't match ");
    }

    message.TargetX = location.X;
    message.TargetY = location.Y;
    message.ArtilleryData = chunk.Data;
    PutMessage(message);
    SessionManager->SendMessageToGroup(0, Outgoing(sizeof(MCMPPlayerArtilleryMessage)));
    return 0;
}

int32_t MCMultiPlayer::SendMoverUpdate()
{
    // Each mover's move chunk, each one's status chunk, each pilot's order id. Port-only (Redux HD): a match map's
    // computer unit its script hasn't brought into play yet (its Exists 0, objectCreate) has no place on the map: its
    // chunks stay empty, and the other games leave it be (HandOutMoverStates).
    std::vector<MCMoverState> movers(static_cast<size_t>(NumMovers));

    for (int32_t i = 0; i < NumMovers; i++)
    {
        const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[i]);
        Assert(mover != nullptr, 0, " SendMoverUpdate: No Mover ");

        if (mover->GetExists() != 0)
        {
            mover->BuildMoveChunk();
            movers[static_cast<size_t>(i)].Move = mover->GetMoveChunk().Data;
        }
    }

    for (int32_t i = 0; i < NumMovers; i++)
    {
        const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[i]);

        if (mover->GetExists() != 0)
        {
            mover->BuildStatusChunk();
            movers[static_cast<size_t>(i)].Status = mover->GetStatusChunk().Data;
        }
    }

    for (int32_t i = 0; i < NumMovers; i++)
    {
        // Port fix (OB-307): an order refused as it started sent once as the one running, when none runs since
        // (MCMechWarrior::RefusedTacOrderId), so its player's game takes it off its queue. OB-316 (fixed): and one over
        // before any update told of it (a stop, done as it's taken), which the original told as none.
        MCMechWarrior& pilot = *LockObject(MoverRoster[i])->GetPilot();
        const int32_t refused = std::exchange(pilot.RefusedTacOrderId, 0);
        // The untold one is always the later, and a guest's queue drops those before it.
        const int32_t ended = pilot.UntoldTacOrderId != 0 ? pilot.UntoldTacOrderId : refused;
        movers[static_cast<size_t>(i)].Order =
            static_cast<uint8_t>(pilot.CurTacOrder.Id != 0 ? pilot.CurTacOrder.Id : ended);

        // Port-only (Redux HD): this update tells it.
        if (pilot.HasOrderToTell())
        {
            pilot.UntoldTacOrderId = 0;
        }
    }

    // Port-only (Redux HD): a match with more movers than 1998's messages number sends them in wide messages, one with
    // more than ManyUnits' 64 in MoreUnits' (16-bit first movers).
    if (MCMatchHas(MCMatchFeature::MoreUnits) || MCMatchHas(MCMatchFeature::ManyUnits))
    {
        const MCMPMessageType type = MCMatchHas(MCMatchFeature::MoreUnits) ? MCMPMessageType::MoreUnitsMoverUpdate
                                                                           : MCMPMessageType::WideMoverUpdate;
        const std::vector<std::vector<uint8_t>> messages = MCWideMoverUpdates(MoverUpdateSequence, movers, type);
        SendEach(*this, messages, false);
        MoverUpdateSequence = static_cast<uint16_t>(MoverUpdateSequence + messages.size());
        return 0;
    }

    // The header word, the update's number, then the movers' chunks and order ids, each kind together.
    StartPlainMessage(MCMPMessageType::MoverUpdate);
    Put(MsgBuffer, 2, MoverUpdateSequence);
    MoverUpdateSequence++;
    const size_t statusOffset = 4 + movers.size() * 4;
    const size_t orderOffset = statusOffset + movers.size() * 4;

    for (size_t i = 0; i < movers.size(); i++)
    {
        Put(MsgBuffer, 4 + i * 4, movers[i].Move);
        Put(MsgBuffer, statusOffset + i * 4, movers[i].Status);
        MsgBuffer[orderOffset + i] = movers[i].Order;
    }

    const auto size = static_cast<uint32_t>(orderOffset + movers.size());
    Assert(size < MsgBufferSize, size, " sendMoverUpdate: msgSz too large! ");
    SessionManager->BroadcastMessage(Outgoing(size));
    return 0;
}

bool MCMultiPlayer::MoverCellsAwaited() const
{
    for (int32_t i = 0; i < NumMovers; i++)
    {
        const std::shared_ptr<MCMover> mover = RosterMover(i);
        const std::shared_ptr<MCMechWarrior> pilot = mover != nullptr ? mover->GetPilot() : nullptr;

        if (pilot != nullptr && (mover->GetMoveChunk().AwaitsMore(*pilot) || pilot->HasOrderToTell()))
        {
            return true;
        }
    }

    return false;
}

int32_t MCMultiPlayer::SendTurretUpdate()
{
    if (NumTurrets == 0)
    {
        return 0;
    }

    // Port-only (Redux HD): a match with more movers than ManyUnits' messages number names each turret's target in 16
    // bits, whatever its turrets.
    if (MCMatchHas(MCMatchFeature::MoreUnits))
    {
        std::vector<uint16_t> targets;
        targets.reserve(TurretRoster.size());

        for (const std::weak_ptr<MCTurret>& slot : TurretRoster)
        {
            const std::shared_ptr<MCTurret> turret = LockObject(slot);
            Assert(turret != nullptr, 0, " SendTurretUpdate: No Turret ");
            targets.push_back(TurretTargetIndex(*turret));
        }

        const std::vector<std::vector<uint8_t>> messages = MCMoreUnitsTurretUpdates(TurretUpdateSequence, targets);
        SendEach(*this, messages, false);
        TurretUpdateSequence = static_cast<uint16_t>(TurretUpdateSequence + messages.size());
        return 0;
    }

    // Port-only (Redux HD): a match with more turrets than 1998's messages number sends them in wide messages.
    if (MCMatchHas(MCMatchFeature::ManyTurrets))
    {
        std::vector<uint8_t> targets;
        targets.reserve(TurretRoster.size());

        for (const std::weak_ptr<MCTurret>& slot : TurretRoster)
        {
            const std::shared_ptr<MCTurret> turret = LockObject(slot);
            Assert(turret != nullptr, 0, " SendTurretUpdate: No Turret ");
            targets.push_back(TurretTargetByte(*turret));
        }

        const std::vector<std::vector<uint8_t>> messages = MCWideTurretUpdates(TurretUpdateSequence, targets);
        SendEach(*this, messages, false);
        TurretUpdateSequence = static_cast<uint16_t>(TurretUpdateSequence + messages.size());
        return 0;
    }

    StartPlainMessage(MCMPMessageType::TurretUpdate);
    Put(MsgBuffer, 2, TurretUpdateSequence);
    TurretUpdateSequence++;

    for (int32_t i = 0; i < NumTurrets; i++)
    {
        const std::shared_ptr<MCTurret> turret = LockObject(TurretRoster[static_cast<size_t>(i)]);
        Assert(turret != nullptr, 0, " SendTurretUpdate: No Turret ");
        MsgBuffer[4 + static_cast<size_t>(i)] = TurretTargetByte(*turret);
    }

    const auto size = static_cast<uint32_t>(NumTurrets + 4);
    Assert(size < MsgBufferSize, size, " sendTurretUpdate: msgSz too large! ");
    SessionManager->BroadcastMessage(Outgoing(size));
    return 0;
}

int32_t MCMultiPlayer::SendMoverWeaponFireUpdate()
{
    // The header, the first mover, the number of movers, each mover's chunk count, then the chunks: as many messages as
    // it takes, each holding at most 0x77 chunks. Port-only (Redux HD): a page of the roster's movers at a time, as many
    // as 1998's messages count; a roster of 24 or fewer is one page, 1998's message.
    constexpr size_t chunkOffset = 0x22;

    // Port-only (Redux HD): a match with more movers than ManyUnits' messages number sends each firing mover's chunks,
    // each with its target's index whole, under its 16-bit roster index.
    if (MCMatchHas(MCMatchFeature::MoreUnits))
    {
        std::vector<MCUnitFire> fire;

        for (int32_t i = 0; i < NumMovers; i++)
        {
            const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[i]);

            if (mover == nullptr || mover->NumWeaponFireChunks[0] == 0)
            {
                continue;
            }

            std::vector<uint64_t> chunks(static_cast<size_t>(mover->NumWeaponFireChunks[0]));

            chunks.resize(static_cast<size_t>(mover->GrabWeaponFireChunks(0, chunks)));
            fire.push_back({.Index = static_cast<uint16_t>(i), .Chunks = std::move(chunks)});
        }

        SendEach(*this, MCFireMessages(MCMPMessageType::MoreUnitsMoverFire, fire), true);
        return 0;
    }

    for (const MCMoverPage& page : MCMoverPages(NumMovers))
    {
        while (true)
        {
            StartGuaranteedMessage(MCMPMessageType::MoverWeaponFireUpdate);
            MsgBuffer[8] = static_cast<uint8_t>(page.First);
            MsgBuffer[9] = static_cast<uint8_t>(page.Count);
            std::fill_n(MsgBuffer.begin() + 10, page.Count, uint8_t{0});
            int32_t numChunks = 0;

            for (int32_t i = 0; i < page.Count; i++)
            {
                std::vector<uint64_t> chunks(static_cast<size_t>(MoverFireChunksPerMessage - numChunks));
                const int32_t grabbed = LockObject(MoverRoster[page.First + i])->GrabWeaponFireChunks(0, chunks);
                PutFireChunkWords(MsgBuffer, chunkOffset + static_cast<size_t>(numChunks) * sizeof(uint32_t),
                                  std::span(chunks).first(static_cast<size_t>(grabbed)));
                MsgBuffer[10 + static_cast<size_t>(i)] = static_cast<uint8_t>(grabbed);
                numChunks += grabbed;

                if (numChunks == MoverFireChunksPerMessage)
                {
                    break;
                }
            }

            if (numChunks < 1)
            {
                break;
            }

            const auto size = static_cast<uint32_t>(numChunks * 4 + chunkOffset);
            Assert(size < 0x200, size, " sendMoverWeaponFireUpdate: msgSz too large! ");
            SessionManager->SendMessageToGroup(0, Outgoing(size));
        }
    }

    return 0;
}

int32_t MCMultiPlayer::SendTurretWeaponFireUpdate()
{
    // Port-only (Redux HD): a match with more turrets than 1998's messages number sends them in wide messages; one with
    // more movers than ManyUnits' messages number in MoreUnits', each chunk with its target's index whole.
    if (MCMatchHas(MCMatchFeature::MoreUnits) || MCMatchHas(MCMatchFeature::ManyTurrets))
    {
        std::vector<MCUnitFire> fire;

        for (const std::weak_ptr<MCTurret>& slot : TurretRoster)
        {
            const std::shared_ptr<MCTurret> turret = LockObject(slot);

            if (!turret->WeaponFireChunks[0].empty())
            {
                fire.push_back(
                    {.Index = static_cast<uint16_t>(turret->NetRosterIndex), .Chunks = turret->WeaponFireChunks[0]});
                turret->ClearWeaponFireChunks(0);
            }
        }

        const MCMPMessageType type = MCMatchHas(MCMatchFeature::MoreUnits) ? MCMPMessageType::MoreUnitsTurretFire
                                                                           : MCMPMessageType::WideTurretFire;
        SendEach(*this, MCFireMessages(type, fire), true);
        return 0;
    }

    // The header, the number of firing turrets, a byte per turret (its roster index * 4 + its chunk count), the chunks.
    StartGuaranteedMessage(MCMPMessageType::TurretWeaponFireUpdate);
    const auto firing = std::span(TurretRoster).first(static_cast<size_t>(NumTurrets));
    const auto numFiring =
        static_cast<int32_t>(std::ranges::count_if(firing, [](const std::weak_ptr<MCTurret>& turret)
                                                   { return !LockObject(turret)->WeaponFireChunks[0].empty(); }));

    if (numFiring == 0)
    {
        return 0;
    }

    MsgBuffer[8] = static_cast<uint8_t>(numFiring);
    int32_t entry = 0;
    int32_t numChunks = 0;

    for (const std::weak_ptr<MCTurret>& slot : firing)
    {
        const std::shared_ptr<MCTurret> turret = LockObject(slot);

        if (turret->WeaponFireChunks[0].empty())
        {
            continue;
        }

        const size_t offset = static_cast<size_t>(numChunks * 4 + numFiring + 9);
        std::vector<uint64_t> chunks((MsgBufferSize - offset) / 4);
        const int32_t turretChunks = turret->GrabWeaponFireChunks(0, chunks);
        PutFireChunkWords(MsgBuffer, offset, std::span(chunks).first(static_cast<size_t>(turretChunks)));
        numChunks += turretChunks;
        MsgBuffer[9 + static_cast<size_t>(entry)] = static_cast<uint8_t>(turretChunks + turret->NetRosterIndex * 4);
        entry++;
        turret->ClearWeaponFireChunks(0);
    }

    if (numChunks > 0)
    {
        const auto size = static_cast<uint32_t>(entry + 9 + numChunks * 4);
        Assert(size < MsgBufferSize, size, " sendTurretWeaponFireUpdate: msgSz too large! ");
        SessionManager->SendMessageToGroup(0, Outgoing(size));
    }

    return 0;
}

int32_t MCMultiPlayer::SendMoverCriticalHitUpdate()
{
    // The header, the first mover, the number of movers, a critical-hit count and a radio count per mover (24 each),
    // then the bytes. Port-only (Redux HD): a page of the roster's movers to a message, as many as it counts; a roster
    // of 24 or fewer is one page, 1998's message.
    constexpr size_t radioCounts = 0x22;
    constexpr size_t chunkOffset = 0x3a;

    // Port-only (Redux HD): a match with more movers than ManyUnits' messages number sends each mover's bytes, if it has
    // any, under its 16-bit roster index.
    if (MCMatchHas(MCMatchFeature::MoreUnits))
    {
        std::vector<MCUnitCriticalHits> movers;

        for (int32_t i = 0; i < NumMovers; i++)
        {
            const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[i]);

            if (mover == nullptr || (mover->NumCriticalHitChunks[0] == 0 && mover->NumRadioChunks[0] == 0))
            {
                continue;
            }

            MCUnitCriticalHits hits{.Index = static_cast<uint16_t>(i),
                                    .CriticalHits = std::vector<uint8_t>(MCMover::MaxWeaponFireChunks),
                                    .Radio = std::vector<uint8_t>(MCMover::MaxRadioChunks)};
            hits.CriticalHits.resize(static_cast<size_t>(mover->GrabCriticalHitChunks(0, hits.CriticalHits)));
            hits.Radio.resize(static_cast<size_t>(mover->GrabRadioChunks(0, hits.Radio)));
            mover->ClearCriticalHitChunks(0);
            mover->ClearRadioChunks(0);

            if (!hits.CriticalHits.empty() || !hits.Radio.empty())
            {
                movers.push_back(std::move(hits));
            }
        }

        SendEach(*this, MCMoreUnitsCriticalHitMessages(movers), true);
        return 0;
    }

    for (const MCMoverPage& page : MCMoverPages(NumMovers))
    {
        StartGuaranteedMessage(MCMPMessageType::MoverCriticalHitUpdate);
        MsgBuffer[8] = static_cast<uint8_t>(page.First);
        MsgBuffer[9] = static_cast<uint8_t>(page.Count);
        int32_t numBytes = 0;

        for (int32_t i = 0; i < page.Count; i++)
        {
            const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[page.First + i]);
            const auto numCriticalHits = static_cast<uint32_t>(
                mover->GrabCriticalHitChunks(0, std::span(MsgBuffer).subspan(numBytes + chunkOffset)));
            MsgBuffer[10 + static_cast<size_t>(i)] = static_cast<uint8_t>(numCriticalHits);
            Assert(numCriticalHits < 0x81, numCriticalHits, " sendMoverCritHits: bad numCH ");
            const auto numRadio = static_cast<uint32_t>(
                mover->GrabRadioChunks(0, std::span(MsgBuffer).subspan(numBytes + numCriticalHits + chunkOffset)));
            MsgBuffer[radioCounts + static_cast<size_t>(i)] = static_cast<uint8_t>(numRadio);
            Assert(numRadio < 8, numRadio, " sendMoverCritHits: bad numRDO ");
            numBytes += static_cast<int32_t>(numCriticalHits + numRadio);
            mover->ClearCriticalHitChunks(0);
            mover->ClearRadioChunks(0);
        }

        if (numBytes > 0)
        {
            const auto size = static_cast<uint32_t>(numBytes + chunkOffset);
            Assert(size < MsgBufferSize, size, " sendMoverCriticalHitUpdate: msgSz too large! ");
            SessionManager->SendMessageToGroup(0, Outgoing(size));
        }
    }

    return 0;
}

int32_t MCMultiPlayer::SendWeaponHitUpdate()
{
    // The header, the number of chunks, the chunks: at most 0x7d to a message.
    while (!WeaponHitChunks.empty())
    {
        StartGuaranteedMessage(MCMPMessageType::WeaponHitUpdate);
        std::vector<uint32_t> chunks(std::min(WeaponHitChunks.size(), HitChunksPerMessage));
        const size_t numChunks = GrabWeaponHitChunks(chunks);
        MsgBuffer[8] = static_cast<uint8_t>(numChunks);
        std::memcpy(MsgBuffer.data() + 9, chunks.data(), numChunks * 4);
        const auto size = static_cast<uint32_t>(MsgBuffer[8] * 4 + 9);
        Assert(size < 0x200, size, " sendWeaponHitUpdate: msgSz too large! ");
        SessionManager->SendMessageToGroup(0, Outgoing(size));
    }

    return 0;
}

int32_t MCMultiPlayer::SendWorldStateUpdate()
{
    // The header, the number of chunks (a byte), a byte the receivers skip, the chunks: all the queued ones, in order.
    // Port fix: in pages of WorldStateChunksPerMessage, each a world-state update of its own, which every game (an older
    // build's, MCX.EXE's) reads as it always did. The original sent the whole queue in one update with its count in a
    // byte: past 125 chunks it outgrew the 0x200 bytes a message carries and lost its last chunks, and at 256 the count
    // wrapped and lost them all (only an assertion stood guard), so a busy battle's mines and script messages went
    // missing on the other games.
    if (WorldStateChunks.empty())
    {
        return 0;
    }

    for (size_t first = 0; first < WorldStateChunks.size(); first += WorldStateChunksPerMessage)
    {
        const size_t numChunks = std::min(WorldStateChunks.size() - first, WorldStateChunksPerMessage);
        StartGuaranteedMessage(MCMPMessageType::WorldStateUpdate);
        MsgBuffer[8] = static_cast<uint8_t>(numChunks);
        std::memcpy(MsgBuffer.data() + WorldStateChunkOffset, WorldStateChunks.data() + first,
                    numChunks * sizeof(uint32_t));
        SessionManager->SendMessageToGroup(
            0, Outgoing(static_cast<uint32_t>(WorldStateChunkOffset + numChunks * sizeof(uint32_t))));
    }

    WorldStateChunks.clear();
    WorldStateChunkTally.fill(0);

    if (const std::shared_ptr<MCAblRuntime> abl = AblRuntime())
    {
        abl->MissionScriptMessages.clear();
    }

    return 0;
}

int32_t MCMultiPlayer::SendFileInquiry(std::string_view fileName, std::optional<uint32_t> to)
{
    // Port-only (Redux HD): held while the map's hash is worked out over the frames that follow, from its parts kept while
    // their files are the same (network/MCGameDataHash.h), where the first of a run was hashed whole in this frame and a
    // later one went by the map's name, its files unchecked. The same map asked again meanwhile goes to the players of
    // both; another map takes its place (the room asks about that one now).
    if (HeldInquiry.has_value() && HeldInquiry->Job.MissionFile() == fileName)
    {
        if (!to.has_value())
        {
            HeldInquiry->To.reset();
        }
        else if (HeldInquiry->To.has_value())
        {
            HeldInquiry->To->insert(*to);
        }

        return 0;
    }

    if (HeldInquiry.has_value())
    {
        SDL_Log("Multiplayer: the inquiry about %s goes unsent: the game asks about %.*s now",
                HeldInquiry->Job.MissionFile().c_str(), static_cast<int>(fileName.size()), fileName.data());
    }

    HeldInquiry.emplace(MCHeldInquiry{.To = to.has_value() ? std::optional(std::set<uint32_t>{*to}) : std::nullopt,
                                      .Job = MCDataHashJob(fileName)});
    return 0;
}

void MCMultiPlayer::SendHeldInquiry(std::string_view fileName, const std::optional<std::set<uint32_t>>& to)
{
    // Made again for each send: a send writes its count and flags into the message.
    const auto inquiry = [this, fileName]
    {
        StartGuaranteedMessage(MCMPMessageType::FileInquiry);
        const std::string_view name = fileName.substr(0, MsgBufferSize - sizeof(MCFIGuaranteedMessageHeader) - 1);
        std::memcpy(MsgBuffer.data() + sizeof(MCFIGuaranteedMessageHeader), name.data(), name.size());
        MsgBuffer[sizeof(MCFIGuaranteedMessageHeader) + name.size()] = 0;
        return Outgoing(static_cast<uint32_t>(name.size() + sizeof(MCFIGuaranteedMessageHeader) + 1));
    };

    if (!to.has_value())
    {
        SessionManager->SendMessageToGroup(AllPlayerGroupID, inquiry());
        return;
    }

    // Port-only (Redux HD): a newcomer given the room alone is asked alone (MCRoomModel::GiveNewcomerTheRoom), unless it
    // has gone meanwhile.
    for (const uint32_t player : *to)
    {
        if (SessionManager->GetPlayer(player) == nullptr)
        {
            SDL_Log("Multiplayer: the inquiry about %.*s isn't sent to player %u: it has left",
                    static_cast<int>(fileName.size()), fileName.data(), player);
            continue;
        }

        SessionManager->SendMessageToPlayerGuaranteed(player, inquiry(), true);
    }
}

void MCMultiPlayer::SendWarmUpInquiry(uint32_t to)
{
    WarmUpsAsked.insert_or_assign(to, std::chrono::steady_clock::now());
    SendHeldInquiry(WarmUpMission, std::set<uint32_t>{to});
}

bool MCMultiPlayer::TakeWarmUpReport(uint32_t from, std::string_view fileName)
{
    const auto asked = WarmUpsAsked.find(from);

    if (asked == WarmUpsAsked.end() || !MCIEquals(fileName, WarmUpMission))
    {
        return false;
    }

    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - asked->second;
    WarmUpsAsked.erase(asked);

    // The host asked about the same map since: the answer is that inquiry's too (a game still working on a map's
    // report answers a second inquiry about it once). One about it still held goes out later, and is answered anew.
    const bool held = HeldInquiry.has_value() && MCIEquals(HeldInquiry->Job.MissionFile(), fileName);
    const bool askedSince = MCIEquals(AskedFile, fileName) && !held;
    SDL_Log("Multiplayer: player %u's answer to the warm-up inquiry came in %.0f ms%s", from, took.count(),
            askedSince ? ", and answers the host's inquiry about the same map" : "");
    return !askedSince;
}

void MCMultiPlayer::OweFileReport(uint32_t to, std::string_view fileName)
{
    // The same file's work goes on (a host showing its room again asks again); another's is dropped.
    if (OwedReport.has_value() && OwedReport->Job.MissionFile() == fileName)
    {
        OwedReport->To = to;
        return;
    }

    OwedReport.emplace(MCOwedReport{.To = to, .Job = MCDataHashJob(fileName)});
}

void MCMultiPlayer::SendFileReport(uint32_t to, std::string_view fileName, uint32_t value,
                                   const std::optional<MCDataAnswer>& answer)
{
    constexpr size_t nameOffset = sizeof(MCMPFileNameMessage);
    auto report = StartGuaranteedMessage<MCMPFileNameMessage>(MCMPMessageType::FileReport);
    report.Value = static_cast<int32_t>(value);
    PutMessage(report);
    const size_t length = std::min(fileName.size(), MsgBufferSize - nameOffset - 1);
    std::memcpy(MsgBuffer.data() + nameOffset, fileName.data(), length);
    MsgBuffer[nameOffset + length] = 0;
    size_t size = nameOffset + length + 1;

    if (answer.has_value() && DataHashVersionOf(to) == std::optional(MCDataHashVersion::V3))
    {
        const std::vector<uint8_t> bytes = MCDataAnswerBytes(*answer);

        // The hash alone when a longer name leaves no room: past a message's most, the answer would be cut.
        if (size + bytes.size() <= MaxWireMessage)
        {
            std::ranges::copy(bytes, MsgBuffer.begin() + static_cast<ptrdiff_t>(size));
            size += bytes.size();
        }
    }

    SessionManager->SendMessageToPlayerGuaranteed(to, Outgoing(static_cast<uint32_t>(size)), true);
}

bool MCMultiPlayer::HoldsShots() const
{
    if (!WeaponHitChunks.empty())
    {
        return true;
    }

    for (int32_t i = 0; i < NumMovers; i++)
    {
        const std::shared_ptr<MCMover> mover = RosterMover(i);

        if (mover != nullptr && (mover->NumWeaponFireChunks[0] > 0 || mover->NumCriticalHitChunks[0] > 0))
        {
            return true;
        }
    }

    for (int32_t i = 0; i < NumTurrets; i++)
    {
        const std::shared_ptr<MCTurret> turret = RosterTurret(i);

        if (turret != nullptr && !turret->WeaponFireChunks[0].empty())
        {
            return true;
        }
    }

    return false;
}

bool MCMultiPlayer::HoldsStrikes() const
{
    for (int8_t type = 0; type < MCWorldStateChunk::NumTypes; type++)
    {
        if (WorldStateChunkTally[static_cast<size_t>(type)] > 0 && MCWorldStateChunk::ArtilleryCommander(type) >= 0)
        {
            return true;
        }
    }

    return false;
}

void MCMultiPlayer::SendHeldUpdates()
{
    NextEarlyShotsTime = ScenarioTime + EarlyShotsSeconds;
    // Port-only (Redux HD): first, so a unit the script made is on the guests' maps before a strike or hit names it.
    SendCoopEffects();
    SendWorldStateUpdate();
    SendMoverWeaponFireUpdate();
    SendTurretWeaponFireUpdate();
    SendWeaponHitUpdate();
    SendMoverCriticalHitUpdate();
}

int32_t MCMultiPlayer::UpdateClients()
{
    if (!InMission)
    {
        return 0;
    }

    if (NextWorldStateUpdateTime < ScenarioTime)
    {
        SendHeldUpdates();
        NextWorldStateUpdateTime += WorldStateUpdateFrequency;

        if (MCCoopIds::InForce())
        {
            SendCoopChanges();
        }

        // Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): the co-op host's digest every few seconds, after
        // the hits it holds have gone, so that a guest's state comes to it.
        if (CoopCheck.NextDigestTime < ScenarioTime && MCCoopIds::InForce())
        {
            SendCoopDigest();
            CoopCheck.NextDigestTime = ScenarioTime + MCCoopDigestSeconds;
            // No shots or hits go early till the next update: a guest that took the digest and an early hit in one pass
            // had its unit past the state the digest tells of, and after two such asked again for one it had right.
            NextEarlyShotsTime = NextWorldStateUpdateTime;
        }
    }
    else if (NextEarlyShotsTime <= ScenarioTime && HoldsShots() &&
             SessionManager->MostUnverified() < EarlyShotsMostUnverified)
    {
        // Port-only (Redux HD): shots and hits go as they happen, with all else held, in the update's order. 1998's
        // waited for the update's time, so a guest saw a shot, and its damage, up to a third of a second later still.
        SendHeldUpdates();
    }

    // Port-only: never two closer together than the most often early ones go, however late the frame the last one went in.
    const bool moverUpdateMayGo = !LastMoverUpdateTime.has_value() ||
                                  ScenarioTime >= *LastMoverUpdateTime + MoverUpdateFrequency * EarlyMoverUpdateShare;

    if (moverUpdateMayGo && NextMoverUpdateTime < ScenarioTime)
    {
        SendMoverUpdate();
        LastMoverUpdateTime = ScenarioTime;
        NextMoverUpdateTime += MoverUpdateFrequency;
    }
    else if (moverUpdateMayGo && MoverCellsAwaited())
    {
        // OB-189 (fixed): a mover's next path or leg is planned, or its wait is over: its guests are sent it now. The
        // original sent it at the update's time, and a guest's mech walked to the end of the chunk before and stood there
        // till then, though the server's walked on. Port-only (Redux HD): and what came of a player's order, which 1998's
        // guests heard of at the update's time too, their units setting off that much later.
        SendMoverUpdate();
        LastMoverUpdateTime = ScenarioTime;
        NextMoverUpdateTime = ScenarioTime + MoverUpdateFrequency;
    }

    if (NextTurretUpdateTime < ScenarioTime)
    {
        SendTurretUpdate();
        NextTurretUpdateTime += TurretUpdateFrequency;
    }

    return 0;
}
