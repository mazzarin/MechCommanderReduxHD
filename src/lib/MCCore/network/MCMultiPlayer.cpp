#include "stdafx.h"
#include "main/MCMissionGlobals.h"
#include "logistics/MCMenuScreens.h"
#include "network/MCMultiPlayer.h"
#include "linkup/MCSessionManager.h"
#include "ui/MCRmlDialog.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCMechHandover.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCMcoSeats.h"
#include "network/MCNameFilter.h"
#include "network/MCRematch.h"
#include "network/MCRoomEnd.h"
#include "network/MCRemove.h"
#include "gui/MCUpdateDisplay.h"
#include "gui/MCGuiGlobals.h"
#include "lib/MCFatal.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCReleaseData.h"
#include "linkup/MCFidpGroup.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCFidpSession.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCChatView.h"
#include "logistics/MCMenuDialog.h"
#include "main/MCGameContext.h"
#include "main/MCGameStrings.h"
#include "main/MCTelemetry.h"
#include "main/MCLogistics.h"
#include "main/MCSystemConfig.h"
#include "mission/MCCoopIds.h"
#include "mission/MCCoopMission.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCControl.h"
#include "object/MCForces.h"
#include "object/MCGameObject.h"
#include "object/MCGroupMoves.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCTrainCar.h"
#include "object/MCTurret.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCFileSystem.h"
#include "sprite/MCMechStops.h"

// The multiplayer game's life, its rosters and chunk queues, its session, and the server hand-over. The sends are in
// MCMultiPlayerSend.cpp, the handlers of what arrives in MCMultiPlayerHandlers.cpp.

bool IsMPlayerGame = false;
int32_t BadSessionCounter = 0;
int32_t NumLanPlayers = 1;
MCNetProtocol LastConnectionType = MCNetProtocol::None;
float WarpFactor = 1.0f;

namespace
{
    /// <summary>MCMission::EndScenarioRequested's value for an end the network asks for (a quit's is -1).</summary>
    constexpr int32_t EndFromNetwork = 1;

    /// <summary>The game's string "%s has left the game.", and the longest it's read.</summary>
    constexpr uint32_t PlayerLeftString = 0x382;
    constexpr int PlayerLeftStringLength = 0xfe;

    /// <summary>
    /// Port-only (Redux HD): how long a battle has only just started for (<see cref="MCMultiPlayer::BattleJustStarted"/>): a
    /// host's computer gone without a word has its match taken over 33 seconds later at most, and the others come back.
    /// </summary>
    constexpr float JustStartedSeconds = 60.0f;

    /// <summary>What a co-op mission's leaver was to it, as the log names it (MCMultiPlayer::EndCoopMissionHostGone).</summary>
    constexpr std::string_view HostRole = "host";
    constexpr std::string_view ServerRole = "server";

    /// <summary>The names of the three groups the server makes.</summary>
    constexpr std::string_view AllPlayerGroupName = "AllPlayerGroup";
    constexpr std::string_view InnerSphereGroupName = "InnerSphereGroup";
    constexpr std::string_view ClanGroupName = "ClanGroup";

    /// <summary>
    /// Reads <paramref name="name"/> as the original's ReadId calls did: the value on success, 0 when the entry is
    /// missing, unchanged otherwise.
    /// </summary>
    /// <returns>Whether it was read.</returns>
    template <MCFitValue T> bool ReadEntry(MCFitIniFile& file, std::string_view name, T& value)
    {
        const MCFitResult<T> result = file.Read<T>(name);

        if (result.has_value())
        {
            value = *result;
            return true;
        }

        if (result.error() == MCFitError::VariableNotFound)
        {
            value = T{};
        }

        return false;
    }

    /// <summary>A unit's control (MCMover::SetControl): the server's own, or another game's (GetControlClass).</summary>
    constexpr uint32_t ServerControl = 2;
    constexpr uint32_t NetworkControl = 3;
    /// <summary>The control data MCMover::SetControl takes: a 'Mech's and a vehicle's by their own class, an Elemental's.</summary>
    constexpr uint32_t OwnControlData = 0xffffffff;
    constexpr uint32_t ElementalControlData = 3;

    /// <summary>
    /// A machine that just became the server takes over the movers: each gets the server's control (SetControl 2) and
    /// its pilot's current order is cleared. Its updates to the guests run from now (OB-194).
    /// </summary>
    /// <remarks>Inline in the original (SetServer and PlayerLeftGame).</remarks>
    void TakeOverMovers(MCMultiPlayer& multiPlayer)
    {
        // OB-194 (fixed): the original left a guest's update times as the match began them (0), and UpdateClients moves
        // each on by its interval once a frame, so a game that became the server sent every update it had never sent,
        // one a frame, until they caught up: ten minutes in, 1,800-3,000 of the movers' (3 to 5 a second), one each frame
        // for up to 12.5 s at 240 frames a second. Now the next of each goes at once and the rest at their intervals.
        multiPlayer.NextWorldStateUpdateTime = ScenarioTime;
        multiPlayer.NextMoverUpdateTime = ScenarioTime;
        multiPlayer.NextTurretUpdateTime = ScenarioTime;

        for (int32_t i = 0; i < multiPlayer.NumMovers; i++)
        {
            const std::shared_ptr<MCMover> mover = LockObject(multiPlayer.MoverRoster[i]);

            if (mover == nullptr)
            {
                continue;
            }

            // Port fix (Redux HD): an Elemental takes its own data alone: any other's ended the game below.
            const uint32_t data =
                mover->ObjectClass == MCObjectClass::Elemental ? ElementalControlData : OwnControlData;

            if (const int32_t result = mover->SetControl(ServerControl, data, -1); result != 0)
            {
                Fatal(result, " MPlayer.setServer: unable to set control ");
            }

            if (std::shared_ptr<MCMechWarrior> pilot = mover->GetPilot(); pilot != nullptr)
            {
                pilot->ClearCurTacOrder(0, 0);
                pilot->OrderState = MCOrderState::General;
            }

            // Port-only (Redux HD): who has ejected is told again: the last server's word of one may not have reached
            // every game before it went, and nothing else tells them. One that has it changes nothing.
            if (mover->EjectOrderGiven != 0 && MCMultiPlayer::HitsInOrder())
            {
                multiPlayer.AddEjectionChunk(*mover);
            }
        }
    }

    /// <summary>
    /// The session's players with a number, but for this machine's: those the match's rules go by (one without a number
    /// isn't in the room yet).
    /// </summary>
    std::vector<uint32_t> OtherPlayers(MCSessionManager& manager)
    {
        std::vector<uint32_t> players;

        for (const std::shared_ptr<MCFidpPlayer>& player : manager.OtherPlayers())
        {
            if (player->HasPlayerNumber)
            {
                players.push_back(player->Id);
            }
        }

        return players;
    }

    /// <summary>Whether player number <paramref name="player"/>'s commander fights for <paramref name="team"/>.</summary>
    bool CommandsFor(int32_t player, const MCTeam& team)
    {
        const std::shared_ptr<MCCommander> commander = CommanderById(player);
        return commander != nullptr && commander->GetTeam().get() == &team;
    }
}

std::shared_ptr<MCMultiPlayer> MultiPlayer()
{
    return MCGameContext::Current().MultiPlayer();
}

MCOptionalRef<MCLogChat> MenusChat()
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return game != nullptr && GlobalLog() != nullptr ? MCOptionalRef<MCLogChat>(game->Chat) : std::nullopt;
}

// ---- lifetime ------------------------------------------------------------------------------------------------------

MCMultiPlayer::MCMultiPlayer()
{
    if (GlobalLog() != nullptr)
    {
        GlobalLog()->CurrentMission = -1;
    }

    BadSessionCounter = 0;
    InitStartupParameters();
    IsMPlayerGame = false;
}

MCMultiPlayer::~MCMultiPlayer()
{
    // Port-only (co-op): the campaign a co-op game read goes with the game, as starting one let go of single player's
    // (RETURN TO GAME read "Original campaign" after a co-op game was left, the user's, 9 Dec).
    if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
    {
        logistics->CurrentMission = -1;
    }
}

int32_t MCMultiPlayer::Start()
{
    if (SessionManager == nullptr)
    {
        SessionManager = std::make_unique<MCSessionManager>(MultiPlayerAppGuid);
    }

    // The original also set the session manager's home directory (_getcwd) and installed empty file-sent and
    // file-received handlers; the port has no file transfers.
    SessionManager->ApplicationCallback = MultiPlayerApplicationCallback;
    SessionManager->SystemCallback = MultiPlayerSystemCallback;
    // Port: this game's rules go with its player as it joins, and as host it checks a joiner's at the door.
    SessionManager->PlayerData = MCOwnJoinCard();
    SessionManager->Admission = [](std::string_view joiner, std::span<const uint8_t> data,
                                   uint32_t ip) -> std::optional<std::string>
    {
        // Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): a removed player's computer kept out a while.
        if (std::optional<std::string> keptOut = MCRemove::AtDoor(ip); keptOut.has_value())
        {
            return keptOut;
        }

        // Port-only (Redux HD): one refused is named in the chat, though never a player of the session (whose names
        // MCFidpPlayer checks).
        const std::string name = MCNameFilter::PlayerName(joiner);
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        std::optional<std::string> refusal = game != nullptr ? game->AdmitJoiner(name, data) : std::nullopt;

        // Port-only (hotfix 0.8.1): a game MCO's relay carried is told why in MCO's room, where its player waits.
        if (refusal.has_value() && MCMcoSeats::JoinName(ip).has_value())
        {
            game->SayRefusedInMco(name, data);
        }

        return refusal;
    };

    // Port-only (Redux HD; SPEC-mco-hosting.md's "LET IN and the match"): MCO's players join under MCO's match's name.
    SessionManager->JoinName = MCMcoSeats::JoinName;

    MsgBuffer.fill(0);
    return 0;
}

void MCMultiPlayer::InitUpdateFrequencies()
{
    MoverUpdateFrequency = -1.0f;
    TurretUpdateFrequency = -1.0f;
    WorldStateUpdateFrequency = -1.0f;
    MCFitIniFile prefsFile;
    Assert(prefsFile.Open(MCFileSystem::SettingsToRead(PrefsFile)) == 0, 0, "Could not open prefs.cfg");

    if (prefsFile.SeekBlock("Multiplayer") == 0)
    {
        for (const auto& [name, frequency] : {std::pair{"MoverUpdateFrequency", &MoverUpdateFrequency},
                                              std::pair{"TurretUpdateFrequency", &TurretUpdateFrequency},
                                              std::pair{"WorldStateUpdateFrequency", &WorldStateUpdateFrequency}})
        {
            if (!ReadEntry(prefsFile, name, *frequency))
            {
                *frequency = -1.0f;
            }
        }
    }

    prefsFile.Close();

    // A period outside 0-5 seconds (or missing) takes the default: shorter ones over IPX or TCP/IP. Port-only (Redux HD):
    // a launcher's game's too. 1998 slowed a lobby's for its players' modems, so a hit in a launcher's host's match
    // showed up to 0.75 s late on the others' screens, and 0.33 s in one hosted from the menus.
    const bool fast = SessionManager->CurrentConnection == MCNetProtocol::Ipx ||
                      SessionManager->CurrentConnection == MCNetProtocol::TcpIp;
    auto settle = [](float& frequency, float fallback)
    {
        if (frequency < 0.0f || frequency > 5.0f)
        {
            frequency = fallback;
        }
    };

    settle(MoverUpdateFrequency, fast ? 0.2f : 0.33f);
    settle(WorldStateUpdateFrequency, fast ? 0.33f : 0.75f);
    settle(TurretUpdateFrequency, fast ? 0.5f : 1.0f);
    BroadcastFrequencies = {MoverUpdateFrequency, TurretUpdateFrequency, WorldStateUpdateFrequency};
}

int32_t MCMultiPlayer::StartScriptedGame(MCFitIniFile& file)
{
    Assert(ReadEntry(file, "Server", IsServer), 0, " could not find Multiplayer:Server ");

    if (!LaunchedFromLobby)
    {
        Assert(ReadEntry(file, "NumPlayers", NumLanPlayers), 0, " could not find Multiplayer:NumPlayers ");
    }

    if (!StartupPakFile.empty() || !ReadEntry(file, "CheckInId", CheckInId))
    {
        CheckInId = IsServer ? 0 : -1;
    }

    Assert(ReadEntry(file, "HomeTeam", HomeTeam), 0, " could not find Multiplayer:HomeTeam ");
    const uint32_t connectResult = SessionManager->SetupLobbyConnection(nullptr, nullptr);
    auto readFrequencies = [&]
    {
        Assert(ReadEntry(file, "MoverUpdateFrequency", MoverUpdateFrequency), 0,
               " could not find Multiplayer:MoverUpdateFrequency ");
        Assert(ReadEntry(file, "WorldStateUpdateFrequency", WorldStateUpdateFrequency), 0,
               " could not find Multiplayer:WorldStateUpdateFrequency ");
    };

    if (connectResult == 0)
    {
        IsServer = SessionManager->IsHost;

        if (IsServer)
        {
            PlayerCheckedIn[CheckInId] = static_cast<int32_t>(SessionManager->MyPlayer()->Id);
            SessionManager->CreateGroup(AllPlayerGroupID, AllPlayerGroupName, {}, 0);
            SessionManager->CreateGroup(InnerSphereGroupID, InnerSphereGroupName, {}, 0);
            SessionManager->CreateGroup(ClanGroupID, ClanGroupName, {}, 0);
            readFrequencies();
        }
    }
    else if (connectResult == DPERR_NOTLOBBIED)
    {
        if (IsServer)
        {
            readFrequencies();
        }

        uint32_t protocol = 0;
        Assert(ReadEntry(file, "Protocol", protocol), 0, " could not find protocol in Multiplayer info file");
        Assert(ReadEntry(file, "SessionName", SessionName), 0, " could not find Multiplayer:SessionName ");
        Assert(ReadEntry(file, "PlayerName", PlayerName), 0, " could not find Multiplayer:PlayerName ");
        Assert((SessionManager->AvailableProtocols & protocol) != 0, 0,
               "Connection protocol specified is not available");
        const int32_t result = SessionManager->SetCurrentConnection(static_cast<MCNetProtocol>(protocol));
        Assert(result == 0, 0, "Could not connect.");
    }

    return static_cast<int32_t>(connectResult);
}

int32_t MCMultiPlayer::NumPlayers() const
{
    if (LaunchedFromLobby)
    {
        return static_cast<int32_t>(SessionManager->GetPlayers(nullptr).size());
    }

    return NumLanPlayers;
}

int32_t MCMultiPlayer::SetupLobbyGame()
{
    // Port-only (Redux HD): a guest's start again into its room says the player it was there, for this join alone.
    SessionManager->PlayerData = MCOwnJoinCard(std::exchange(LobbyLaunchArgs.WasPlayer, 0));
    const uint32_t result = SessionManager->SetupLobbyConnection(ShowConnectStatus, DestroyConnectStatusWindow);
    SessionManager->PlayerData = MCOwnJoinCard();

    if (result == 0)
    {
        StartLobbyGame();

        if (LobbyLaunchArgs.Rejoin)
        {
            MCLobbyUpdate::BackInRoom();
        }
    }

    return static_cast<int32_t>(result);
}

void MCMultiPlayer::StartLobbyGame()
{
    IsMPlayerGame = true;
    IsServer = SessionManager->IsHost;
    IsHost = IsServer;

    if (SessionManager->MyPlayer() != nullptr)
    {
        if (IsServer)
        {
            ServerID = SessionManager->MyPlayer()->Id;
            HostID = ServerID;
        }
        else
        {
            ServerID = SessionManager->ServerID;
        }
    }

    if (SessionManager->CurrentConnection != MCNetProtocol::Lobby)
    {
        NumLanPlayers = static_cast<int32_t>(SessionManager->GetPlayers(nullptr).size());
    }

    if (IsServer)
    {
        SessionManager->CreateGroup(AllPlayerGroupID, AllPlayerGroupName, {}, 0);
        SessionManager->CreateGroup(InnerSphereGroupID, InnerSphereGroupName, {}, 0);
        SessionManager->CreateGroup(ClanGroupID, ClanGroupName, {}, 0);

        if (HomeTeam == 0)
        {
            SessionManager->AddPlayerToGroup(InnerSphereGroupID, 0);
            HomeTeamGroupID = InnerSphereGroupID;
            EnemyTeamGroupID = ClanGroupID;
        }
        else if (HomeTeam == 1)
        {
            SessionManager->AddPlayerToGroup(ClanGroupID, 0);
            HomeTeamGroupID = ClanGroupID;
            EnemyTeamGroupID = InnerSphereGroupID;
        }

        if (CheckInId == -1)
        {
            CheckInId = 0;
        }

        InitUpdateFrequencies();
        HandleOwnMessages = true;
        SendPlayerSetup(0, InnerSphereGroupID, ClanGroupID);
        HandleOwnMessages = false;
    }
}

// ---- rosters -------------------------------------------------------------------------------------------------------

void MCMultiPlayer::AddToLocalMovers(std::shared_ptr<MCMover> mover)
{
    if (NumLocalMovers == MaxLocalMovers)
    {
        Fatal(0, " Too many local movers for network ");
    }

    LocalMovers[NumLocalMovers] = mover;
    mover->NetPlayerId = NumLocalMovers;
    NumLocalMovers++;
}

int32_t MCMultiPlayer::RosterLimit()
{
    if (MCMatchHas(MCMatchFeature::MoreUnits))
    {
        return MaxMovers;
    }

    return MCMatchHas(MCMatchFeature::ManyUnits) ? MaxManyMovers : MaxMovers1998;
}

void MCMultiPlayer::AddToMoverRoster(std::shared_ptr<MCMover> mover)
{
    // Port-only (Redux HD): as many as the match's messages number.
    if (const int32_t limit = RosterLimit(); NumMovers == limit)
    {
        Fatal(NumMovers, limit == MaxMovers ? " Too many movers for a match: a map holds 256 units at most "
                         : limit == MaxManyMovers
                             ? " Too many movers for multiplay: a map with more than 64 needs MoreUnits "
                             : " Too many movers for multiplay: a map with more than 24 needs ManyUnits ");
    }

    MoverRoster[NumMovers] = mover;
    mover->NetRosterIndex = NumMovers;
    NumMovers++;
}

void MCMultiPlayer::AddToPlayerMoverRoster(int32_t playerNumber, std::shared_ptr<MCMover> mover)
{
    std::array<std::weak_ptr<MCMover>, MaxLocalMovers>& roster = PlayerMoverRoster[playerNumber];
    const auto free =
        std::ranges::find_if(roster, [](const std::weak_ptr<MCMover>& slot) { return LockObject(slot) == nullptr; });
    Assert(free != roster.end(), 0, " MultiPlayer.addToPlayerMoverRoster: Too many local movers ");

    if (free != roster.end())
    {
        *free = mover;
    }
}

void MCMultiPlayer::AddToTurretRoster(std::shared_ptr<MCTurret> turret)
{
    // Port-only (Redux HD): as many as the match's turret messages number.
    const bool wide = MCMatchHas(MCMatchFeature::ManyTurrets);

    if (NumTurrets == (wide ? MaxWideTurrets : MaxTurrets1998))
    {
        Fatal(NumTurrets,
              wide ? " Too many turrets for the wide turret messages " : " Too many turrets for multiplay ");
    }

    TurretRoster.push_back(turret);
    turret->NetRosterIndex = NumTurrets;
    NumTurrets++;
}

std::shared_ptr<MCMover> MCMultiPlayer::RosterMover(int32_t index) const
{
    return index >= 0 && index < NumMovers ? LockObject(MoverRoster[static_cast<size_t>(index)]) : nullptr;
}

std::shared_ptr<MCTurret> MCMultiPlayer::RosterTurret(int32_t index) const
{
    return index >= 0 && index < NumTurrets ? LockObject(TurretRoster[static_cast<size_t>(index)]) : nullptr;
}

void MCMultiPlayer::AddToCoopCars(std::shared_ptr<MCTrainCar> car)
{
    CoopCars.push_back(std::move(car));
}

size_t MCMultiPlayer::CoopUnitCount() const
{
    return static_cast<size_t>(std::max(NumMovers, 0)) + CoopCars.size();
}

std::optional<MCCoopUnitState> MCMultiPlayer::CoopUnitState(size_t index)
{
    const auto movers = static_cast<size_t>(std::max(NumMovers, 0));

    if (index >= CoopUnitCount())
    {
        return std::nullopt;
    }

    if (index < movers)
    {
        const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[index]);
        return mover != nullptr ? std::optional(MCCoopStateOf(*mover, static_cast<uint16_t>(index))) : std::nullopt;
    }

    const std::shared_ptr<MCTrainCar> car = LockObject(CoopCars[index - movers]);
    return car != nullptr ? std::optional(MCCoopStateOf(*car, static_cast<uint16_t>(index))) : std::nullopt;
}

std::expected<void, std::string> MCMultiPlayer::SetCoopUnitState(const MCCoopUnitState& state)
{
    const auto movers = static_cast<size_t>(std::max(NumMovers, 0));
    const size_t index = state.Index;
    // A unit that couldn't take it: its kind and part, and the state.
    const auto taken = [&state](bool set, std::string_view kind, int32_t part) -> std::expected<void, std::string>
    {
        if (set)
        {
            return {};
        }

        return std::unexpected(std::format("{} {}, which can't take it ({})", kind, part, MCCoopDescribe(state)));
    };

    if (index >= CoopUnitCount())
    {
        return std::unexpected(std::format("unit {}, not this game's", index));
    }

    if (index < movers)
    {
        const std::shared_ptr<MCMover> mover = LockObject(MoverRoster[index]);

        if (mover == nullptr)
        {
            return std::unexpected(std::format("unit {}, gone", index));
        }

        return taken(MCCoopSetState(*mover, state), "part", static_cast<int32_t>(mover->PartId));
    }

    const std::shared_ptr<MCTrainCar> car = LockObject(CoopCars[index - movers]);

    if (car == nullptr)
    {
        return std::unexpected(std::format("unit {}, gone", index));
    }

    return taken(MCCoopSetState(*car, state), "train car", static_cast<int32_t>(car->PartId));
}

// ---- chunk queues --------------------------------------------------------------------------------------------------

int32_t MCMultiPlayer::AddWorldStateChunk(MCWorldStateChunk& chunk)
{
    chunk.Pack();
    MCWorldStateChunk check;
    check.Data = chunk.Data;
    check.Unpack();

    // Port fix (Redux HD): a value past its bits (a script's message, a strike off the map's edge) is left out: one event
    // the others don't see. The original ended the host's game, and with it everyone's.
    if (!chunk.EqualTo(check))
    {
        SDL_Log("MCMultiPlayer: a world event of type %d left out: its values (%d, %d) don't fit its message",
                chunk.Type, chunk.Param1, chunk.Param2);
        return static_cast<int32_t>(WorldStateChunks.size());
    }

    WorldStateChunkTally[chunk.Type]++;
    WorldStateChunks.push_back(chunk.Data);
    return static_cast<int32_t>(WorldStateChunks.size());
}

int32_t MCMultiPlayer::AddMissionScriptMessageChunk(int32_t message, int32_t value)
{
    MCWorldStateChunk chunk;
    chunk.BuildMissionScriptMessage(message, value);
    return AddWorldStateChunk(chunk);
}

int32_t MCMultiPlayer::AddArtilleryChunk(int32_t commanderId, int32_t strikeType, const MCVector3D& location,
                                         int32_t seconds)
{
    MCWorldStateChunk chunk;
    chunk.BuildArtillery(commanderId, strikeType, location, seconds);
    return AddWorldStateChunk(chunk);
}

int32_t MCMultiPlayer::AddMineChunk(int32_t tileRow, int32_t tileCol, int32_t teamId, int32_t mineState,
                                    int32_t explosionType)
{
    MCWorldStateChunk chunk;
    chunk.BuildMine(tileRow, tileCol, teamId, mineState, explosionType);
    return AddWorldStateChunk(chunk);
}

int32_t MCMultiPlayer::AddLightOnFireChunk(MCGameObject& object, int32_t seconds)
{
    MCWorldStateChunk chunk;

    if (object.GetObjectType() != nullptr)
    {
        switch (object.ObjectClass)
        {
            case MCObjectClass::Building:
            case MCObjectClass::Tree:
            case MCObjectClass::MiscTerrainObject:
            case MCObjectClass::TreeBuilding:
            {
                chunk.BuildTerrainFire(object, seconds);
                break;
            }

            default:
            {
                Fatal(0, " MultiPlayer.addLightOnFireChunk: bad fire victim ");
            }
        }
    }

    // A victim without a type queues the empty chunk (a mine at cell -1, -1).
    return AddWorldStateChunk(chunk);
}

int32_t MCMultiPlayer::AddPilotKillStat(MCMover& mover, int32_t killType)
{
    MCWorldStateChunk chunk;
    chunk.BuildPilotKillStat(mover.NetRosterIndex, killType, NumMovers);
    return AddWorldStateChunk(chunk);
}

int32_t MCMultiPlayer::AddWeaponHitChunk(MCWeaponHitChunk& chunk)
{
    chunk.Pack();
    MCWeaponHitChunk check = EmptyWeaponHitChunk();
    check.Data = chunk.Data;
    check.Unpack();

    // Port fix (Redux HD): as a world event's (AddWorldStateChunk): the hit is left out, the match goes on.
    if (chunk.EqualTo(check) == 0)
    {
        SDL_Log("MCMultiPlayer: a hit of %.2f on target %d (type %d) left out: it doesn't fit its message",
                chunk.Damage, chunk.TargetId, chunk.TargetType);
        return static_cast<int32_t>(WeaponHitChunks.size());
    }

    WeaponHitChunks.push_back(chunk.Data);
    return static_cast<int32_t>(WeaponHitChunks.size());
}

int32_t MCMultiPlayer::AddWeaponHitChunk(MCGameObject& target, MCWeaponShotInfo& shotInfo, int hitFlag)
{
    MCWeaponHitChunk chunk = EmptyWeaponHitChunk();
    chunk.Build(target, shotInfo, hitFlag);
    return AddWeaponHitChunk(chunk);
}

int32_t MCMultiPlayer::AddCriticalHitChunk(MCMover& mover, int32_t bodyLocation, int32_t criticalSpace)
{
    MCWeaponHitChunk chunk = EmptyWeaponHitChunk();
    chunk.BuildCriticalHit(mover.NetRosterIndex, bodyLocation, criticalSpace);
    return AddWeaponHitChunk(chunk);
}

int32_t MCMultiPlayer::AddEjectionChunk(MCMover& mover)
{
    MCWeaponHitChunk chunk = EmptyWeaponHitChunk();
    chunk.BuildEjection(mover.NetRosterIndex);
    return AddWeaponHitChunk(chunk);
}

bool MCMultiPlayer::HitsInOrder()
{
    return MCCoopIds::InForce() || MCMatchHas(MCMatchFeature::HitsInOrder);
}

size_t MCMultiPlayer::GrabWeaponHitChunks(std::span<uint32_t> chunks)
{
    const size_t count = std::min(chunks.size(), WeaponHitChunks.size());
    std::copy_n(WeaponHitChunks.begin(), count, chunks.begin());
    WeaponHitChunks.erase(WeaponHitChunks.begin(), WeaponHitChunks.begin() + static_cast<ptrdiff_t>(count));
    return count;
}

// ---- the session ---------------------------------------------------------------------------------------------------

int32_t MCMultiPlayer::ConnectIpx() const
{
    if (SessionManager == nullptr)
    {
        return -1;
    }

    SessionManager->SetCurrentConnection(MCNetProtocol::Ipx);
    return 0;
}

int32_t MCMultiPlayer::CreateSession(int32_t maxPlayers)
{
    return CreateSession(std::string(SessionName), std::string(PlayerName), maxPlayers);
}

int32_t MCMultiPlayer::CreateSession(std::string_view sessionName, std::string_view playerName, int32_t maxPlayers)
{
    if (SessionManager == nullptr)
    {
        return -1;
    }

    MCFidpSession session(MultiPlayerAppGuid);
    session.SetName(sessionName);
    session.SessionDesc.dwMaxPlayers = static_cast<uint32_t>(maxPlayers);

    if (SessionManager->HostSession(session, playerName) != 0)
    {
        return -1;
    }

    IsServer = true;
    IsHost = true;
    ServerID = SessionManager->MyPlayer()->Id;
    HostID = ServerID;
    // Port-only (Redux HD): a room hosted afresh takes the starting values of the first map it loads, whichever map the
    // last room had (a rematch's room says its map's were taken: MCRoomEnd's OpenAgain).
    MapOptionsFrom.clear();
    SessionManager->CreateGroup(AllPlayerGroupID, AllPlayerGroupName, {}, 0);
    SessionManager->CreateGroup(InnerSphereGroupID, InnerSphereGroupName, {}, 0);
    SessionManager->CreateGroup(ClanGroupID, ClanGroupName, {}, 0);

    if (HomeTeam == 0)
    {
        SessionManager->AddPlayerToGroup(InnerSphereGroupID, 0);
        HomeTeamGroupID = InnerSphereGroupID;
        EnemyTeamGroupID = ClanGroupID;
    }
    else if (HomeTeam == 1)
    {
        SessionManager->AddPlayerToGroup(ClanGroupID, 0);
        HomeTeamGroupID = ClanGroupID;
        EnemyTeamGroupID = InnerSphereGroupID;
    }

    if (CheckInId == -1)
    {
        CheckInId = 0;
    }

    InitUpdateFrequencies();
    return 0;
}

int32_t MCMultiPlayer::JoinSession()
{
    return JoinSession(std::string(SessionName), std::string(PlayerName));
}

int32_t MCMultiPlayer::JoinSession(std::string_view sessionName, std::string_view playerName)
{
    if (SessionManager == nullptr)
    {
        return -1;
    }

    const std::optional<std::vector<std::shared_ptr<MCFidpSession>>> sessions = SessionManager->GetSessions();

    if (!sessions.has_value() || sessions->empty())
    {
        return -1;
    }

    for (const auto& session : *sessions)
    {
        if (session->Name == sessionName)
        {
            if (SessionManager->JoinSession(session->SessionDesc.guidInstance, playerName) != 0)
            {
                return -2;
            }

            ServerID = SessionManager->ServerID;
            return 0;
        }
    }

    return -1;
}

int32_t MCMultiPlayer::ProcessReceiveList()
{
    Assert(SessionManager != nullptr, 0);
    // Port-only (Redux HD): the units' first steps of this frame, before the host's next updates (network/MCOrderTimes.h).
    OrderTimes.Look();
    SessionManager->ProcessMessages();

    // Port-only (Redux HD): another player's game has this host's room, which goes on there: this one leaves, for the
    // games, its own session over for whoever is still in it. Two hosts would each wait for the other's players. The
    // room's next session under the results too (SPEC-rematch.md), the match's mission still this game's.
    if (((!InMission && !PrepareScenarioReceived) || MCRoomEnd::InNextSession()) && SessionManager->RoomTaken())
    {
        SDL_Log("Multiplayer: this room's place on the games service has gone, to another player's game or for good; "
                "leaving it");
        SessionManager->HandsOn = false;

        if (!MCRoomEnd::LeaveRoomSaying(MCRoomEnd::RoomTakenText))
        {
            HandleLocalPlayerRemoved();
        }

        return 0;
    }

    // Port fix (Redux HD): not while its results are up, where the players of a rematch's next session have only their own
    // games' word for their teams till its room opens.
    if (Match.HasTeams() || MCMenuScreens::Top() == MCMenuScreens::Room())
    {
        PutOnTeams();
    }

    if (PrepareWaits && IsHost && SessionManager->MyPlayer() != nullptr)
    {
        PrepareOnceReady();
    }

    // Port-only (Redux HD): this game's hashing, a share of the frame (MCDataHashSlice: a whole read of the shared data
    // took 60-110 ms in one frame): the inquiry held, sent once its hash is worked out, then the report owed, sent so.
    using Clock = std::chrono::steady_clock;
    const Clock::time_point now = Clock::now();
    const Clock::duration frame = LastReceived.has_value() ? now - *LastReceived : Clock::duration::zero();
    LastReceived = now;
    const Clock::time_point until = now + MCDataHashSlice(frame);
    const auto left = [until] { return std::max(Clock::duration::zero(), until - Clock::now()); };

    // Port-only (Redux HD): every match's part first, so a check, held or owed, reads its map's files alone.
    if (!SharedWarmedUp)
    {
        if (!SharedWarmUp.has_value())
        {
            SharedWarmUp.emplace();
        }

        if (!SharedWarmUp->Step(left()))
        {
            return 0;
        }

        SharedWarmUp.reset();
        SharedWarmedUp = true;
    }

    if (HeldInquiry.has_value() && ++HeldInquiry->Pumps >= MCHeldInquiry::LeastPumps)
    {
        if (const std::optional<MCDataHashes> hash = HeldInquiry->Job.Step(left()); hash.has_value())
        {
            const MCHeldInquiry held = std::move(*HeldInquiry);
            HeldInquiry.reset();
            AskedFileHash = *hash;
            AskedFile = held.Job.MissionFile();
            AskedFileData = held.Job.Said();
            SendHeldInquiry(held.Job.MissionFile(), held.To);
        }
    }

    if (OwedReport.has_value())
    {
        if (const std::optional<MCDataHashes> value = OwedReport->Job.Step(left()); value.has_value())
        {
            const MCOwedReport owed = std::move(*OwedReport);
            OwedReport.reset();
            // Port-only (Redux HD): at the version the host compares with, as its rules say once the report is worked
            // out (an earlier Redux HD host's is version 2; a host that says neither reads none, and gets version 2).
            const MCDataHashVersion version = ReportVersionFor(owed.To);
            SDL_Log("Multiplayer: the report on %s to player %u is the data's hash at version %s: %08x",
                    owed.Job.MissionFile().c_str(), owed.To, MCDataHashVersionName(version).data(), value->Of(version));
            SendFileReport(owed.To, owed.Job.MissionFile(), value->Of(version),
                           MCDataAnswerOf(owed.Job.Said(), MCTelemetry::Reporting()));
        }
    }

    return 0;
}

void MCMultiPlayer::HashSharedDataNow()
{
    if (SharedWarmedUp)
    {
        return;
    }

    if (!SharedWarmUp.has_value())
    {
        SharedWarmUp.emplace();
    }

    SharedWarmUp->Finish();
    SharedWarmUp.reset();
    SharedWarmedUp = true;
}

int MCMultiPlayer::PlayersInSession() const
{
    return static_cast<int>(SessionManager->GetPlayers(nullptr).size());
}

namespace
{
    /// <summary>The session's group <paramref name="game"/>'s team <paramref name="team"/> has (0 for no team).</summary>
    uint32_t GroupOfTeam(const MCMultiPlayer& game, int8_t team)
    {
        return team == MCRoomModel::Team1 ? game.InnerSphereGroupID : team == MCRoomModel::Team2 ? game.ClanGroupID : 0;
    }
}

MCTeamPlace MCMultiPlayer::PlaceOf(uint32_t playerID) const
{
    if (SessionManager == nullptr || SessionManager->GetPlayer(playerID) == nullptr)
    {
        return {};
    }

    if (Match.HasTeams())
    {
        return MCPlaceOf(playerID, Match.Team1Players, Match.Team2Players);
    }

    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    return logistics != nullptr ? logistics->Room.PlaceOf(playerID) : MCTeamPlace{};
}

int32_t MCMultiPlayer::TeamShares(int8_t team) const
{
    const std::shared_ptr<MCFidpGroup> counted =
        HostHas(MCMatchFeature::TeamsBySlots) ? nullptr : SessionManager->GetGroup(GroupOfTeam(*this, team));
    const auto shares = [this, team, &counted](const std::shared_ptr<MCFidpPlayer>& player)
    {
        return TeamOf(player->Id) == team ||
               (counted != nullptr && std::ranges::contains(counted->Players, player->Id));
    };

    return std::max(static_cast<int32_t>(std::ranges::count_if(SessionManager->Players, shares)), 1);
}

int32_t MCMultiPlayer::HomeTeamShares() const
{
    const int8_t team = TeamOf(SessionManager->MyPlayerID);
    return team != MCRoomModel::NoTeam ? TeamShares(team) : 1;
}

bool MCMultiPlayer::IsMyTeammate(uint32_t playerID) const
{
    const int8_t team = TeamOf(playerID);
    return team != MCRoomModel::NoTeam && team == TeamOf(SessionManager->MyPlayerID);
}

std::vector<uint32_t> MCMultiPlayer::TeamMates() const
{
    std::vector<uint32_t> mates;

    for (const std::shared_ptr<MCFidpPlayer>& player : SessionManager->Players)
    {
        if (player->Id != SessionManager->MyPlayerID && IsMyTeammate(player->Id))
        {
            mates.push_back(player->Id);
        }
    }

    return mates;
}

void MCMultiPlayer::TakeOwnTeam(int8_t team)
{
    if (team == MCRoomModel::NoTeam)
    {
        return;
    }

    const bool first = team == MCRoomModel::Team1;
    HomeTeam = first ? 0 : 1;
    HomeTeamGroupID = first ? InnerSphereGroupID : ClanGroupID;
    EnemyTeamGroupID = first ? ClanGroupID : InnerSphereGroupID;
}

void MCMultiPlayer::PutOnTeam(uint32_t playerID)
{
    // Under an earlier build's host a guest's game puts its own player there, as that build's own does: its host may only
    // add them to their new team, never taking them off the one their room was drawn with.
    const bool ours = IsHost || (playerID == SessionManager->MyPlayerID && !HostHas(MCMatchFeature::TeamsBySlots));

    if (!ours || SessionManager->GetPlayer(playerID) == nullptr)
    {
        return;
    }

    const int8_t on = TeamOf(playerID);

    for (const int8_t team : {MCRoomModel::Team1, MCRoomModel::Team2})
    {
        const uint32_t groupID = GroupOfTeam(*this, team);
        const std::shared_ptr<MCFidpGroup> group = SessionManager->GetGroup(groupID);

        if (group == nullptr || std::ranges::contains(group->Players, playerID) == (team == on))
        {
            continue;
        }

        team == on ? SessionManager->AddPlayerToGroup(groupID, playerID)
                   : SessionManager->RemovePlayerFromGroup(groupID, playerID);
    }
}

void MCMultiPlayer::PutOnTeams()
{
    // A guest's game puts its own player there as it hears of their team, not each frame: the host's change may be ahead of
    // its word.
    if (!IsHost)
    {
        return;
    }

    for (const std::shared_ptr<MCFidpPlayer>& player : SessionManager->Players)
    {
        PutOnTeam(player->Id);
    }
}

namespace
{
    /// <summary>The rules the mission being played plays by (MCSetMatchRulesInForce).</summary>
    uint32_t& RulesInForce()
    {
        static uint32_t rules = 0;
        return rules;
    }
}

void MCSetMatchRulesInForce(uint32_t rules)
{
    RulesInForce() = rules;
}

bool MCMatchPlays(uint32_t rules)
{
    return (RulesInForce() & rules) == rules;
}

namespace
{
    /// <summary>The features the mission being played has (MCSetMatchFeaturesInForce).</summary>
    uint32_t& FeaturesInForce()
    {
        static uint32_t features = 0;
        return features;
    }
}

void MCSetMatchFeaturesInForce(uint32_t features)
{
    FeaturesInForce() = features;
}

bool MCMatchHas(uint32_t features)
{
    return (FeaturesInForce() & features) == features;
}

namespace
{
    /// <summary>Port-only (Redux HD): a feature a game has by a rule it plays by (MCFeaturesHad).</summary>
    struct MCFeatureByRule
    {
        uint32_t Feature = 0;
        uint32_t Rule = 0;
    };

    constexpr std::array FeaturesByRule = {
        MCFeatureByRule{.Feature = MCMatchFeature::WeatherPlay, .Rule = MCMatchRule::WeatherPlay},
        MCFeatureByRule{.Feature = MCMatchFeature::NightLights, .Rule = MCMatchRule::NightLights}};
}

uint32_t MCFeaturesHad(uint32_t features, uint32_t rules)
{
    for (const MCFeatureByRule& byRule : FeaturesByRule)
    {
        features |= (rules & byRule.Rule) == byRule.Rule ? byRule.Feature : 0;
    }

    return features;
}

std::vector<uint32_t> MCPlayersLacking(uint32_t features, std::span<const uint32_t> players,
                                       const std::map<uint32_t, uint32_t>& said)
{
    std::vector<uint32_t> lacking;

    for (const uint32_t player : players)
    {
        const auto has = said.find(player);
        const uint32_t theirs = has == said.end() ? 0 : has->second;

        if ((theirs & features) != features)
        {
            lacking.push_back(player);
        }
    }

    return lacking;
}

uint32_t MCWantedRules(std::optional<uint32_t> chosen)
{
    const uint32_t own = GBetterPathfinding != 0 ? MCMatchRule::BetterPathfinding : 0;
    return chosen.value_or(own) & ~(MCMatchRule::MechBraking | MCMatchRule::BrakingV2);
}

uint32_t MCAgreedRules(uint32_t wanted, std::span<const uint32_t> players, const std::map<uint32_t, uint32_t>& said)
{
    uint32_t rules = wanted & MCMatchRule::Supported;

    for (const uint32_t player : players)
    {
        const auto rulesSaid = said.find(player);
        rules &= rulesSaid != said.end() ? rulesSaid->second : 0;
    }

    return rules;
}

namespace
{
    struct MCRuleName
    {
        uint32_t Bits;
        std::string_view Name;
    };

    /// <summary>The rules' names for the log, each group before its bits (a whole group is named once).</summary>
    constexpr std::array RuleNames = {
        MCRuleName{MCMatchRule::MechBraking, "MechBraking"},
        MCRuleName{MCMatchRule::WeatherRules, "WeatherRules"},
        MCRuleName{MCMatchRule::MatchWeather, "MatchWeather"},
        MCRuleName{MCMatchRule::WeatherPlay, "WeatherPlay"},
        MCRuleName{MCMatchRule::TimeOfDayRules, "TimeOfDayRules"},
        MCRuleName{MCMatchRule::MatchTimeOfDay, "MatchTimeOfDay"},
        MCRuleName{MCMatchRule::TimeOfDaySight, "TimeOfDaySight"},
        MCRuleName{MCMatchRule::NoArtillery, "NoArtillery"},
        MCRuleName{MCMatchRule::NoSensors, "NoSensors"},
        MCRuleName{MCMatchRule::NoMines, "NoMines"},
        MCRuleName{MCMatchRule::NoProbes, "NoProbes"},
        MCRuleName{MCMatchRule::PilotRanks, "PilotRanks"},
        MCRuleName{MCMatchRule::NoElitePilots, "NoElitePilots"},
        MCRuleName{MCMatchRule::NoVeteranPilots, "NoVeteranPilots"},
        MCRuleName{MCMatchRule::NoRegularPilots, "NoRegularPilots"},
        MCRuleName{MCMatchRule::WeaponBans, "WeaponBans"},
        MCRuleName{MCMatchRule::NoLrms, "NoLrms"},
        MCRuleName{MCMatchRule::NoSrms, "NoSrms"},
        MCRuleName{MCMatchRule::NoThunderbolts, "NoThunderbolts"},
        MCRuleName{MCMatchRule::NoPpcs, "NoPpcs"},
        MCRuleName{MCMatchRule::NoLasers, "NoLasers"},
        MCRuleName{MCMatchRule::NoPulseLasers, "NoPulseLasers"},
        MCRuleName{MCMatchRule::NoFlamers, "NoFlamers"},
        MCRuleName{MCMatchRule::NoAutocannons, "NoAutocannons"},
        MCRuleName{MCMatchRule::NoGaussRifles, "NoGaussRifles"},
        MCRuleName{MCMatchRule::NoMachineGuns, "NoMachineGuns"},
        MCRuleName{MCMatchRule::NoLongToms, "NoLongToms"},
        MCRuleName{MCMatchRule::DataHash, "DataHash"},
        MCRuleName{MCMatchRule::DataHashV2, "DataHashV2"},
        MCRuleName{MCMatchRule::DataHashV3, "DataHashV3"},
        MCRuleName{MCMatchRule::RejoinsHost, "RejoinsHost"},
        MCRuleName{MCMatchRule::NightLights, "NightLights"},
        MCRuleName{MCMatchRule::MechHandover, "MechHandover"},
        MCRuleName{MCMatchRule::Rematch, "Rematch"},
        MCRuleName{MCMatchRule::BrakingV2, "BrakingV2"},
        MCRuleName{MCMatchRule::BetterPathfinding, "BetterPathfinding"},
    };
} // namespace

std::string MCRulesText(uint32_t rules)
{
    std::string text;
    uint32_t left = rules;

    for (const MCRuleName& rule : RuleNames)
    {
        if ((left & rule.Bits) == rule.Bits)
        {
            text += std::format("{}{}", text.empty() ? "" : " ", rule.Name);
            left &= ~rule.Bits;
        }
    }

    if (left != 0)
    {
        text += std::format("{}0x{:x}", text.empty() ? "" : " ", left);
    }

    return text.empty() ? std::string("none") : text;
}

std::vector<uint32_t> MCPlayersWithout(uint32_t rule, std::span<const uint32_t> players,
                                       const std::map<uint32_t, uint32_t>& said)
{
    std::vector<uint32_t> without;

    for (const uint32_t player : players)
    {
        if (MCAgreedRules(rule, std::span(&player, 1), said) != rule)
        {
            without.push_back(player);
        }
    }

    return without;
}

std::optional<int32_t> MCChosenValue(const MCMatchOptions& chosen, const MCOptionCapability& option)
{
    switch (option.Option)
    {
        case MCMatchOption::Weather:
            return chosen.Weather.has_value() ? std::optional(static_cast<int32_t>(*chosen.Weather)) : std::nullopt;
        case MCMatchOption::TimeOfDay:
            return chosen.TimeOfDay.has_value() ? std::optional(static_cast<int32_t>(*chosen.TimeOfDay)) : std::nullopt;
        case MCMatchOption::Pathfinding:
            return std::nullopt;
        default:
            break;
    }

    // A rule the host turned on that a room with no choices plays without; a rule turned off is the original's, which
    // every game plays.
    const bool turnedOn =
        (MCWantedRules(chosen.Rules) & option.Rules) != 0 && (MCWantedRules(std::nullopt) & option.Rules) == 0;
    return turnedOn ? std::optional(1) : std::nullopt;
}

std::vector<MCValueVersion> MCVersionsOf(const MCOptionCapability& option, int32_t value)
{
    const auto changed =
        std::ranges::find_if(option.Changed, [value](const MCValueVersions& entry) { return entry.Value == value; });

    if (changed != option.Changed.end())
    {
        return {changed->Versions.begin(), changed->Versions.end()};
    }

    // Unchanged since its first version: what every value needs.
    return {MCValueVersion{.Version = 1, .Rules = option.Rules}};
}

std::optional<MCValueVersion> MCRoomVersion(const MCOptionCapability& option, int32_t value, uint32_t roomRules)
{
    std::optional<MCValueVersion> played;

    for (const MCValueVersion& version : MCVersionsOf(option, value))
    {
        if ((roomRules & version.Rules) == version.Rules)
        {
            played = version;
        }
    }

    return played;
}

std::vector<MCMatchOption> MCOptionsRefusing(const MCMatchOptions& chosen, uint32_t roomRules, uint32_t rules,
                                             std::span<const MCOptionCapability> map)
{
    std::vector<MCMatchOption> refusing;

    for (const MCOptionCapability& entry : map)
    {
        const std::optional<int32_t> value = MCChosenValue(chosen, entry);
        const std::optional<MCValueVersion> room =
            value.has_value() ? MCRoomVersion(entry, *value, roomRules) : std::nullopt;

        if (room.has_value() && (rules & room->Rules) != room->Rules)
        {
            refusing.push_back(entry.Option);
        }
    }

    return refusing;
}

std::string MCUpperText(std::string_view text)
{
    // Port-only (the WIP 16 review): Latin-1's small letters in capitals too, in UTF-8 (U+00E0-U+00FE: C3 A0-BE) and in
    // the chat's 1998 bytes (E0-FE), the division sign kept; any other UTF-8 sequence (a lead byte followed by a
    // continuation) as it is.
    constexpr unsigned char FirstMultiByte = 0x80;
    constexpr unsigned char LastContinuation = 0xbf;
    constexpr unsigned char Latin1Lead = 0xc3;
    constexpr unsigned char FirstUtf8Small = 0xa0;
    constexpr unsigned char LastUtf8Small = 0xbe;
    constexpr unsigned char Utf8Division = 0xb7;
    constexpr unsigned char FirstSmall = 0xe0;
    constexpr unsigned char LastSmall = 0xfe;
    constexpr unsigned char Division = 0xf7;
    constexpr unsigned char CaseGap = 0x20;
    std::string upper(text);

    for (size_t at = 0; at < upper.size(); ++at)
    {
        const auto c = static_cast<unsigned char>(upper[at]);
        const auto next = at + 1 < upper.size() ? static_cast<unsigned char>(upper[at + 1]) : 0;

        if (c < FirstMultiByte)
        {
            // Through unsigned char: toupper takes only those and EOF.
            upper[at] = static_cast<char>(std::toupper(c));
        }
        else if (c == Latin1Lead && next >= FirstUtf8Small && next <= LastUtf8Small && next != Utf8Division)
        {
            upper[++at] = static_cast<char>(next - CaseGap);
        }
        else if (c >= FirstSmall && c <= LastSmall && c != Division &&
                 !(next >= FirstMultiByte && next <= LastContinuation))
        {
            upper[at] = static_cast<char>(c - CaseGap);
        }
    }

    return upper;
}

namespace
{
    /// <summary>A join card's tag (MCJoinCard): "MCRJ" in a little-endian word.</summary>
    constexpr uint32_t JoinCardTag = 0x4a52434d;
    /// <summary>
    /// Port-only (Redux HD): a join card's words (the tag, the rules, the player it was, the features), and where the
    /// last two are; an older build's has the first two or three, and reads only those.
    /// </summary>
    constexpr size_t JoinCardWords = 4;
    constexpr size_t JoinCardWasAt = 2 * sizeof(uint32_t);
    constexpr size_t JoinCardFeaturesAt = 3 * sizeof(uint32_t);
    /// <summary>
    /// Port-only (Redux HD): where a join card's fan campaigns' keys start, a word each to its end: none in a card of an
    /// older build, which reads only its own words. All of them fit a player's data (MCDirectPlay's MaxPlayerData).
    /// </summary>
    constexpr size_t JoinCardPackagesAt = JoinCardWords * sizeof(uint32_t);
    /// <summary>The most of a host's refusal a refused game shows (MCRefusedText): what the dialog's lines hold.</summary>
    constexpr size_t MostRefusalText = 96;
    /// <summary>The words round a refusal's options, as the refused game shows them (MCRefusedText).</summary>
    constexpr std::string_view RefusedFormat = "YOUR GAME DOESN'T HAVE THIS MATCH'S {}. UPDATE YOUR GAME TO JOIN.";
    /// <summary>
    /// Port-only (hotfix 0.8.1): the line for a game the host refused at the door (RefusedLine), in the host's chat
    /// (MCMultiPlayer::AdmitJoiner) and in MCO's room for one its relay carried
    /// (MCMultiPlayer::SayRefusedInMco): its player's name, the rows as a sentence names them, "needs" or "need" (one
    /// row, or more or a map feature's plural: "TURRETS need"), and the game that plays them: Redux HD, or a newer one
    /// for a Redux HD game (one with a join card).
    /// </summary>
    constexpr std::string_view RefusedLineFormat = "{} can't join: this match's {} {} {}.";
    constexpr std::string_view OneRowNeeds = "needs";
    constexpr std::string_view RowsNeed = "need";
    constexpr std::string_view ReduxHdNeeded = "Redux HD";
    constexpr std::string_view NewerReduxHdNeeded = "a newer Redux HD";
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): the line for a game refused for the co-op room's fan campaign,
    /// which it hasn't, or has another version of.
    /// </summary>
    constexpr std::string_view RefusedPackageFormat = "{} can't join without this game's version of {}.";

    /// <summary>
    /// The line for <paramref name="name"/>'s game refused for <paramref name="rows"/> (RefusedLineFormat); its join
    /// card's rules, if it had one, <paramref name="card"/>.
    /// </summary>
    std::string RefusedLine(std::string_view name, std::span<const std::string> rows,
                            const std::optional<uint32_t>& card)
    {
        const std::string named = MCNamedInSentence(
            rows, [](const std::string&) { return true; }, [](const std::string& row) { return row; });
        const bool singular = rows.size() == 1 && !MCIsPluralRow(rows.front());
        return std::format(RefusedLineFormat, name, named, singular ? OneRowNeeds : RowsNeed,
                           card.has_value() ? NewerReduxHdNeeded : ReduxHdNeeded);
    }
}

std::vector<uint8_t> MCJoinCard(uint32_t rules, uint32_t was, uint32_t features, std::span<const uint32_t> packages)
{
    const std::span<const uint32_t> said = packages.first(std::min(packages.size(), MCCoopPackages::MostSaid));
    std::vector<uint8_t> card(JoinCardPackagesAt + said.size_bytes());
    std::memcpy(card.data(), &JoinCardTag, sizeof(uint32_t));
    std::memcpy(card.data() + sizeof(uint32_t), &rules, sizeof(uint32_t));
    std::memcpy(card.data() + JoinCardWasAt, &was, sizeof(uint32_t));
    std::memcpy(card.data() + JoinCardFeaturesAt, &features, sizeof(uint32_t));
    std::ranges::copy(std::as_bytes(said), std::as_writable_bytes(std::span(card)).begin() + JoinCardPackagesAt);
    return card;
}

namespace
{
    /// <summary>Whether this game says it keeps its room: always, unless a test has it not (MCSayKeepsRoomForTests).</summary>
    bool SaysKeepsRoom = true;
}

bool MCSayKeepsRoomForTests(bool says)
{
    return std::exchange(SaysKeepsRoom, says);
}

uint32_t MCOwnFeatures()
{
    if (LaunchedFromLobby)
    {
        return MCMatchFeature::Supported & ~MCMatchFeature::FromMenus;
    }

    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const bool mcoMatch = game != nullptr && game->SessionManager != nullptr && game->SessionManager->McoMatch;
    return MCMatchFeature::Supported | (SaysKeepsRoom && !mcoMatch ? MCMatchFeature::KeepsRoom : 0);
}

std::vector<uint8_t> MCOwnJoinCard(uint32_t was)
{
    return MCJoinCard(MCMatchRule::Said, was, MCOwnFeatures(), MCCoopPackages::Keys());
}

std::optional<uint32_t> MCJoinCardWas(std::span<const uint8_t> data)
{
    if (!MCJoinCardRules(data).has_value() || data.size() < JoinCardWasAt + sizeof(uint32_t))
    {
        return std::nullopt;
    }

    uint32_t was = 0;
    std::memcpy(&was, data.data() + JoinCardWasAt, sizeof(uint32_t));
    return was;
}

uint32_t MCJoinCardFeatures(std::span<const uint8_t> data)
{
    if (!MCJoinCardRules(data).has_value() || data.size() < JoinCardFeaturesAt + sizeof(uint32_t))
    {
        return 0;
    }

    uint32_t features = 0;
    std::memcpy(&features, data.data() + JoinCardFeaturesAt, sizeof(uint32_t));
    return features;
}

std::vector<uint32_t> MCJoinCardPackages(std::span<const uint8_t> data)
{
    if (!MCJoinCardRules(data).has_value() || data.size() < JoinCardPackagesAt + sizeof(uint32_t))
    {
        return {};
    }

    std::vector<uint32_t> packages((data.size() - JoinCardPackagesAt) / sizeof(uint32_t));
    std::memcpy(packages.data(), data.data() + JoinCardPackagesAt, packages.size() * sizeof(uint32_t));
    return packages;
}

std::optional<uint32_t> MCJoinCardRules(std::span<const uint8_t> data)
{
    uint32_t tag = 0;
    uint32_t rules = 0;

    if (data.size() < 2 * sizeof(uint32_t))
    {
        return std::nullopt;
    }

    std::memcpy(&tag, data.data(), sizeof(uint32_t));
    std::memcpy(&rules, data.data() + sizeof(uint32_t), sizeof(uint32_t));
    return tag == JoinCardTag ? std::optional(rules) : std::nullopt;
}

std::string MCRefusedText(std::string_view options)
{
    // The host's words, to the letters the game's font shows and no longer than the dialog holds.
    std::string shown = MCUpperText(options.substr(0, MostRefusalText));
    std::erase_if(shown, [](unsigned char c) { return c < ' ' || c > '~'; });
    return std::format(RefusedFormat, shown.empty() ? std::string("OPTIONS") : shown);
}

namespace
{
    /// <summary>Each rank's ban, from the most skilled down: a rank is for hire while neither it nor one under it is banned.</summary>
    constexpr std::array<std::pair<MCPilotRank, uint32_t>, 3> RankBans = {
        std::pair{MCPilotRank::Elite, MCMatchRule::NoElitePilots},
        std::pair{MCPilotRank::Veteran, MCMatchRule::NoVeteranPilots},
        std::pair{MCPilotRank::Regular, MCMatchRule::NoRegularPilots}};
}

MCPilotRank MCMostSkilledPilot(uint32_t rules)
{
    // The rank under the lowest banned.
    MCPilotRank most = MCPilotRank::Elite;

    for (const auto& [rank, ban] : RankBans)
    {
        if ((rules & ban) != 0)
        {
            most = static_cast<MCPilotRank>(static_cast<int32_t>(rank) - 1);
        }
    }

    return most;
}

uint32_t MCPilotRankRules(MCPilotRank rank)
{
    uint32_t rules = 0;

    for (const auto& [banned, ban] : RankBans)
    {
        rules |= banned > rank ? ban : 0;
    }

    return rules;
}

MCMatchOptions MCPlayedOptions(const MCMatchOptions& chosen, uint32_t wantedRules, uint32_t agreed)
{
    // The host's weather and time of day play at the latest version every player's build plays (the capability map's),
    // the time of day's rules with it, not with what the host wants; the weather's play and the night's lights with
    // every player's build playing them, whatever the weather and time (the mission's own too).
    const MCOptionCapability& weather = MCCapabilityOf(MCMatchOption::Weather);
    const MCOptionCapability& time = MCCapabilityOf(MCMatchOption::TimeOfDay);
    constexpr uint32_t alwaysAgreed = MCMatchRule::WeatherPlay | MCMatchRule::NightLights;
    uint32_t optionRules = weather.Rules | time.Rules;

    for (const MCOptionCapability* option : {&weather, &time})
    {
        for (const MCValueVersions& changed : option->Changed)
        {
            for (const MCValueVersion& version : changed.Versions)
            {
                optionRules |= version.Rules;
            }
        }
    }

    const auto version = [agreed](const MCOptionCapability& option, std::optional<int32_t> value)
    { return value.has_value() ? MCRoomVersion(option, *value, agreed) : std::nullopt; };
    const std::optional<MCValueVersion> weatherPlayed = version(weather, MCChosenValue(chosen, weather));
    const std::optional<MCValueVersion> timePlayed = version(time, MCChosenValue(chosen, time));
    MCMatchOptions played;
    played.Weather = weatherPlayed.has_value() ? chosen.Weather : std::nullopt;
    played.TimeOfDay = timePlayed.has_value() ? chosen.TimeOfDay : std::nullopt;
    played.Rules = (wantedRules & agreed & ~(optionRules | alwaysAgreed)) |
                   (timePlayed.has_value() ? timePlayed->Rules : 0) | (agreed & alwaysAgreed);
    return played;
}

uint32_t MCMultiPlayer::AgreedRules(uint32_t wanted) const
{
    return MCAgreedRules(wanted, OtherPlayers(*SessionManager), PlayerRules);
}

void MCMultiPlayer::LearnRules(uint32_t playerId, uint32_t rules, std::string_view source,
                               const std::map<uint32_t, uint32_t>& before, std::string_view name)
{
    // Asked before the rules are kept: before may be PlayerRules itself.
    const auto known = before.find(playerId);
    const bool changed = known == before.end() || known->second != rules;
    PlayerRules[playerId] = rules;

    if (!changed)
    {
        return;
    }

    const std::shared_ptr<MCFidpPlayer> player =
        SessionManager != nullptr ? SessionManager->GetPlayer(playerId) : nullptr;
    const std::string shown = player != nullptr ? player->Name : std::string(name);
    SDL_Log("MultiPlayer: %s (player %u) can play %s (0x%x), by %.*s", shown.empty() ? "a player" : shown.c_str(),
            playerId, MCRulesText(rules).c_str(), rules, static_cast<int>(source.size()), source.data());
}

void MCMultiPlayer::LearnRules(uint32_t playerId, uint32_t rules, std::string_view source, std::string_view name)
{
    LearnRules(playerId, rules, source, PlayerRules, name);
}

void MCMultiPlayer::LearnFeatures(uint32_t playerId, uint32_t features, std::string_view source,
                                  const std::map<uint32_t, uint32_t>& before)
{
    // Asked before the features are kept: before may be PlayerFeatures itself.
    const auto known = before.find(playerId);
    const bool changed = known == before.end() || known->second != features;
    PlayerFeatures[playerId] = features;

    if (changed)
    {
        SDL_Log("MultiPlayer: player %u's game has features 0x%x, by %.*s", playerId, features,
                static_cast<int>(source.size()), source.data());
    }
}

void MCMultiPlayer::LearnFeatures(uint32_t playerId, uint32_t features, std::string_view source)
{
    LearnFeatures(playerId, features, source, PlayerFeatures);
}

void MCMultiPlayer::ForgetPlayersRules()
{
    PlayerRules.clear();
    PlayerFeatures.clear();
    PlayerData.clear();
}

std::vector<uint32_t> MCMultiPlayer::PlayersWithout(uint32_t rule) const
{
    return MCPlayersWithout(rule, OtherPlayers(*SessionManager), PlayerRules);
}

std::vector<uint32_t> MCMultiPlayer::PlayersLacking(uint32_t features) const
{
    const std::vector<uint32_t> players = OtherPlayers(*SessionManager);
    std::map<uint32_t, uint32_t> had;

    for (const uint32_t player : players)
    {
        had[player] = FeaturesOf(player);
    }

    return MCPlayersLacking(features, players, had);
}

bool MCMultiPlayer::HostHas(uint32_t feature) const
{
    if (IsHost)
    {
        return true;
    }

    const auto has = [this, feature](uint32_t playerId)
    { return playerId != 0 && (FeaturesOf(playerId) & feature) == feature; };

    // The player whose machine holds the session, once known.
    if (const uint32_t hub = SessionManager->HubPlayer(); hub != 0 && hub != SessionManager->MyPlayerID)
    {
        return has(hub);
    }

    return std::ranges::any_of(std::array{HostID, ServerID, SessionManager->ServerID}, has);
}

uint32_t MCMultiPlayer::FeaturesOf(uint32_t playerId) const
{
    const auto features = PlayerFeatures.find(playerId);
    const auto rules = PlayerRules.find(playerId);
    return MCFeaturesHad(features != PlayerFeatures.end() ? features->second : 0,
                         rules != PlayerRules.end() ? rules->second : 0);
}

bool MCMultiPlayer::TakeMapOptions()
{
    if (!IsHost || RoomMap.Packet.empty() || MCIEquals(RoomMap.Packet, MapOptionsFrom))
    {
        return false;
    }

    MapOptionsFrom = RoomMap.Packet;
    MatchOptions = MCMapOptionsOver(OwnOptions, RoomMap.Options);
    SDL_Log("MultiPlayer: the match options start at %s's (%s), the host's own besides", MapOptionsFrom.c_str(),
            RoomMap.Options.Set != 0 ? MCRulesText(RoomMap.Options.Set).c_str() : "none of its own");
    return true;
}

uint32_t MCMultiPlayer::AgreedFeatures(uint32_t features) const
{
    uint32_t agreed = features & MCMatchFeature::Supported;

    for (const MCMatchFeatureName& feature : MCMatchFeatureNames)
    {
        if ((agreed & feature.Bit) != 0 && !PlayersLacking(feature.Bit).empty())
        {
            agreed &= ~feature.Bit;
        }
    }

    return agreed;
}

std::vector<std::string> MCMultiPlayer::RowsRefusing(uint32_t rules, uint32_t features) const
{
    // The joiner isn't in the session yet: the session's players are the room's.
    std::vector<std::string> names;

    for (const MCMatchOption option : MCOptionsRefusing(MatchOptions, AgreedRules(MCMatchRule::Supported), rules))
    {
        names.emplace_back(MCCapabilityOf(option).Name);
    }

    // Port-only (Redux HD): what the room's map needs that the joiner's game lacks, a row each as players see it, once
    // (the map's WEATHER as the host's), and a team's All tech; a need this build doesn't know is the host's own to
    // lack, and keeps no one out.
    const uint32_t needed =
        RoomNeeds.Features | (GlobalLog() != nullptr && GlobalLog()->Room.Made() ? GlobalLog()->Room.TechNeeds() : 0);

    for (std::string& row : MCFeatureRows(needed & ~MCFeaturesHad(features, rules)))
    {
        if (!std::ranges::contains(names, row))
        {
            names.push_back(std::move(row));
        }
    }

    return names;
}

std::optional<std::string> MCMultiPlayer::RefusalFor(uint32_t rules, uint32_t features) const
{
    const std::vector<std::string> names = RowsRefusing(rules, features);
    return names.empty() ? std::nullopt : std::optional(MCNamesJoined(names));
}

std::optional<std::string> MCMultiPlayer::PackageRefusing(std::span<const uint8_t> data) const
{
    const uint32_t features = MCFeaturesHad(MCJoinCardFeatures(data), MCJoinCardRules(data).value_or(0));

    if ((RoomNeeds.Features & features & MCMatchFeature::CoopPackages) == 0)
    {
        return std::nullopt;
    }

    const std::optional<MCCoopPackage> package = MCCoopPackages::InPlay();
    return package.has_value() && !std::ranges::contains(MCJoinCardPackages(data), package->Key)
               ? std::optional(MCCoopPackages::TitleOf(package->Id))
               : std::nullopt;
}

void MCMultiPlayer::SayRefusedInMco(std::string_view name, std::span<const uint8_t> data) const
{
    const std::optional<uint32_t> rules = MCJoinCardRules(data);
    const std::vector<std::string> rows = RowsRefusing(rules.value_or(0), MCJoinCardFeatures(data));
    const std::optional<std::string> package = rows.empty() ? PackageRefusing(data) : std::nullopt;

    if (rows.empty() && !package.has_value())
    {
        return;
    }

    const std::string line =
        package.has_value() ? std::format(RefusedPackageFormat, name, *package) : RefusedLine(name, rows, rules);
    SDL_Log("MultiPlayer: MCO's room told: %s", line.c_str());
    MCMcoSeats::Said(line);
}

std::optional<std::string> MCMultiPlayer::AdmitJoiner(std::string_view name, std::span<const uint8_t> data) const
{
    const std::optional<uint32_t> rules = MCJoinCardRules(data);
    const uint32_t features = MCJoinCardFeatures(data);
    std::optional<std::string> refusal = RefusalFor(rules.value_or(0), features);
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Hosting"): the co-op room's fan campaign, by its name: the game
    // refused says what its player does about it (MCCoopPackages::LackingNamed).
    const std::optional<std::string> package = refusal.has_value() ? std::nullopt : PackageRefusing(data);

    if (package.has_value())
    {
        refusal = package;
    }

    if (!refusal.has_value())
    {
        return std::nullopt;
    }

    const std::string player(name);
    SDL_Log("MultiPlayer: refused %s at the door: its game (rules 0x%x, features 0x%x%s) lacks the match's %s",
            player.c_str(), rules.value_or(0), features, rules.has_value() ? "" : ", no card", refusal->c_str());

    if (const MCOptionalRef<MCLogChat> chat = MenusChat(); chat.has_value())
    {
        // Port-only (the WIP 15 review): the name in the chat's 1998 bytes, as a said line's sender's (MCChatView).
        // Port-only (hotfix 0.8.1): the line MCO's room is told (RefusedLine), the name as its player wrote it; not in
        // capitals, which the menus' chat shows as a sentence (MCRmlDialogs::AsSentence), its names and "Redux HD" in
        // small letters.
        const std::string shown = MCChatView::AsNameBytes(name);
        chat->get().AddLine(package.has_value() ? std::format(RefusedPackageFormat, shown, *package)
                                                : RefusedLine(shown, RowsRefusing(rules.value_or(0), features), rules));
    }

    return refusal;
}

MCMatchOptions MCMultiPlayer::PlayedOptions() const
{
    // Port-only (Redux HD): the map's needs every game has; the room starts only when that is all of them.
    const uint32_t features = AgreedFeatures(RoomNeeds.Features);

    // Port-only (Redux HD; the workspace's SPEC-coop.md): what a start plays is worked out from the room's picks and the
    // kind of game. A co-op mission plays single player's: none of the host's match options (its weather, time of day,
    // rules and weapon bans stay its own, for its next match or REMATCH), but the night's lights as single player has
    // them (the LIGHTS key's rule in multiplayer) and BETTER PATHFINDING as the host's PREFS has it, each where every
    // game plays it. And whether its third lance is two players' to share: the host's word, so both games open the same
    // places though one hears of a third player's leaving later.
    if ((RoomNeeds.Features & MCMatchFeature::Coop) != 0)
    {
        const bool shared = OtherPlayers(*SessionManager).size() + 1 == MCLogistics::CoopSharers &&
                            PlayersLacking(MCMatchFeature::CoopLances).empty();
        return {.Rules = AgreedRules(MCMatchRule::NightLights | MCWantedRules(std::nullopt)),
                .Features = features | (shared ? MCMatchFeature::CoopLances : 0)};
    }

    MCMatchOptions played = MCPlayedOptions(MatchOptions, WantedRules(), AgreedRules(MCMatchRule::Supported));
    // Port-only (Redux HD): and how the battle tells of its ejections: among the hits where every game takes them so.
    played.Features =
        features | (PlayersLacking(MCMatchFeature::HitsInOrder).empty() ? MCMatchFeature::HitsInOrder : 0);
    return played;
}

MCDataHashVersion MCMultiPlayer::ReportVersionFor(uint32_t hostId) const
{
    const MCDataHashVersion version = DataHashVersionOf(hostId).value_or(MCDataHashVersion::V2);

    if (version != MCDataHashVersion::V2)
    {
        return version;
    }

    // Version 2 as the host's release works it out: 0.8.2, the first to say features (its rules message's second
    // word), has the Starbase, whose archive's pilots' brains it counts among every match's files; 0.8.0 and 0.8.1 say
    // none and have no such map.
    const auto features = PlayerFeatures.find(hostId);
    return features != PlayerFeatures.end() && features->second != 0 ? MCDataHashVersion::V2
                                                                     : MCDataHashVersion::V2Stock;
}

std::optional<MCDataHashVersion> MCMultiPlayer::DataHashVersionOf(uint32_t playerId) const
{
    const auto said = PlayerRules.find(playerId);

    if (said == PlayerRules.end())
    {
        return std::nullopt;
    }

    if ((said->second & MCMatchRule::DataHashV3) != 0)
    {
        return MCDataHashVersion::V3;
    }

    if ((said->second & MCMatchRule::DataHashV2) != 0)
    {
        return MCDataHashVersion::V2;
    }

    return std::nullopt;
}

MCFileCheck MCMultiPlayer::CheckFileReport(uint32_t playerId, uint32_t value) const
{
    // Port-only (Redux HD): logged with the player's name and number, the file, the version and both hashes.
    const std::shared_ptr<MCFidpPlayer> player =
        SessionManager != nullptr ? SessionManager->GetPlayer(playerId) : nullptr;
    const char* name = player != nullptr ? player->Name.c_str() : "a player";

    if (value == 0)
    {
        SDL_Log("Multiplayer: %s (player %u) hasn't %s", name, playerId, AskedFile.c_str());
        return MCFileCheck::Missing;
    }

    // A build without the hash sends the original's "checksum" (the file's first four bytes): the file is there. One
    // with the hash at version 1 alone (Redux HD's releases 2-8) hashes other files: unchecked too. Port-only (Redux
    // HD): a build with version 3 is compared at it, one with version 2 alone (releases 9-13) at version 2.
    const std::optional<MCDataHashVersion> version = DataHashVersionOf(playerId);

    if (!version.has_value())
    {
        SDL_Log("Multiplayer: %s (player %u)'s report on %s (%08x) is unchecked: its build hashes no version this game "
                "does",
                name, playerId, AskedFile.c_str(), value);
        return MCFileCheck::Unchecked;
    }

    // Port-only (Redux HD): version 2 as a release works it out, with a map's archive's files among every match's
    // (0.8.2's, which has the Starbase), or without (0.8.0's and 0.8.1's): either is the same data.
    const bool asReleased = *version == MCDataHashVersion::V2 && value == AskedFileHash.V2;
    const MCDataHashVersion compared =
        *version == MCDataHashVersion::V2 && !asReleased ? MCDataHashVersion::V2Stock : *version;
    const uint32_t ours = AskedFileHash.Of(compared);
    const MCFileCheck check = value == ours ? MCFileCheck::Same : MCFileCheck::Differs;
    SDL_Log("Multiplayer: %s (player %u)'s data for %s at version %s: theirs %08x, ours %08x: %s", name, playerId,
            AskedFile.c_str(), MCDataHashVersionName(compared).data(), value, ours,
            check == MCFileCheck::Same ? "the same" : "different");
    return check;
}

namespace
{
    /// <summary>
    /// Whether game file <paramref name="gamePath"/> is one the release has: in its copy, or, where that lacks some (a
    /// game without one lacks them all), in the game's own archives, which a mod may have added to.
    /// </summary>
    bool ReleaseHolds(const std::string& gamePath)
    {
        const bool wholeCopy = MCReleaseData::Has() && MCReleaseData::Whole();
        return MCReleaseData::Find(gamePath) || (!wholeCopy && MCInStockArchive(gamePath));
    }
}

void MCMultiPlayer::TakeDataAnswer(uint32_t playerId, std::span<const uint8_t> answer)
{
    if (std::optional<MCDataAnswer> read = MCReadDataAnswer(answer); read.has_value())
    {
        PlayerData.insert_or_assign(playerId, std::move(*read));
    }
    else
    {
        PlayerData.erase(playerId);
    }
}

bool MCMultiPlayer::HasThisRelease(uint32_t playerId) const
{
    const auto said = PlayerData.find(playerId);
    return said != PlayerData.end() && said->second.Release != 0 && said->second.Release == AskedFileData.Release;
}

std::vector<MCDataDifference> MCMultiPlayer::DataDifferences(uint32_t playerId) const
{
    const auto said = PlayerData.find(playerId);
    return said != PlayerData.end() ? MCDataDifferences(AskedFileData, said->second) : std::vector<MCDataDifference>();
}

void MCMultiPlayer::NoteDataDiffers(uint32_t playerId) const
{
    SDL_Log("Multiplayer: player %u's mission or game data differ from this game's", playerId);
    // The files a log or a report names, at most.
    constexpr size_t MostNamed = 16;
    // The mission file's name, its folder and kind off, as a match's report names a mission.
    const std::string_view name = std::string_view(AskedFile).substr(AskedFile.find_last_of("\\/") + 1);
    const auto sideOf = [](const auto& data, size_t others)
    {
        return MCTelemetry::MCDataSide{
            .Release = data.Release, .Copy = data.Copy, .Others = static_cast<uint32_t>(others)};
    };

    const auto fileText = [](const std::optional<MCDataFileSaid>& file) -> std::string
    {
        constexpr std::array<std::string_view, 6> FromNames = {"release", "stock", "loose", "added", "made", "missing"};

        if (!file.has_value())
        {
            return "none";
        }

        const std::string_view from = FromNames.at(static_cast<size_t>(file->From));
        return file->From == MCDataFrom::Missing ? std::string(from)
                                                 : std::format("{} {} {:08x}", from, file->Length, file->Hash);
    };

    const auto said = PlayerData.find(playerId);
    // What a player who sends no reports has said is for this player's eyes and log alone.
    const bool sayTheirs = said != PlayerData.end() && said->second.MayReport;
    const std::vector<MCDataDifference> differences = DataDifferences(playerId);
    // A name as the project hears it: the release's, never one a player gave a file.
    const auto reported = [](const std::string& path)
    { return MCDataPathReported(path, [](const std::string& known) { return ReleaseHolds(known); }); };
    MCTelemetry::MCDataRefusal refusal{.Mission = std::string(name.substr(0, name.rfind('.'))),
                                       .Ours = sideOf(AskedFileData, MCDataOthers(AskedFileData).size())};

    if (sayTheirs)
    {
        refusal.Theirs = sideOf(said->second, said->second.Others);
        refusal.SharedDiffers = said->second.Shared != AskedFileData.Shared;
        refusal.MissionDiffers = said->second.Mission != AskedFileData.Mission;
    }

    for (const MCDataDifference& difference : differences | std::views::take(MostNamed))
    {
        const std::string ours = fileText(difference.Ours);
        const std::string theirs = fileText(difference.Theirs);
        SDL_Log("Multiplayer: player %u's data differ in %s: ours %s, theirs %s", playerId, difference.Path.c_str(),
                ours.c_str(), theirs.c_str());

        if (sayTheirs && MCDataPathSayable(difference.Path))
        {
            refusal.Files.push_back({.Path = reported(difference.Path), .Ours = ours, .Theirs = theirs});
        }
    }

    // Which files differ would tell of theirs: without it, this game's own that aren't the release's, whoever joins.
    if (!sayTheirs)
    {
        for (const MCDataDifference& other : MCDataOthers(AskedFileData) | std::views::take(MostNamed))
        {
            if (MCDataPathSayable(other.Path))
            {
                refusal.Files.push_back(
                    {.Path = reported(other.Path), .Ours = fileText(other.Ours), .Theirs = "unsaid"});
            }
        }
    }

    MCTelemetry::DataRefused(refusal);
}

void MCMultiPlayer::PrepareOnceReady()
{
    const bool waited = std::exchange(PrepareWaits, false);

    if (!AllPlayersCheckedIn())
    {
        return;
    }

    // Port-only (Redux HD): a co-op room's drop is the players' one pool; while it is over (two ready at once, each
    // before the other's drop reached it), their games unready them and the next ready starts it.
    if (MCCoopIds::Played() && !MCDeploy::DropFits())
    {
        SDL_Log("Co-op drop: every player is ready, the team's %d tons over the mission's %d", MCDeploy::TeamTons(),
                MaxDeployTonnage);
        return;
    }

    if (!MCCoopSession::SavesTaken())
    {
        if (!waited)
        {
            SDL_Log("Co-op: every player is ready; the mission waits for a guest to take the campaign's save");
        }

        PrepareWaits = true;
        return;
    }

    // Port fix (Redux HD): a match with nobody left on a team went on to a battle whose loading shared the drop's slots
    // out among no players. Everyone goes back to the room.
    if (!MCCoopIds::Played() && !BothTeamsHavePlayers())
    {
        if (!MCRoomEnd::PlanningBackToRoom())
        {
            LeaveUnloadedMatch(MCRoomEnd::NoOpponentsText);
        }

        return;
    }

    SendPrepareScenario();
}

bool MCMultiPlayer::BothTeamsHavePlayers(uint32_t leaving) const
{
    const auto hasPlayers = [this, leaving](int8_t team)
    {
        return std::ranges::any_of(SessionManager->Players, [this, leaving, team](const auto& player)
                                   { return player->Id != leaving && TeamOf(player->Id) == team; });
    };

    return hasPlayers(MCRoomModel::Team1) && hasPlayers(MCRoomModel::Team2);
}

void MCMultiPlayer::NamePlayersAtStart()
{
    NamesAtStart.clear();

    for (const std::shared_ptr<MCFidpPlayer>& player : SessionManager->GetPlayers(nullptr))
    {
        if (player != nullptr)
        {
            NamesAtStart[player->PlayerNumber] = player->Name;
        }
    }
}

int32_t MCMultiPlayer::PlayersLeftOn(const MCTeam& team) const
{
    return static_cast<int32_t>(
        std::ranges::count_if(SessionManager->GetPlayers(nullptr), [&team](const std::shared_ptr<MCFidpPlayer>& player)
                              { return player->HasPlayerNumber && CommandsFor(player->PlayerNumber, team); }));
}

int32_t MCMultiPlayer::EmptySideResult() const
{
    constexpr int32_t InnerSphereWins = 1;
    constexpr int32_t ClansWin = 2;

    // (Everyone who started it is still here: nothing to look at, as on nearly every turn.)
    if (ScenarioResult != 0 || SessionManager == nullptr || InnerSphereTeam() == nullptr || ClanTeam() == nullptr ||
        MCCoopIds::InForce() || MCCoopSession::Playing() ||
        SessionManager->GetPlayers(nullptr).size() >= NamesAtStart.size())
    {
        return 0;
    }

    const int32_t innerSphere = PlayersLeftOn(*InnerSphereTeam());
    const int32_t clans = PlayersLeftOn(*ClanTeam());

    if (innerSphere + clans < 2 || (innerSphere != 0 && clans != 0))
    {
        return 0;
    }

    const std::shared_ptr<MCTeam> gone = innerSphere == 0 ? InnerSphereTeam() : ClanTeam();
    const bool played =
        std::ranges::any_of(NamesAtStart, [&gone](const auto& player) { return CommandsFor(player.first, *gone); });
    return !played ? 0 : clans == 0 ? InnerSphereWins : ClansWin;
}

bool MCMultiPlayer::BattleJustStarted() const
{
    // (InMission stays through the results, and the battle's time as it was.)
    return InMission && EventsToMissionResultsScreen == 0 && !MCCoopIds::InForce() && ScenarioTime < JustStartedSeconds;
}

bool MCMultiPlayer::AllPlayersCheckedIn()
{
    return std::ranges::all_of(SessionManager->GetPlayers(nullptr),
                               [this](const auto& player)
                               {
                                   // Port-only (Redux HD): one the host removed is waited out, never taken into battle
                                   // (nor with its number gone already, as where its link was given up meanwhile).
                                   if (player->Removed)
                                   {
                                       return false;
                                   }

                                   if (!player->HasPlayerNumber)
                                   {
                                       return true;
                                   }

                                   Assert(player->PlayerNumber >= 0 && player->PlayerNumber <= 5, 0,
                                          "Invalid player number");
                                   return PlayerCheckedIn[player->PlayerNumber] != 0;
                               });
}

int32_t MCMultiPlayer::CoopOthersTons() const
{
    // Out of the room: BRIEFING's EXIT leaves the session while the briefing is still drawn on its way out, and no one
    // else's drop is the team's then.
    const std::shared_ptr<MCFidpPlayer> self = SessionManager->MyPlayer();

    if (self == nullptr)
    {
        return 0;
    }

    int32_t tons = 0;

    // A player who left the team is no longer in it, nor its drop in the pool; one gone since the host's word to load
    // has units in the mission all the same (Redux HD).
    for (const auto& [player, dropped] : CoopDropTons)
    {
        if (player != self->Id && (IsMyTeammate(player) || MCCoopSession::InRoster(player)))
        {
            tons += dropped;
        }
    }

    return tons;
}

void MCMultiPlayer::ClearCheckIn(uint32_t playerID)
{
    for (int32_t& checkedIn : PlayerCheckedIn)
    {
        if (checkedIn == static_cast<int32_t>(playerID))
        {
            checkedIn = 0;
        }
    }
}

void MCMultiPlayer::SetServer(uint32_t newServerID)
{
    ServerID = newServerID;
    const bool wasServer = IsServer;
    IsServer = SessionManager->IsHost;

    if (IsServer && !wasServer)
    {
        const std::shared_ptr<MCFidpPlayer> me = SessionManager->MyPlayer();
        HandleOwnMessages = true;
        // Port-only (the WIP 15 review): the name in the chat's 1998 bytes, as a said line's sender's (MCChatView).
        SendChat(0, MCFormatPrintf(LoadGameString(0x378, 0xfe).c_str(), MCChatView::AsNameBytes(me->Name).c_str()),
                 MCChatKind::Notice);
        HandleOwnMessages = false;

        // Port fix (Redux HD): who is ready in the planning stays known: none says so again to a new server, as they do
        // that they have loaded.
        if (!InLogistics || PrepareScenarioReceived)
        {
            PlayerCheckedIn.fill(0);
        }
    }

    if (InMission && IsServer && !wasServer)
    {
        TakeOverMovers(*this);
    }
}

void MCMultiPlayer::TakeOverAtStart()
{
    if (!IsServer)
    {
        return;
    }

    const bool loadedAsGuest = std::ranges::any_of(std::span(MoverRoster).first(static_cast<size_t>(NumMovers)),
                                                   [](const std::weak_ptr<MCMover>& held)
                                                   {
                                                       const std::shared_ptr<MCMover> mover = LockObject(held);
                                                       return mover != nullptr && mover->Control != nullptr &&
                                                              mover->Control->GetControlClass() == NetworkControl;
                                                   });

    if (loadedAsGuest)
    {
        SDL_Log("MultiPlayer: this game became the server while the battle loaded: it runs every unit from the start");
        TakeOverMovers(*this);
    }
}

void MCMultiPlayer::EndCoopMissionHostGone(uint32_t playerID, const std::shared_ptr<MCFidpPlayer>& leaving,
                                           std::string_view role)
{
    SDL_Log("Co-op: %s (player %u), the mission's %.*s, has left: the mission ends here, its progress lost",
            leaving != nullptr ? leaving->Name.c_str() : "a player gone", playerID, static_cast<int>(role.size()),
            role.data());
    Mission()->EndScenarioRequested = EndFromNetwork;
    CoopHostGone = true;
    MCCoopMission::HostGone();

    // Each game says it for itself (the original's "... has left the game."), no server being left to say it.
    if (leaving != nullptr)
    {
        ShowChat(MCFormatPrintf(LoadGameString(PlayerLeftString, PlayerLeftStringLength).c_str(),
                                MCChatView::AsNameBytes(leaving->Name).c_str()),
                 MCChatKind::Notice);
    }
}

void MCMultiPlayer::CheckCoopHostLink()
{
    if (!InMission || IsServer || CoopHostGone || EventsToMissionResultsScreen != 0 || !MCCoopIds::InForce() ||
        SessionManager == nullptr || SessionManager->DirectPlay == nullptr ||
        !SessionManager->DirectPlay->RollingOver())
    {
        return;
    }

    // The session's host is the mission's (a co-op room's host hosts its missions); still in the session's list, its
    // leave not yet heard.
    EndCoopMissionHostGone(HostID, SessionManager->GetPlayer(HostID), HostRole);
}

void MCMultiPlayer::WatchHost(uint64_t now)
{
    // Longer than this between two frames, this game itself stood still, with nothing read meanwhile.
    constexpr uint64_t StoodStillMs = 500;
    const std::shared_ptr<MCFidpPlayer> host =
        SessionManager != nullptr ? SessionManager->GetPlayer(ServerID) : nullptr;

    if (host == nullptr || !InMission || IsServer || CoopHostGone || ScenarioResult != 0 ||
        EventsToMissionResultsScreen != 0)
    {
        HostSilence = {};
        return;
    }

    // The game that runs the battle, another player's once the host has left (SetServer).
    if (std::exchange(host->Heard, false) || HostSilence.Host != ServerID)
    {
        HostSilence = {.Host = ServerID, .Since = now, .LookedAt = now};
        return;
    }

    // One line for one silence: what it said before goes as this comes.
    const auto say = [this](std::string_view text)
    {
        if (HostSilence.Line.has_value())
        {
            Chat.TakeBack(*HostSilence.Line);
        }

        HostSilence.Line = ShowChat(text, MCChatKind::Notice);
    };

    if (const MCHostLink link = SessionManager->HostLink(); link != MCHostLink::Up)
    {
        if (link == MCHostLink::Reconnecting && !std::exchange(HostSilence.SaidReconnecting, true))
        {
            say(MCChatView::AsNameBytes(MCRoomEnd::ReconnectingLine()));
        }

        return;
    }

    if (now - HostSilence.LookedAt > StoodStillMs)
    {
        HostSilence.Since = now;
    }

    HostSilence.LookedAt = now;

    if (!HostSilence.Said && now - HostSilence.Since >= HostSilentMs)
    {
        HostSilence.Said = true;
        SDL_Log("MultiPlayer: nothing from player %u, whose game runs the battle, for %llu ms: the chat says it waits",
                ServerID, static_cast<unsigned long long>(now - HostSilence.Since));
        say(std::format("Waiting for {}'s game.", MCChatView::AsNameBytes(host->Name)));
    }
}

bool MCMultiPlayer::MatchPlansOn(uint32_t leaving) const
{
    return !LaunchedFromLobby ||
           (!MCCoopSession::Playing() &&
            (BothTeamsHavePlayers(leaving) ||
             std::ranges::any_of(OtherPlayers(*SessionManager), [this](uint32_t player)
                                 { return (FeaturesOf(player) & MCMatchFeature::FromMenus) != 0; })));
}

void MCMultiPlayer::PlayerLeftGame(uint32_t playerID, bool heldSession)
{
    // Port-only (Redux HD): the session's host and server before this leave moves them (a co-op mission's end, below).
    const uint32_t hostId = HostID;
    const uint32_t serverId = ServerID;
    // Port-only (Redux HD): the room's host gone: the player its set-up named, or the one whose machine held the session (a
    // set-up that never came names nobody). Never by the server's number alone, which 0.9.3's host moves at START.
    const bool hostGone = playerID == hostId || heldSession;

    // Port (personal): the match's report counts the players lost (main/MCTelemetry.h).
    MCTelemetry::PlayerLost();

    if (SessionManager->CurrentConnection != MCNetProtocol::Lobby)
    {
        NumLanPlayers--;
    }

    // Port fix (Redux HD): the host gone from a rematch's next session this game has only just followed it to, before its
    // number there came, and the session its machine's to run now: its game doesn't know who else is in it, by which
    // numbers, nor what they play, so it can't host it. Lost, as one nobody takes over is. It stayed, its REMATCH opening
    // a room without a host.
    if (heldSession && MCRoomEnd::InNextSession() && !SessionManager->HasPlayerNumber &&
        SessionManager->HubPlayer() == SessionManager->MyPlayerID)
    {
        const std::shared_ptr<MCFidpPlayer> host = SessionManager->GetPlayer(playerID);
        MCRoomEnd::HostLeft(host != nullptr ? std::optional(host->Name) : std::nullopt);
        HandleLocalPlayerRemoved();
        return;
    }

    if (EventsToMissionResultsScreen != 0)
    {
        // Port-only (SPEC-rematch.md): the room's host gone, from the match's session or the room's next: this game may
        // host it now, still on its results, and a player who joins before its room opens is set up by it as by any host
        // (HandleSysCreatePlayer). Not in a session whose server an earlier build's host moved: it has gone to one game,
        // the match to another, and neither can host the room alone.
        if (hostGone)
        {
            HostLeft = true;

            if (SessionManager->HubPlayer() == SessionManager->ServerID)
            {
                TakeSessionHost();
            }
        }

        return;
    }

    const bool wasServer = IsServer;
    const bool wasHost = IsHost;
    // Port-only (Redux HD): the leaver's number, for the handover below (the session keeps the player until the leave is
    // handled, its number no longer counted).
    const std::shared_ptr<MCFidpPlayer> leaving = SessionManager->GetPlayer(playerID);
    const int32_t leaverNumber = leaving != nullptr ? leaving->PlayerNumber : -1;

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op mission's host's game (or the server's)
    // gone mid-mission ends the mission on every game, nothing but its progress lost: no game takes it over (its units,
    // its script from the start), as a match's new server does below. Any player hosts it again from its briefing with
    // the copy kept before it (MCCoopSession::HostKept).
    if (InMission && MCCoopIds::InForce() && (playerID == hostId || playerID == serverId))
    {
        // Already ended here when this game's link to the host closed (CheckCoopHostLink).
        if (!CoopHostGone)
        {
            EndCoopMissionHostGone(playerID, leaving, playerID == hostId ? HostRole : ServerRole);
        }

        return;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op campaign's planning ends on every game as its
    // host leaves: the campaign is the host's, and no other game answers an order, so the guests left waited on no one.
    // Each keeps the host's last save, to host it again. A launcher's game ends as its host leaves anyway
    // (MCLogistics::HandleLostPlayer). With the mission loading, its screens gone, the loss waits for the scenario as a
    // session's does (TakeHeldSessionLoss): the planning's way out crashed there, a launcher's game waited for good.
    if (InLogistics && !InMission && PrepareScenarioReceived && playerID == hostId && MCCoopSession::Playing())
    {
        SDL_Log("Co-op: player %u, the mission's host, has left as it loads: it ends here once loaded", playerID);
        MCRoomEnd::HostLeft(leaving != nullptr ? std::optional(leaving->Name) : std::nullopt);
        SessionLostHeld = true;
        return;
    }

    if (InLogistics && !InMission && playerID == hostId && !LaunchedFromLobby && MCCoopSession::Playing())
    {
        // Port fix: the line said over the remade screens (the games screen, or a dialog) in UTF-8, as GuestLine's: the
        // name as typed, not in the chat's bytes (a ™ there wasn't UTF-8).
        const std::string line =
            leaving != nullptr
                ? MCFormatPrintf(MCChatView::AsUtf8(LoadGameString(PlayerLeftString, PlayerLeftStringLength)).c_str(),
                                 leaving->Name.c_str())
                : MCRoomEnd::GuestLine();
        SDL_Log("Co-op: player %u, the planning's host, has left: the planning ends here", playerID);
        LeaveUnloadedMatch(line);
        return;
    }

    if (hostGone)
    {
        HostLeft = true;
        TakeSessionHost();
    }

    if (SessionManager->IsHost)
    {
        IsServer = true;

        // Port (personal): a player away updating hasn't left: the room was told it is updating (network/MCLobbyUpdate.h).
        if (const auto player = SessionManager->GetPlayer(playerID);
            player != nullptr && !MCLobbyUpdate::LeftToUpdate(playerID))
        {
            HandleOwnMessages = true;
            // Port-only (Redux HD): marked the game's notice, as is the new server's line (MCChatKind); the name in the
            // chat's 1998 bytes (the WIP 15 review), as a said line's sender's.
            SendChat(0,
                     MCFormatPrintf(LoadGameString(PlayerLeftString, PlayerLeftStringLength).c_str(),
                                    MCChatView::AsNameBytes(player->Name).c_str()),
                     MCChatKind::Notice);

            // Port-only (Redux HD): the new server says so on a line of its own, the original's for a new server
            // (SetServer's, as DirectPlay's games said it), where the original ran "I have become the server." on.
            if (!wasServer)
            {
                SendChat(0, LoadGameString(0x378, 0xfe), MCChatKind::Notice);
            }

            HandleOwnMessages = false;
        }
    }

    // Port-only (Redux HD): said by a player already in the battle too: its server may have gone as it started it, the new
    // one, which never heard the start, waiting for every player's. Not before this game's own load begins, the new
    // server's or a guest's: it says so as that ends, and a start sent earlier passed it over.
    if (playerID == serverId &&
        ((InLogistics && PrepareScenarioReceived && Scenario() != nullptr) || (!IsServer && BattleJustStarted())))
    {
        SendPlayerCheckIn();
    }

    if (IsHost && !wasHost && InLogistics && PrepareScenarioReceived && !InMission)
    {
        SendPrepareScenarioAgain(playerID);
    }

    ServerID = SessionManager->ServerID;

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Leaving"): a co-op mission, or its planning, goes on without a
    // guest who left, its units handed to a teammate (below), the host alone too, where a match down to one player (a
    // launcher's to two) ends.
    const bool coopGoesOn = MCCoopIds::InForce() || MCCoopSession::Playing();

    // (Port fix, Redux HD: a match whose end was heard ends by its result, not by who has gone since.)
    if (ScenarioResult == 0 && !coopGoesOn && (!LaunchedFromLobby ? NumPlayers() < 2 : NumPlayers() == 2))
    {
        Mission()->EndScenarioRequested = EndFromNetwork;
    }

    if (InMission)
    {
        if (IsServer && !wasServer)
        {
            TakeOverMovers(*this);
        }

        // Port-only (Redux HD): the server hands the player's units on to a teammate still playing; so does a game that
        // has just become the server (network/MCMechHandover.h).
        if (IsServer)
        {
            MCMechHandover::HandOn(*this, leaverNumber);
        }

        return;
    }

    if (!InLogistics)
    {
        // Port (personal): a player restarting into an update comes back (network/MCLobbyUpdate.h); gone meanwhile, it
        // no longer counts for START.
        MCLobbyUpdate::PlayerLeft(playerID);

        // The room (CHOOSE MAP over it too).
        if (MCMenuScreens::Top() == MCMenuScreens::Room() && !MCLobbyUpdate::LeftToUpdate(playerID))
        {
            // Port-only (the personal build): the room goes on without the player, who is taken off every game's
            // screen (the host's chat said it left); a host left alone waits for others. The original ended the room
            // for everyone ("... has left the game").
            GlobalLog()->Room.RemovePlayer(playerID);

            // Port-only (Redux HD): the room's host gone, its session rolled over to this game (MCDirectPlay.h): the
            // room is this game's now, as everyone picked it.
            if (IsHost && !wasHost && MCMenuScreens::Top() == MCMenuScreens::Room())
            {
                GlobalLog()->Room.TakeOverRoom(leaving != nullptr ? std::string_view(leaving->Name)
                                                                  : std::string_view());
            }
        }

        return;
    }

    if (GlobalLog() != nullptr)
    {
        bool onHomeTeam = false;

        if (const auto team = std::ranges::find(PlayerTeams, playerID, &MCMPPlayerTeam::PlayerID);
            team != PlayerTeams.end())
        {
            onHomeTeam = static_cast<uint32_t>(team->Team) == HomeTeamGroupID;
        }

        GlobalLog()->HandleLostPlayer(playerID, onHomeTeam ? 1 : 0);
    }

    // Port fix (Redux HD): the player gone may have been the last not ready, whose ready message every other's locked drop
    // waited on: looked at again next frame, once the session no longer counts it (a new host's game too, which knows who
    // is ready as every game does). A match of launchers' games alone, a team of it empty, ends here instead
    // (HandleLostPlayer).
    PrepareWaits =
        (coopGoesOn || MatchPlansOn(playerID)) && (PrepareWaits || (IsHost && InLogistics && !PrepareScenarioReceived));

    if (IsServer && AllPlayersCheckedIn() && PrepareScenarioReceived)
    {
        HandleOwnMessages = true;
        SendStartScenario(PlayerCheckedIn, "");
        HandleOwnMessages = false;
    }
}

void MCMultiPlayer::TakeRoomOptions()
{
    // Its own from before the first room it took over, for the next game it joins or hosts (MCGameJoin::Begin).
    if (!OptionsBeforeTakeOver.has_value())
    {
        OptionsBeforeTakeOver = OwnOptions;
    }

    // The host's choices were what the room played, as far as every game in it plays them; this game's own (its command
    // line's) are no longer the room's, and what the room played is this host's own now, the rows another map leaves out
    // starting at it (the room's map gave its starting values already, its host's taking them, and loads again once the
    // room is this game's). Taken at once: the next frame's tend sends the match options of a game that hosts
    // (UpdateMatchOptions), which would send this game's own as the room's.
    MatchOptions = Played;
    OwnOptions = Played;
    MapOptionsFrom = RoomMap.Packet;
}

void MCMultiPlayer::TakeSessionHost()
{
    const bool wasHost = IsHost;
    IsHost = SessionManager->IsHost;
    IsServer = SessionManager->IsHost;
    ServerID = SessionManager->ServerID;
    HostID = SessionManager->ServerID;

    if (IsHost && !wasHost)
    {
        TakeRoomOptions();

        // Port fix (Redux HD): a launcher's game that has become the host tells the room it takes no REMATCH for every
        // player (SendPlayersRules): as a guest it said it does.
        if (LaunchedFromLobby)
        {
            SendPlayersRules();
        }
    }

    // Port fix (Redux HD): the new host is told this game's room is open, as the last one was: it may be on its results
    // still, where no one's word had reached it.
    if (!IsHost && MCMenuScreens::Top() == MCMenuScreens::Room())
    {
        GlobalLog()->Room.TellOpen();
    }

    // Port-only (Redux HD): a choice made while the last host was going went with it, for whoever hosts now.
    MCRematch::TellAgain();

    if (!IsHost || AllPlayerGroupID != 0)
    {
        return;
    }

    // The old host went before it had set this game up. The groups it made are the session's still, by their names.
    const auto named = [this](std::string_view name)
    {
        const auto group = std::ranges::find(SessionManager->Groups, name, &MCFidpGroup::Name);
        return group != SessionManager->Groups.end() ? (*group)->Id : 0;
    };

    if (named(AllPlayerGroupName) != 0)
    {
        SDL_Log("MultiPlayer: hosting the session without its old host's set-up: its groups by their names");
        MCMPPlayerSetupMessage setup{};
        setup.Header = GuaranteedHeader(MCMPMessageType::PlayerSetup);
        setup.AllPlayerGroupID = named(AllPlayerGroupName);
        setup.InnerSphereGroupID = named(InnerSphereGroupName);
        setup.ClanGroupID = named(ClanGroupName);
        HandleAppPlayerSetup(HostID, LinkupBytes(setup));
    }
}

void MCMultiPlayer::LeaveSession()
{
    SessionManager->LeaveSession();
    InitStartupParameters();
    // Port-only (Redux HD): what its players' builds can do goes with it: the next room's say for themselves.
    ForgetPlayersRules();
    // Port-only (Redux HD): no report is owed the host left, nor an inquiry held for its players.
    OwedReport.reset();
    HeldInquiry.reset();
    // Port-only (Redux HD): a READY goes with the match, at once: a co-op guest's seat stays in the planning until the
    // screens have changed, and its orders' answers, taken by then, said ready for a player no longer here.
    MCDeploy::SetLocked(false);
}

void MCMultiPlayer::ResetForNewGame()
{
    if (HomeTeamGroupID != 0)
    {
        SessionManager->RemovePlayerFromGroup(HomeTeamGroupID, 0);
    }

    // Port fix (Redux HD): the session's lock was the match's. A guest whose launcher started its game kept it back in the
    // room, and listed the room in battle once it was left to it.
    if (SessionManager != nullptr)
    {
        SessionManager->ForgetLock();
    }

    ClearMatch();
}

void MCMultiPlayer::ClearMatch()
{
    Match = {};
    HomeTeamGroupID = 0;
    EnemyTeamGroupID = 0;
    NumLocalMovers = 0;
    NumMovers = 0;
    NumTurrets = 0;
    TurretRoster.clear();
    HandleOwnMessages = false;
    HostLeft = false;
    HomeTeam = -1;
    PlayerCheckedIn.fill(0);
    PrepareWaits = false;
    CoopRoster.reset();
    PlayerMoverRoster = {};
    InLogistics = false;
    InMission = false;
    PrepareScenarioReceived = false;
    SessionLostHeld = false;
    ScenarioResult = 0;
    HostSilence = {};
    MoverRoster.fill({});
    CoopCars.clear();
    PlayerTeams = {};
    NextMoverUpdateTime = 0.0f;
    LastMoverUpdateTime.reset();
    MoverUpdateSequence = 0;
    NextTurretUpdateTime = 0.0f;
    TurretUpdateSequence = 0;
    NextWorldStateUpdateTime = 0.0f;
    NextEarlyShotsTime = 0.0f;
    CoopCheck = {};
    CoopDropTons.clear();
    CoopDropSent.reset();
    WeaponHitChunks.clear();
    WorldStateChunks.clear();
}

void MCMultiPlayer::InitStartupParameters()
{
    ClearMatch();
    AllPlayerGroupID = 0;
    InnerSphereGroupID = 0;
    ClanGroupID = 0;
    ServerID = 0;
    HostID = 0;
    IsHost = false;
    IsServer = false;
    CheckInId = -1;
    NumLanPlayers = 1;
    SessionName.clear();
    PlayerName.clear();
    // Port-only (Redux HD): the next room's map says its own needs and settings.
    RoomNeeds = {};
    RoomMap = {};
}

void MCMultiPlayer::StartGuaranteedMessage(MCMPMessageType type)
{
    MCFIGuaranteedMessageHeader header;
    header.Header = GuaranteedHeader(type);
    PutMessage(header);
}

void MCMultiPlayer::StartPlainMessage(MCMPMessageType type)
{
    PutMessage(PlainHeader(type));
}

// ---- the lobby's status dialog -------------------------------------------------------------------------------------

void ShowPlayerLeft(std::string_view name)
{
    const std::string reason = LoadGameString(!LaunchedFromLobby ? 0x35f : 0x365, 0xfe);
    MCMenuDialog& dialog = *GlobalLog()->Message;
    dialog.SetText(std::format("{} {}", name, reason));
    dialog.SetTwoButton(false);
    dialog.Callback = CancelBool;
    dialog.Ok.Exec = nullptr;
    dialog.Ok.SetPictures("bh_okay.tga", "bg_okay.tga");
    dialog.Ok.Disabled = false;
    dialog.Timeout = 15000;
    dialog.Activate();
}

void ShowOkDialog(MCMenuDialog& dialog, std::string_view text, std::function<void()> exit)
{
    dialog.SetText(text);
    dialog.SetTwoButton(false);
    dialog.Callback = nullptr;
    dialog.Ok.Exec = std::move(exit);
    dialog.Ok.SetPictures("bh_okay.tga", "bg_okay.tga");
    dialog.Ok.Disabled = false;
    dialog.Activate();
}

void ShowWaitingDialog(std::string_view text)
{
    if (GlobalLog() == nullptr)
    {
        return;
    }

    // Port-only (SPEC-menus.md's stage 3): the remade dialog's wait, in the message's place; the message's Deactivate
    // ends it (MCMenuDialog::Deactivate).
    MCRmlDialogs::Waiting(text);
}

void ShowConnectStatus()
{
    ShowWaitingDialog(LoadGameString(0x354, 0xfe));
    UpdateDisplay(false, false, 0, false, 0);
}

void DestroyConnectStatusWindow()
{
    if (GlobalLog() == nullptr)
    {
        return;
    }

    MCMenuDialog& dialog = *GlobalLog()->Message;
    dialog.Deactivate(0);
    dialog.Ok.Shown = true;
    dialog.Cancel.Shown = true;
    dialog.SetTwoButton(true);
}

int32_t LoadMultiplayerGameSystem(MCFitIniFile& file)
{
    if (const int32_t result = file.SeekBlock("Multiplayer"); result != 0)
    {
        return result;
    }

    const MCFitResult<float> warp = file.Read<float>("WarpFactor");

    if (warp.has_value())
    {
        WarpFactor = *warp;
        return 0;
    }

    if (warp.error() == MCFitError::VariableNotFound)
    {
        WarpFactor = 0.0f;
    }

    return std::to_underlying(warp.error());
}
