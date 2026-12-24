#include "stdafx.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "ai/MCScenarioMap.h"
#include "ai/MCTacticalOrder.h"
#include "camera/MCCamera.h"
#include "engine/MCElementBuffer.h"
#include "engine/MCVfxElement.h"
#include "iface/MCBattleModel.h"
#include "iface/MCCommandParser.h"
#include "iface/MCMechBar.h"
#include "iface/MCTacticalInterface.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "main/MCGameContext.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMatchFeatures.h"
#include "network/MCMechHandover.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCMultiPlayerMessages.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectType.h"
#include "terrain/MCTerrain.h"

// Port-only (Redux HD): a dropped player's units handed to a teammate still playing (network/MCMechHandover.h).

using MCMechHandover::MCHanded;
using MCMechHandover::MCTaker;

namespace
{
    /// <summary>A roster's slots from <paramref name="first"/> to its last.</summary>
    std::vector<int32_t> SlotsFrom(int32_t first)
    {
        std::vector<int32_t> slots;

        for (int32_t slot = first; slot < MCMultiPlayer::MaxLocalMovers; slot++)
        {
            slots.push_back(slot);
        }

        return slots;
    }

    /// <summary>A handover message as the network carries it: player <paramref name="leaver"/>'s <paramref name="units"/>.</summary>
    std::vector<uint8_t> HandoverBytes(int32_t leaver, std::initializer_list<MCHanded> units)
    {
        MCMPHandoverMessage message;
        message.Header = GuaranteedHeader(MCMPMessageType::Handover);
        message.Leaver = static_cast<int8_t>(leaver);

        for (const MCHanded& unit : units)
        {
            message.Units[message.Count++] = {.Part = static_cast<uint16_t>(unit.Part),
                                              .Player = static_cast<int8_t>(unit.Player),
                                              .Slot = static_cast<int8_t>(unit.Slot)};
        }

        std::vector<uint8_t> bytes(sizeof(message));
        std::memcpy(bytes.data(), &message, sizeof(message));
        return bytes;
    }

    /// <summary>The units a handover message (<paramref name="bytes"/>) hands on.</summary>
    std::vector<MCHanded> HandedIn(std::span<const uint8_t> bytes)
    {
        const auto message = ReadLinkupMessage<MCMPHandoverMessage>(bytes);
        std::vector<MCHanded> units;

        for (const MCMPHandoverMessage::Unit& unit :
             std::span(message.Units).first(std::min<size_t>(message.Count, message.Units.size())))
        {
            units.push_back({.Part = unit.Part, .Player = unit.Player, .Slot = unit.Slot});
        }

        return units;
    }

    /// <summary>Hands <paramref name="bytes"/> to the game as a message from player <paramref name="fromID"/>.</summary>
    void Deliver(uint32_t fromID, std::span<const uint8_t> bytes)
    {
        MCFidpMessage msg(0, 0x200);
        msg.FromID = fromID;
        msg.SetMessageBuffer(bytes);
        MultiPlayerApplicationCallback(msg);
    }

    /// <summary>A mech with part id <paramref name="part"/>, its commander <paramref name="commander"/>.</summary>
    std::shared_ptr<MCBattleMech> Mech(int32_t part, int32_t commander)
    {
        auto mech = std::make_shared<MCBattleMech>();
        mech->MCBaseObject::SetPartId(part);
        mech->SetCommanderId(commander);
        return mech;
    }
}

/// <summary>
/// The server hands a dropped player's units to the teammate with the fewest units still in the fight, ties to the
/// lowest player number, into its free slots first to last; those that don't fit go to the next by the same rule, and
/// any left after that stay. With no teammate able, nothing is handed.
/// </summary>
TEST_CASE("mech handover: the teammate with the fewest units takes them, ties to the lowest number, the rest the next")
{
    const std::array<int32_t, 5> parts = {600, 601, 602, 603, 604};
    // ANN (1) commands three units, EVE (4) and DAN (3) two each; DAN has two free slots, EVE ten.
    const std::vector<MCTaker> takers = {
        MCTaker{.Player = 1, .Units = 3, .FreeSlots = SlotsFrom(3)},
        MCTaker{.Player = 4, .Units = 2, .FreeSlots = SlotsFrom(2)},
        MCTaker{.Player = 3, .Units = 2, .FreeSlots = {4, 9}},
    };

    CHECK((MCMechHandover::Plan(parts, takers) ==
           std::vector<MCHanded>{{600, 3, 4}, {601, 3, 9}, {602, 4, 2}, {603, 4, 3}, {604, 4, 4}}));

    // One free slot among the teammates: one goes, the rest stay.
    const std::vector<MCTaker> full = {MCTaker{.Player = 2, .Units = 11, .FreeSlots = {11}}};
    CHECK((MCMechHandover::Plan(parts, full) == std::vector<MCHanded>{{600, 2, 11}}));
    CHECK(MCMechHandover::Plan(parts, {}).empty());
    CHECK(MCMechHandover::Plan({}, takers).empty());
}

/// <summary>
/// Every game takes the server's handover (only the server's) and moves the units into their new slots, the dropped
/// player's left empty; the receiver's game makes them its own, by those slots, as its orders name them, and the
/// server finds them there; any other game leaves them its player's as they were. The units keep their commander. A
/// unit the dropped player's roster doesn't hold, or a slot already taken, is skipped; the server takes no handover.
/// </summary>
TEST_CASE("mech handover: every game moves the units the server names into their new slots, the receiver's its own")
{
    constexpr uint32_t ServerId = 7;
    constexpr uint32_t OtherId = 9;
    constexpr int32_t Ann = 1;
    constexpr int32_t Bob = 2;

    // ANN's game (the receiver), then SALLY's (player 0, another's).
    for (const int32_t me : {Ann, 0})
    {
        MCTestContextScope scope;
        scope.Context().SetScenario(std::make_unique<MCScenario>());
        scope.Context().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
        MCMultiPlayer& game = *scope.Context().MultiPlayer();
        NumLanPlayers = 3;
        game.InMission = true;
        game.ServerID = ServerId;
        game.CheckInId = me;

        const std::shared_ptr<MCBattleMech> annMech = Mech(MCMover::FirstPartId, Ann);
        const std::shared_ptr<MCBattleMech> bobFirst = Mech(MCMover::FirstPartId + 1, Bob);
        const std::shared_ptr<MCBattleMech> bobSecond = Mech(MCMover::FirstPartId + 2, Bob);
        const std::shared_ptr<MCBattleMech> bobWreck = Mech(MCMover::FirstPartId + 3, Bob);
        bobWreck->Status = 2;
        game.AddToPlayerMoverRoster(Ann, annMech);
        game.AddToPlayerMoverRoster(Bob, bobFirst);
        game.AddToPlayerMoverRoster(Bob, bobSecond);
        game.AddToPlayerMoverRoster(Bob, bobWreck);

        if (me == Ann)
        {
            game.AddToLocalMovers(annMech);
        }

        // What BOB's leave hands on: those still in the fight.
        CHECK((MCMechHandover::UnitsToHand(game, Bob) == std::vector<int32_t>{bobFirst->PartId, bobSecond->PartId}));

        // The host has told of the first's forty-first order, and has gone round to the second's first again.
        constexpr int32_t LastTold = 41;
        constexpr int32_t LastNumber = 255;
        const auto firstPilot = std::make_shared<MCMechWarrior>();
        const auto secondPilot = std::make_shared<MCMechWarrior>();
        bobFirst->Pilot = firstPilot;
        bobSecond->Pilot = secondPilot;
        firstPilot->UpdateClientOrderQueue(LastTold);
        secondPilot->UpdateClientOrderQueue(LastNumber);

        const std::vector<uint8_t> handover =
            HandoverBytes(Bob, {{bobFirst->PartId, Ann, 1}, {bobSecond->PartId, Ann, 2}});
        Deliver(OtherId, handover);
        CHECK(LockObject(game.PlayerMoverRoster[Bob][0]) == bobFirst);

        Deliver(ServerId, handover);
        CHECK(LockObject(game.PlayerMoverRoster[Bob][0]) == nullptr);
        CHECK(LockObject(game.PlayerMoverRoster[Bob][1]) == nullptr);
        CHECK(LockObject(game.PlayerMoverRoster[Bob][2]) == bobWreck);
        CHECK(LockObject(game.PlayerMoverRoster[Ann][0]) == annMech);
        CHECK(LockObject(game.PlayerMoverRoster[Ann][1]) == bobFirst);
        CHECK(LockObject(game.PlayerMoverRoster[Ann][2]) == bobSecond);
        CHECK(MCMechHandover::Commands(game, Ann, *bobFirst));
        CHECK(!MCMechHandover::Commands(game, Bob, *bobFirst));
        CHECK_EQ(bobFirst->GetCommanderId(), Bob);

        if (me == Ann)
        {
            CHECK_EQ(bobFirst->NetPlayerId, 1);
            CHECK_EQ(bobSecond->NetPlayerId, 2);
            CHECK(LockObject(game.LocalMovers[2]) == bobSecond);
            CHECK_EQ(game.NumLocalMovers, 3);

            // Her order names them as she has them; the server's roster finds them so.
            MCTacticalOrder order;
            order.Reset();
            order.SetGroupFlag(bobFirst->NetPlayerId, true);
            order.SetGroupFlag(bobSecond->NetPlayerId, true);
            std::array<std::shared_ptr<MCMover>, MCMultiPlayer::MaxLocalMovers> ordered{};
            std::shared_ptr<MCMover> point;
            CHECK_EQ(order.GetGroup(Ann, ordered, point), 2);
            CHECK(ordered[0] == bobFirst);
            CHECK(ordered[1] == bobSecond);

            CHECK_EQ(firstPilot->NextTacOrderId, LastTold + 1);
            CHECK_EQ(secondPilot->NextTacOrderId, 1);

            // The host's game runs on through what BOB had queued. Her orders are numbered on from the last of it the host
            // has told of: its word of the first of two waypoints she queues leaves both on her map, and of the second,
            // the second.
            constexpr int32_t BobsLast = LastTold + 2;
            firstPilot->UpdateClientOrderQueue(LastTold + 1);
            firstPilot->UpdateClientOrderQueue(BobsLast);

            for (int32_t wayPoint = 1; wayPoint <= 2; wayPoint++)
            {
                order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint);
                order.SetId(*firstPilot);
                CHECK_EQ(order.Id, BobsLast + wayPoint);
                REQUIRE_EQ(firstPilot->AddQueuedTacOrder(order), 0);
            }

            constexpr int32_t HersNext = BobsLast + 3;
            firstPilot->UpdateClientOrderQueue(BobsLast + 1);
            CHECK_EQ(firstPilot->QueuedOrders.Size(), 2);
            CHECK_EQ(firstPilot->NextTacOrderId, HersNext);
            firstPilot->UpdateClientOrderQueue(BobsLast + 2);
            CHECK_EQ(firstPilot->QueuedOrders.Size(), 1);
            CHECK_EQ(firstPilot->NextTacOrderId, HersNext);
        }
        else
        {
            CHECK_EQ(bobFirst->NetPlayerId, -1);
            CHECK_EQ(game.NumLocalMovers, 0);
        }

        // The wreck, to a slot taken (the rosters disagree), and a unit BOB no longer has: both skipped.
        Deliver(ServerId, HandoverBytes(Bob, {{bobWreck->PartId, Ann, 1}, {bobFirst->PartId, Ann, 3}}));
        CHECK(LockObject(game.PlayerMoverRoster[Bob][2]) == bobWreck);
        CHECK(LockObject(game.PlayerMoverRoster[Ann][3]) == nullptr);

        // The server moves them as it sends the handover: one from anyone else is dropped.
        game.IsServer = true;
        Deliver(ServerId, HandoverBytes(Bob, {{bobWreck->PartId, Ann, 4}}));
        CHECK(LockObject(game.PlayerMoverRoster[Bob][2]) == bobWreck);
        NumLanPlayers = 1;
    }
}

namespace
{
    /// <summary>The session the tests' matches play in.</summary>
    constexpr std::string_view MatchSession = "HANDOVER";
    /// <summary>The players a match's session holds.</summary>
    constexpr int32_t MatchPlaces = 6;

    /// <summary>A player of a test match: its number, its team, and the units of mission 1 it commands.</summary>
    struct MCForce
    {
        int32_t Player = 0;
        std::shared_ptr<MCTeam> Team;
        std::vector<int32_t> Parts;
    };

    /// <summary>
    /// Makes the booted mission a match on the loopback, hosted at <paramref name="port"/> by this game, player 0
    /// named <paramref name="name"/>: its game, the server. The match waits until <see cref="MakeMatch"/>.
    /// </summary>
    std::shared_ptr<MCMultiPlayer> HostMatch(std::string_view port, std::string_view name)
    {
        return MCTestGuest::HostMatch(port, name, MatchSession, MatchPlaces);
    }

    /// <summary>Has <paramref name="guest"/> join the match at <paramref name="port"/>; its player number (-1: none).</summary>
    int32_t JoinMatch(MCTestGuest::Guest& guest, std::string_view port)
    {
        MCSessionManager& session = *MultiPlayer()->SessionManager;

        if (!guest.Join(*session.DirectPlay, std::format("127.0.0.1:{}", port)))
        {
            return -1;
        }

        std::shared_ptr<MCFidpPlayer> player;
        MCTestGuest::SettleUntil(
            [&]
            {
                player = session.GetPlayer(guest.Id());
                return player != nullptr && player->HasPlayerNumber;
            });
        return player != nullptr && player->HasPlayerNumber ? player->PlayerNumber : -1;
    }

    /// <summary>
    /// Plays the match with <paramref name="forces"/>, as its load makes them: each player's commander (made, on its
    /// team, when the mission has none) leads its units in lance 0; every one is synchronised and in its player's
    /// roster, this game's player's its own; the mech bar shows this game's, the others' mechs kept aside for the
    /// results.
    /// </summary>
    void MakeMatch(MCMultiPlayer& game, std::span<const MCForce> forces)
    {
        for (uint32_t i = 1; i <= Scenario()->NumParts(); i++)
        {
            if (const auto mover = std::dynamic_pointer_cast<MCMover>(LockObject(Scenario()->Parts[i].Object)))
            {
                mover->NetPlayerId = -1;
            }
        }

        for (const MCForce& force : forces)
        {
            if (CommanderById(force.Player) == nullptr)
            {
                REQUIRE_EQ(NumCommanders(), force.Player);
                const auto commander = std::make_shared<MCCommander>(force.Player);
                commander->SetTeam(force.Team);
                Forces().Commanders.push_back(commander);
            }

            std::vector<std::shared_ptr<MCMover>> units;

            for (const int32_t part : force.Parts)
            {
                const std::shared_ptr<MCMover> unit = GetMoverFromPartId(part);
                REQUIRE(unit != nullptr);
                unit->SetCommanderId(force.Player);
                units.push_back(unit);
                game.AddToMoverRoster(unit);
                game.AddToPlayerMoverRoster(force.Player, unit);

                if (force.Player == game.CheckInId)
                {
                    game.AddToLocalMovers(unit);
                }
            }

            CommanderById(force.Player)->SetGroup(0, units, 0);
        }

        // The others' mechs kept aside (mission 1's clan vehicles have no icons: a match's players field none).
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        iface->EndScenario();
        HomeCommander()->AddToGui(1);

        for (const MCForce& force : forces)
        {
            for (const int32_t part : force.Parts)
            {
                if (const std::shared_ptr<MCMover> unit = GetMoverFromPartId(part);
                    force.Player != game.CheckInId && unit->ObjectClass == MCObjectClass::BattleMech)
                {
                    iface->AddMech(part, 0, unit->GetAwake() != 0, false);
                }
            }
        }

        iface->StartScenario();
        game.InMission = true;
    }

    /// <summary>The units on the mech bar, left to right.</summary>
    std::vector<int32_t> BarParts()
    {
        std::vector<std::shared_ptr<MCFriendlyMechIcon>> buttons = TacticalInterface()->MechBar->Buttons();
        std::ranges::sort(buttons, {}, [](const std::shared_ptr<MCFriendlyMechIcon>& button) { return button->X(); });
        std::vector<int32_t> parts;

        for (const std::shared_ptr<MCFriendlyMechIcon>& button : buttons)
        {
            parts.push_back(button->PartId);
        }

        return parts;
    }

    /// <summary>The units in player <paramref name="player"/>'s roster, by slot (0: none).</summary>
    std::array<int32_t, MCMultiPlayer::MaxLocalMovers> RosterParts(const MCMultiPlayer& game, int32_t player)
    {
        std::array<int32_t, MCMultiPlayer::MaxLocalMovers> parts{};

        for (size_t slot = 0; slot < parts.size(); slot++)
        {
            const std::shared_ptr<MCMover> unit = LockObject(game.PlayerMoverRoster[static_cast<size_t>(player)][slot]);
            parts[slot] = unit != nullptr ? unit->PartId : 0;
        }

        return parts;
    }

    /// <summary>How far apart <paramref name="a"/> and <paramref name="b"/> are on the ground.</summary>
    float GroundDistance(const MCVector3D& a, const MCVector3D& b)
    {
        return std::hypot(a.X - b.X, a.Y - b.Y);
    }

    /// <summary>A move order to <paramref name="goal"/>, as a click on the ground gives it.</summary>
    MCTacticalOrder MoveOrder(const MCVector3D& goal)
    {
        const MCWayPathPoint point{goal, false};
        MCTacticalOrder order;
        order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
        order.InitWayPath(std::span(&point, 1));
        order.MoveParams.Wait = 0;
        return order;
    }

    /// <summary>
    /// A move order to <paramref name="goal"/> from <paramref name="guest"/>'s game, player number
    /// <paramref name="player"/>, for its units in <paramref name="slots"/>, as it sends one to the server's.
    /// </summary>
    void SendMoveOrder(MCTestGuest::Guest& guest, int8_t player, std::span<const int32_t> slots, const MCVector3D& goal)
    {
        MCTacticalOrder order = MoveOrder(goal);

        for (const int32_t slot : slots)
        {
            order.SetGroupFlag(slot, true);
        }

        order.Pack();
        MCMPPlayerOrderMessage message{};
        message.Header = PlainHeader(MCMPMessageType::PlayerOrder);
        message.CheckInId = player;
        message.OrderParam1 = std::bit_cast<uint32_t>(goal.X);
        message.OrderParam2 = std::bit_cast<uint32_t>(goal.Y);
        message.PackedOrder = {order.Data[0], order.Data[1]};
        guest.SendTo(MultiPlayer()->SessionManager->MyPlayer()->Id, message);
    }

    /// <summary>Whether <paramref name="unit"/>'s pilot runs a player's move order.</summary>
    bool MovingOnOrders(MCMover& unit)
    {
        const std::shared_ptr<MCMechWarrior> pilot = unit.GetPilot();
        return pilot != nullptr && pilot->CurTacOrder.Code == MCTacticalOrderCode::MoveToPoint &&
               pilot->CurTacOrder.Origin == MCOrderOrigin::Player;
    }

    /// <summary>The ground a unit covers on its way, at the least, for the tests to call it moved.</summary>
    constexpr float MovedAtLeast = 20.0f;
}

/// <summary>
/// Mission 1 as a match of three on the loopback, this game its host and server: ANN (this game's player) and BOB on the
/// Inner Sphere's side, SALLY on the clan's. BOB's game drops mid-battle: the server hands his mechs to ANN, his only
/// teammate, into her free slots, and tells every game (SALLY's sees the message); its rosters move them, BOB's left
/// empty; they become ANN's own, joining her mech bar after her own mech; they keep BOB as their commander. Her move
/// order, given through the interface, moves them.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a dropped player's mechs go to his teammate's mech bar after her own, and her orders move them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr std::string_view port = "28941";
    const std::shared_ptr<MCMultiPlayer> game = HostMatch(port, "ANN");
    MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    REQUIRE_EQ(JoinMatch(sally, port), 1);
    REQUIRE_EQ(JoinMatch(bob, port), 2);

    const std::array forces = {MCForce{.Player = 0, .Team = InnerSphereTeam(), .Parts = {512}},
                               MCForce{.Player = 1, .Team = ClanTeam(), .Parts = {896, 908, 909}},
                               MCForce{.Player = 2, .Team = InnerSphereTeam(), .Parts = {513, 514}}};
    MakeMatch(*game, forces);
    sally.Watch(MCMPMessageType::Handover);
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    CHECK((BarParts() == std::vector<int32_t>{512}));
    MCTestGuest::Settle();

    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return !sally.Watched(MCMPMessageType::Handover).empty(); }));
    const std::vector<std::vector<uint8_t>> told = sally.Watched(MCMPMessageType::Handover);
    REQUIRE_EQ(told.size(), size_t{1});
    CHECK_EQ(int{ReadLinkupMessage<MCMPHandoverMessage>(told[0]).Leaver}, 2);
    const std::vector<MCHanded> handed = {{513, 0, 1}, {514, 0, 2}};
    CHECK((HandedIn(told[0]) == handed));

    CHECK((RosterParts(*game, 0) == std::array<int32_t, MCMultiPlayer::MaxLocalMovers>{512, 513, 514}));
    CHECK((RosterParts(*game, 2) == std::array<int32_t, MCMultiPlayer::MaxLocalMovers>{}));
    std::vector<std::shared_ptr<MCMover>> units;

    for (const MCHanded& unit : handed)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(unit.Part);
        REQUIRE(mover != nullptr);
        CHECK_EQ(mover->NetPlayerId, unit.Slot);
        CHECK_EQ(mover->GetCommanderId(), 2);
        units.push_back(mover);
    }

    REQUIRE(MCTestGuest::SettleUntil([&] { return !iface->MechBar->Dancing; }));
    CHECK((BarParts() == std::vector<int32_t>{512, 513, 514}));

    // ANN selects them and orders them toward the clan's Uller.
    const std::shared_ptr<MCMover> uller = GetMoverFromPartId(896);
    REQUIRE(uller != nullptr);
    const MCVector3D goal = uller->GetPosition();
    iface->ClearMechSelection();

    for (const std::shared_ptr<MCMover>& unit : units)
    {
        iface->SelectMech(unit->PartId);
        iface->CommandParser->AddSubject(unit->PartId);
    }

    std::vector<float> before;

    for (const std::shared_ptr<MCMover>& unit : units)
    {
        before.push_back(GroundDistance(unit->GetPosition(), goal));
    }

    REQUIRE(iface->CommandParser->SendTacOrder(MoveOrder(goal), true));
    MCTestGuest::Settle();

    for (size_t i = 0; i < units.size(); i++)
    {
        CHECK(MovingOnOrders(*units[i]));
        CHECK(GroundDistance(units[i]->GetPosition(), goal) < before[i] - MovedAtLeast);
    }

    sally.Leave();
}

namespace
{
    /// <summary>BOB's two 'Mechs: his lance's point and the other.</summary>
    constexpr int32_t BobsPoint = 513;
    constexpr int32_t BobsOther = 514;

    /// <summary>
    /// Mission 1 as a match of three at <paramref name="port"/>, this game (ANN) its host and server, BOB her teammate
    /// gone mid-battle and his lance's two 'Mechs hers.
    /// </summary>
    std::shared_ptr<MCMultiPlayer> MatchWithBobsMechs(std::string_view port, MCTestGuest::Guest& sally,
                                                      MCTestGuest::Guest& bob)
    {
        REQUIRE(MCTestGame::StartMission(1));
        const std::shared_ptr<MCMultiPlayer> game = HostMatch(port, "ANN");
        REQUIRE_EQ(JoinMatch(sally, port), 1);
        REQUIRE_EQ(JoinMatch(bob, port), 2);
        const std::array forces = {MCForce{.Player = 0, .Team = InnerSphereTeam(), .Parts = {512}},
                                   MCForce{.Player = 1, .Team = ClanTeam(), .Parts = {896, 908, 909}},
                                   MCForce{.Player = 2, .Team = InnerSphereTeam(), .Parts = {BobsPoint, BobsOther}}};
        MakeMatch(*game, forces);
        MCTestGuest::Settle();
        bob.Leave();
        REQUIRE(MCTestGuest::SettleUntil([] { return TacticalInterface()->Battle().FindUnit(BobsOther) != nullptr; }));
        REQUIRE(MCTestGuest::SettleUntil([] { return !TacticalInterface()->MechBar->Dancing; }));
        return game;
    }

    /// <summary>
    /// ANN picks both of BOB's 'Mechs, then <paramref name="lose"/> loses her the one that led his lance: the battle goes
    /// on, that one out of what she picked, the other still in it.
    /// </summary>
    void CheckHandedPointLost(std::string_view port, const std::function<void(MCBattleMech&)>& lose)
    {
        MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);
        MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
        const std::shared_ptr<MCMultiPlayer> game = MatchWithBobsMechs(port, sally, bob);
        const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
        const auto point = std::static_pointer_cast<MCBattleMech>(GetMoverFromPartId(BobsPoint));
        REQUIRE(point != nullptr);
        REQUIRE(point->GetPoint() == point);
        iface->ClearMechSelection();
        iface->SelectMech(BobsPoint);
        iface->SelectMech(BobsOther);
        lose(*point);
        CHECK(point->IsDisabled() != 0);
        CHECK(!iface->IsSelected(BobsPoint));
        CHECK(iface->IsSelected(BobsOther));
        MCTestGuest::Settle();
        CHECK(game->InMission);
        sally.Leave();
    }
}

/// <summary>
/// A handed 'Mech that led its old player's lance leads none of its new player's: its pilot ejecting takes it out of
/// what she picked, as any 'Mech's in no lance. Red before: the game looked for its lance past the four, and ended.
/// </summary>
TEST_CASE_ISOLATED("game: the pilot of a dropped player's lead 'Mech ejects and its new player's battle goes on")
{
    if (MCTestGame::Available())
    {
        CheckHandedPointLost("29803", [](MCBattleMech& mech) { mech.HandleEjection(); });
    }
}

/// <summary>The same 'Mech destroyed, once its wreck is down. Red before: as when its pilot ejects.</summary>
TEST_CASE_ISOLATED("game: a dropped player's lead 'Mech is destroyed and its new player's battle goes on")
{
    if (MCTestGame::Available())
    {
        CheckHandedPointLost("29805",
                             [](MCBattleMech& mech)
                             {
                                 mech.GetObjectType()->HandleDestruction(mech, 0);
                                 REQUIRE(MCTestGuest::SettleUntil([&mech] { return mech.WreckDone; }));
                             });
    }
}

/// <summary>
/// The waypoints ANN queues for one of BOB's 'Mechs are drawn while she has it picked, as her own 'Mech's are. Red
/// before: his showed none, though it walked them.
/// </summary>
TEST_CASE_ISOLATED("game: a dropped player's 'Mech shows its new player the waypoints it is given")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float Aside = 200.0f;
    MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    const std::shared_ptr<MCMultiPlayer> game = MatchWithBobsMechs("29807", sally, bob);
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    REQUIRE(!WaypointMarkerShapes().empty());

    // The waypoints' markers in the last frame drawn.
    const auto markers = []
    {
        size_t shown = 0;

        for (size_t i = 0; i < ElementList().MadeCount(); i++)
        {
            const auto* shape = dynamic_cast<const MCVfxElement*>(&ElementList().Made(i));
            shown += shape != nullptr && shape->ShapeTable.data() == WaypointMarkerShapes().data() ? 1 : 0;
        }

        return shown;
    };

    for (const int32_t part : {512, BobsPoint, BobsOther})
    {
        const MCTest::Scope scope(std::format("part {}", part));
        const std::shared_ptr<MCMover> mech = GetMoverFromPartId(part);
        REQUIRE(mech != nullptr);
        Eye()->ChangeTarget(mech, true);
        iface->ClearMechSelection();
        iface->SelectMech(part);

        for (const float away : {Aside, 2.0f * Aside})
        {
            MCVector3D goal = mech->GetPosition();
            goal.X += away;
            goal.Z = MCTerrain::GetTerrainElevation(goal);
            MCTacticalOrder order = MoveOrder(goal);
            order.Pack();
            REQUIRE_EQ(mech->GetPilot()->AddQueuedTacOrder(order), 0);
        }

        MCTestGame::RunFrame(1.0f / 15.0f);
        REQUIRE(mech->GetPilot()->GetTacOrderQueueSize() > 0);
        CHECK_EQ(markers(), static_cast<size_t>(mech->GetPilot()->GetTacOrderQueueSize()));
    }

    // (B1.) SALLY's, pointed at: her orders' waypoints are hers alone, her 'Mech's and her vehicle's. Red before: the
    // vehicle's were drawn.
    constexpr int32_t SallysMech = 896;
    constexpr int32_t SallysVehicle = 908;
    REQUIRE(std::dynamic_pointer_cast<MCGroundVehicle>(GetMoverFromPartId(SallysVehicle)) != nullptr);
    iface->ClearMechSelection();

    for (const int32_t part : {SallysMech, SallysVehicle})
    {
        const std::shared_ptr<MCMover> unit = GetMoverFromPartId(part);
        REQUIRE(unit != nullptr);
        const MCTest::Scope scope(std::format("SALLY's part {}", part));
        Eye()->ChangeTarget(unit, true);
        // As pointing at an enemy's unit does.
        unit->SetSelected(1);
        MCVector3D goal = unit->GetPosition();
        goal.X += Aside;
        goal.Z = MCTerrain::GetTerrainElevation(goal);
        MCTacticalOrder order = MoveOrder(goal);
        order.Pack();
        REQUIRE_EQ(unit->GetPilot()->AddQueuedTacOrder(order), 0);
        MCTestGame::RunFrame(1.0f / 15.0f);
        REQUIRE(unit->GetPilot()->GetTacOrderQueueSize() > 0);
        CHECK_EQ(markers(), size_t{0});
        unit->SetSelected(0);
    }

    sally.Leave();
}

namespace
{
    /// <summary>When BOB leaves the match before its battle starts.</summary>
    enum class MCGone : uint8_t
    {
        /// <summary>In the planning, his mechs in the drop: the others start the battle later.</summary>
        InThePlanning,
        /// <summary>As it loads, every other player checked in: his leave starts the battle.</summary>
        AsItLoads
    };

    /// <summary>
    /// The same match on <paramref name="port"/>, BOB gone before its battle starts: the start hands his mechs to ANN, his
    /// teammate, as a battle's leaver's are.
    /// </summary>
    void CheckHandedAtTheStart(std::string_view port, MCGone gone)
    {
        REQUIRE(MCTestGame::StartMission(1));
        const std::shared_ptr<MCMultiPlayer> game = HostMatch(port, "ANN");
        MCSessionManager& manager = *game->SessionManager;
        MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);
        MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
        REQUIRE_EQ(JoinMatch(sally, port), 1);
        REQUIRE_EQ(JoinMatch(bob, port), 2);

        const std::array forces = {MCForce{.Player = 0, .Team = InnerSphereTeam(), .Parts = {512}},
                                   MCForce{.Player = 1, .Team = ClanTeam(), .Parts = {896, 908, 909}},
                                   MCForce{.Player = 2, .Team = InnerSphereTeam(), .Parts = {513, 514}}};
        MakeMatch(*game, forces);
        game->InMission = false;
        sally.Watch(MCMPMessageType::Handover);

        if (gone == MCGone::AsItLoads)
        {
            game->InLogistics = true;
            game->PrepareScenarioReceived = true;
            game->PlayerCheckedIn[0] = static_cast<int32_t>(manager.MyPlayerID);
            game->PlayerCheckedIn[1] = static_cast<int32_t>(sally.Id());
        }

        bob.Leave();
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayers(nullptr).size() == 2; }));

        if (gone == MCGone::InThePlanning)
        {
            MCTestGuest::Settle();
            CHECK(sally.Watched(MCMPMessageType::Handover).empty());
            game->HandleOwnMessages = true;
            game->SendStartScenario(game->PlayerCheckedIn, "");
            game->HandleOwnMessages = false;
        }

        REQUIRE(MCTestGuest::SettleUntil([&] { return !sally.Watched(MCMPMessageType::Handover).empty(); }));
        CHECK(game->InMission);
        const std::vector<std::vector<uint8_t>> told = sally.Watched(MCMPMessageType::Handover);
        REQUIRE_EQ(told.size(), size_t{1});
        CHECK_EQ(int{ReadLinkupMessage<MCMPHandoverMessage>(told[0]).Leaver}, 2);
        CHECK((HandedIn(told[0]) == std::vector<MCHanded>{{513, 0, 1}, {514, 0, 2}}));
        CHECK((RosterParts(*game, 0) == std::array<int32_t, MCMultiPlayer::MaxLocalMovers>{512, 513, 514}));
        REQUIRE(MCTestGuest::SettleUntil([] { return !TacticalInterface()->MechBar->Dancing; }));
        CHECK((BarParts() == std::vector<int32_t>{512, 513, 514}));
    }
}

/// <summary>A match's player gone in its planning, their mechs in the drop. Red before: they stood on the field, no one's.</summary>
TEST_CASE_ISOLATED("game: a player who left in the planning has their mechs handed to a teammate as the battle starts")
{
    if (MCTestGame::Available())
    {
        CheckHandedAtTheStart("29446", MCGone::InThePlanning);
    }
}

/// <summary>The last player still loading, gone: the leave itself starts the battle. Red before: as in the planning.</summary>
TEST_CASE_ISOLATED("game: a player whose leave as the battle loads starts it has their mechs handed to a teammate")
{
    if (MCTestGame::Available())
    {
        CheckHandedAtTheStart("29447", MCGone::AsItLoads);
    }
}

/// <summary>
/// Mission 1 as a match of five on the loopback, this game (SALLY, the Inner Sphere's) its host and server; BOB, ANN,
/// DAN and EVE on the clan's side, ANN's game without the rule. BOB drops: ANN has the fewest units, but is passed over;
/// DAN, with fewer than EVE, takes BOB's into his free slots, and DAN's move order for those slots, over the network,
/// moves them (and not his own); his LIGHTS turn them, the server telling every game as BOB's. DAN drops in turn: all he
/// commands, his own and BOB's, go to EVE. EVE drops with only ANN left on her side: nothing is handed on, and her
/// units stand in her roster as they were.
/// </summary>
TEST_CASE_ISOLATED("game: a dropped player's units pass over a teammate whose game can't take them, and go on as "
                   "their receiver drops")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr std::string_view port = "28943";
    const std::shared_ptr<MCMultiPlayer> game = HostMatch(port, "SALLY");
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported & ~MCMatchRule::MechHandover);
    MCTestGuest::Guest dan("DAN", MCMatchRule::Supported);
    MCTestGuest::Guest eve("EVE", MCMatchRule::Supported);
    REQUIRE_EQ(JoinMatch(bob, port), 1);
    REQUIRE_EQ(JoinMatch(ann, port), 2);
    REQUIRE_EQ(JoinMatch(dan, port), 3);
    REQUIRE_EQ(JoinMatch(eve, port), 4);

    const std::array forces = {MCForce{.Player = 0, .Team = InnerSphereTeam(), .Parts = {512, 513, 514}},
                               MCForce{.Player = 1, .Team = ClanTeam(), .Parts = {920, 933, 968}},
                               MCForce{.Player = 2, .Team = ClanTeam(), .Parts = {908}},
                               MCForce{.Player = 3, .Team = ClanTeam(), .Parts = {921, 932}},
                               MCForce{.Player = 4, .Team = ClanTeam(), .Parts = {909, 934, 956, 980}}};
    MakeMatch(*game, forces);

    for (MCTestGuest::Guest& guest : {std::ref(ann), std::ref(dan), std::ref(eve)})
    {
        guest.Watch(MCMPMessageType::Handover);
        guest.Watch(MCMPMessageType::Lights);
    }

    MCTestGuest::Settle();
    using Roster = std::array<int32_t, MCMultiPlayer::MaxLocalMovers>;

    // BOB drops.
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil(
        [&]
        {
            return !dan.Watched(MCMPMessageType::Handover).empty() && !eve.Watched(MCMPMessageType::Handover).empty();
        }));
    const std::vector<MCHanded> toDan = {{920, 3, 2}, {933, 3, 3}, {968, 3, 4}};
    CHECK_EQ(int{ReadLinkupMessage<MCMPHandoverMessage>(dan.Watched(MCMPMessageType::Handover)[0]).Leaver}, 1);
    CHECK((HandedIn(dan.Watched(MCMPMessageType::Handover)[0]) == toDan));
    CHECK((HandedIn(eve.Watched(MCMPMessageType::Handover)[0]) == toDan));
    CHECK((RosterParts(*game, 3) == Roster{921, 932, 920, 933, 968}));
    CHECK((RosterParts(*game, 1) == Roster{}));
    CHECK((RosterParts(*game, 2) == Roster{908}));
    CHECK_EQ(GetMoverFromPartId(920)->NetPlayerId, -1);

    // DAN's order for his new slots, as his game sends it: to the ground between two of them.
    const MCVector3D goal = (GetMoverFromPartId(920)->GetPosition() + GetMoverFromPartId(933)->GetPosition()) * 0.5f;
    std::vector<std::pair<std::shared_ptr<MCMover>, float>> ordered;
    std::vector<int32_t> slots;

    for (const MCHanded& unit : toDan)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(unit.Part);
        ordered.emplace_back(mover, GroundDistance(mover->GetPosition(), goal));
        slots.push_back(unit.Slot);
    }

    SendMoveOrder(dan, 3, slots, goal);
    REQUIRE(MCTestGuest::SettleUntil(
        [&] { return std::ranges::all_of(ordered, [](const auto& unit) { return MovingOnOrders(*unit.first); }); }));
    MCTestGuest::Settle();

    for (const auto& [unit, distance] : ordered)
    {
        CHECK(GroundDistance(unit->GetPosition(), goal) < distance - MovedAtLeast);
    }

    CHECK(!MovingOnOrders(*GetMoverFromPartId(921)));
    CHECK(!MovingOnOrders(*GetMoverFromPartId(932)));

    // DAN's LIGHTS for them, in a match whose rules have them: the server turns them off, and tells every game as their
    // commander's (BOB's), as every game takes a player's lights for its own units.
    game->Played.Rules = MCMatchRule::NightLights;
    MCMPLightsMessage lights{};
    lights.Header = PlainHeader(MCMPMessageType::Lights);
    lights.CheckInId = 3;

    for (const MCHanded& unit : toDan)
    {
        lights.Parts[lights.Count++] = static_cast<uint16_t>(unit.Part);
    }

    REQUIRE(std::ranges::all_of(ordered, [](const auto& unit) { return unit.first->LightsOn; }));
    dan.SendTo(game->SessionManager->MyPlayer()->Id, lights);
    REQUIRE(MCTestGuest::SettleUntil([&] { return !eve.Watched(MCMPMessageType::Lights).empty(); }));
    CHECK(std::ranges::none_of(ordered, [](const auto& unit) { return unit.first->LightsOn; }));
    const auto relayed = ReadLinkupMessage<MCMPLightsMessage>(eve.Watched(MCMPMessageType::Lights)[0]);
    CHECK_EQ(int{relayed.CheckInId}, 1);
    CHECK_EQ(int{relayed.Count}, 3);
    CHECK_EQ(int{relayed.Parts[0]}, 920);
    game->Played.Rules = std::nullopt;

    // DAN drops in turn.
    dan.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return eve.Watched(MCMPMessageType::Handover).size() == 2; }));
    CHECK_EQ(int{ReadLinkupMessage<MCMPHandoverMessage>(eve.Watched(MCMPMessageType::Handover)[1]).Leaver}, 3);
    CHECK((HandedIn(eve.Watched(MCMPMessageType::Handover)[1]) ==
           std::vector<MCHanded>{{921, 4, 4}, {932, 4, 5}, {920, 4, 6}, {933, 4, 7}, {968, 4, 8}}));
    CHECK((RosterParts(*game, 4) == Roster{909, 934, 956, 980, 921, 932, 920, 933, 968}));
    CHECK((RosterParts(*game, 3) == Roster{}));

    // EVE drops with only ANN on her side.
    const uint32_t eveId = eve.Id();
    eve.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return game->SessionManager->GetPlayer(eveId) == nullptr; }));
    MCTestGuest::Settle();
    CHECK_EQ(ann.Watched(MCMPMessageType::Handover).size(), size_t{2});
    CHECK((RosterParts(*game, 4) == Roster{909, 934, 956, 980, 921, 932, 920, 933, 968}));
    ann.Leave();
}

/// <summary>
/// A guest's lance orders reach the host (the scan's mainprogram 5 and 6): eject, power up and power down on a lance's
/// icon go to it as the lance's, nothing given here alone; a unit taken out of a lance is out of it on the host too, and
/// the lance's point taken out frees them all there. Mission 1 as a match, this game (ANN) a guest of SALLY's. Red
/// before: neither said a word to the host.
/// </summary>
TEST_CASE_ISOLATED("game: a guest's lance icon orders and lances broken up reach the host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr std::string_view port = "29435";
    const std::shared_ptr<MCMultiPlayer> game = HostMatch(port, "ANN");
    MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);
    REQUIRE_EQ(JoinMatch(sally, port), 1);
    const std::array forces = {MCForce{.Player = 0, .Team = InnerSphereTeam(), .Parts = {512, 513, 514}},
                               MCForce{.Player = 1, .Team = ClanTeam(), .Parts = {896, 908, 909}}};
    MakeMatch(*game, forces);
    sally.Watch(MCMPMessageType::PlayerOrder);
    sally.Watch(MCMPMessageType::PlayerMoverGroup);
    MCTestGuest::Settle();

    // SALLY's game serves the match as ANN gives an order, which goes to it (this game's frames stay a server's).
    const uint32_t me = game->SessionManager->MyPlayer()->Id;
    const uint32_t server = std::exchange(game->SessionManager->ServerID, sally.Id());
    const std::shared_ptr<MCTacticalInterface> iface = TacticalInterface();
    const std::shared_ptr<MCMoverGroup> lance = HomeCommander()->GetGroup(0);
    REQUIRE_EQ(lance->NumMovers(), 3);
    // The message's flag for lance 0 (SendPlayerOrder: bit lance + 1).
    constexpr uint8_t FirstLance = 2;
    constexpr int32_t Active = 0;
    size_t sent = 0;

    for (const auto& [mode, code] : {std::pair{MCInterfaceMode::PowerDown, MCTacticalOrderCode::PowerDown},
                                     std::pair{MCInterfaceMode::PowerUp, MCTacticalOrderCode::PowerUp},
                                     std::pair{MCInterfaceMode::Eject, MCTacticalOrderCode::Eject}})
    {
        iface->SetMode(mode);
        game->IsServer = false;
        iface->ClickLance(lance, false);
        game->IsServer = true;
        MCTestGuest::SettleUntil([&] { return sally.Watched(MCMPMessageType::PlayerOrder).size() > sent; });
        const std::vector<std::vector<uint8_t>> orders = sally.Watched(MCMPMessageType::PlayerOrder);
        REQUIRE_EQ(orders.size(), ++sent);
        const auto message = ReadLinkupMessage<MCMPPlayerOrderMessage>(orders.back());
        CHECK_EQ(int{message.Flags}, int{FirstLance});
        MCTacticalOrder order;
        order.Reset();
        order.Data[0] = message.PackedOrder[0];
        order.Data[1] = message.PackedOrder[1];
        order.Unpack();
        CHECK(order.Code == code);
    }

    game->SessionManager->ServerID = server;

    for (const int32_t part : {512, 513, 514})
    {
        CHECK_EQ(GetMoverFromPartId(part)->GetPilot()->Status, Active);
    }

    // What the host's game makes of a lance's word, its lance as it was and on the move: who is left in it, each of the
    // three still on its orders (red before: those left in it stopped).
    const std::array units = {GetMoverFromPartId(512), GetMoverFromPartId(513), GetMoverFromPartId(514)};
    const MCVector3D goal = GetMoverFromPartId(896)->GetPosition();
    const auto onHost = [&](std::span<const uint8_t> told, bool keepsOrders = true)
    {
        HomeCommander()->SetGroup(0, units, 0);

        for (const std::shared_ptr<MCMover>& unit : units)
        {
            unit->GetPilot()->CurTacOrder = MoveOrder(goal);
            REQUIRE(MovingOnOrders(*unit));
        }

        HandleAppPlayerMoverGroup(me, told);

        for (const std::shared_ptr<MCMover>& unit : units)
        {
            CHECK(MovingOnOrders(*unit) == (keepsOrders || unit->Group.lock() == nullptr));
        }

        std::vector<int32_t> parts;

        for (const std::shared_ptr<MCMover>& unit : HomeCommander()->GetGroup(0)->GetMovers())
        {
            parts.push_back(unit->PartId);
        }

        std::ranges::sort(parts);
        return parts;
    };

    const auto breakUp = [&](int32_t part)
    {
        iface->SetMode(MCInterfaceMode::None);
        iface->ClearMechSelection();
        iface->SelectMech(part);
        MCGuiEvent event;
        event.Clear();
        constexpr int32_t KeyDownEvent = 9;
        constexpr int16_t F5 = 0x3f;
        event.Type = KeyDownEvent;
        event.ScanCode = F5;
        iface->HandleEvent(event);
        MCTestGuest::Settle();
    };

    breakUp(513);
    std::vector<std::vector<uint8_t>> told = sally.Watched(MCMPMessageType::PlayerMoverGroup);
    REQUIRE_EQ(told.size(), size_t{1});
    CHECK_EQ(lance->NumMovers(), 2);
    CHECK((onHost(told[0]) == std::vector<int32_t>{512, 514}));
    CHECK(GetMoverFromPartId(513)->Group.lock() == nullptr);
    CHECK(lance->GetPoint() == units[0]);
    // An earlier build's word of it ends before what became of the lance: made anew, as that build's own.
    CHECK((onHost(std::span(told[0]).first(sizeof(MCMPPlayerMoverGroupMessage)), false) ==
           std::vector<int32_t>{512, 514}));

    // The point: the lance is no more.
    breakUp(512);
    told = sally.Watched(MCMPMessageType::PlayerMoverGroup);
    REQUIRE_EQ(told.size(), size_t{2});
    CHECK_EQ(lance->NumMovers(), 0);
    CHECK((onHost(told[1]) == std::vector<int32_t>{}));
    CHECK(GetMoverFromPartId(513)->Group.lock() == nullptr);
    CHECK(GetMoverFromPartId(514)->Group.lock() == nullptr);
}

/// <summary>
/// The Renegades (both teams' enemy) set off either team's mines, a 'Mech's and a vehicle's step alike, the mines of the
/// side stepped on shown and spent (the scan's combat 8); each team's units set off the other's alone, as 1998's. Red
/// before: the Renegades walked over Team 1's.
/// </summary>
TEST_CASE_ISOLATED("game: the Renegades' units set off both teams' mines, each team's the other's alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    // A tile's overlay: the Inner Sphere's mines' state (2, laid; 3, spent) at bit 11, the Clans' at 13, how many times
    // each was seen near at 25 and 27.
    constexpr uint32_t MineBits = 0x1e007800u;
    constexpr uint32_t Laid = 2;
    constexpr uint32_t Spent = 3;
    MCScenarioMap& map = GameMap();

    for (const int32_t part : {512, 908})
    {
        const std::shared_ptr<MCMover> unit = GetMoverFromPartId(part);
        REQUIRE(unit != nullptr);
        const int32_t was = unit->Alignment;

        for (const int32_t alignment : {1, -1, MCRenegadesAlignment})
        {
            for (const int32_t mines : {1, -1})
            {
                const MCTest::Scope scope(std::format("unit {} of side {} on side {}'s mines", part, alignment, mines));
                const std::shared_ptr<MCObjectPosition> at = unit->ObjPosition.lock();
                REQUIRE(at != nullptr);
                // A cell of the tile a laid mine is in.
                const int32_t shift = mines == 1 ? 11 : 13;
                const int32_t seen = mines == 1 ? 25 : 27;
                MCMapTile& tile = map.Map[map.Width * at->TileR + at->TileC];
                tile.Overlay = (tile.Overlay & ~MineBits) | (Laid << shift);
                const int32_t cellR = at->CellR;
                const int32_t cellC = at->CellC;
                bool found = false;

                for (int32_t cell = 0; cell < MapCellDim * MapCellDim && !found; cell++)
                {
                    at->CellR = cell / MapCellDim;
                    at->CellC = cell % MapCellDim;
                    found = (mines == 1 ? map.GetInnerSphereMine(at->TileR, at->TileC, at->CellR, at->CellC)
                                        : map.GetClanMine(at->TileR, at->TileC, at->CellR, at->CellC)) != 0;
                }

                REQUIRE(found);
                unit->Alignment = alignment;
                unit->MineCheck();
                const bool enemy = MCAtWar(alignment, mines);
                CHECK_EQ((tile.Overlay >> shift) & 3, enemy ? Spent : Laid);
                CHECK_EQ((tile.Overlay >> seen) & 3, enemy ? 1u : 0u);
                tile.Overlay &= ~MineBits;
                at->CellR = cellR;
                at->CellC = cellC;
            }
        }

        unit->Alignment = was;
    }
}

/// <summary>
/// Port-only (Redux HD): a dropped player's 'Mechs, on their way as he goes, go on as his teammate has them: she needn't
/// order them again.
/// </summary>
TEST_CASE_ISOLATED("game: a dropped player's 'Mechs go on to where he sent them once they're his teammate's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    constexpr std::string_view port = "28730";
    const std::shared_ptr<MCMultiPlayer> game = HostMatch(port, "ANN");
    MCTestGuest::Guest sally("SALLY", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    REQUIRE_EQ(JoinMatch(sally, port), 1);
    REQUIRE_EQ(JoinMatch(bob, port), 2);
    const std::array forces = {MCForce{.Player = 0, .Team = InnerSphereTeam(), .Parts = {512}},
                               MCForce{.Player = 1, .Team = ClanTeam(), .Parts = {896, 908, 909}},
                               MCForce{.Player = 2, .Team = InnerSphereTeam(), .Parts = {BobsPoint, BobsOther}}};
    MakeMatch(*game, forces);
    MCTestGuest::Settle();
    const std::array units = {GetMoverFromPartId(BobsPoint), GetMoverFromPartId(BobsOther)};
    const MCVector3D goal = GetMoverFromPartId(896)->GetPosition();
    const auto onTheWay = [&units]
    { return std::ranges::all_of(units, [](const std::shared_ptr<MCMover>& unit) { return MovingOnOrders(*unit); }); };
    SendMoveOrder(bob, 2, std::array{0, 1}, goal);
    REQUIRE(MCTestGuest::SettleUntil(onTheWay));

    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return LockObject(game->PlayerMoverRoster[0][2]) == units[1]; }));
    const std::array before = {GroundDistance(units[0]->GetPosition(), goal),
                               GroundDistance(units[1]->GetPosition(), goal)};
    CHECK(onTheWay());
    MCTestGuest::Settle();

    for (size_t i = 0; i < units.size(); i++)
    {
        CHECK(MovingOnOrders(*units[i]));
        CHECK(GroundDistance(units[i]->GetPosition(), goal) < before[i] - MovedAtLeast);
    }

    sally.Leave();
}

namespace
{
    /// <summary>The results of a match won by the Inner Sphere's side, and by the Clans'.</summary>
    constexpr int32_t InnerSphereWins = 1;
    constexpr int32_t ClansWin = 2;

    /// <summary>
    /// Mission 1 as a match on <paramref name="port"/>, this game (ANN) its host and server: every player of the session
    /// there from its start, each with a unit, those of the numbers in <paramref name="clans"/> on the Clans' side.
    /// </summary>
    struct MCSidesMatch
    {
        std::shared_ptr<MCMultiPlayer> Game;
        std::vector<std::unique_ptr<MCTestGuest::Guest>> Guests;

        MCSidesMatch(std::string_view port, std::initializer_list<std::string_view> names,
                     std::initializer_list<int32_t> clans)
        {
            REQUIRE(MCTestGame::StartMission(1));
            Game = HostMatch(port, "ANN");
            std::array<int32_t, 2> next = {MCMover::FirstPartId, 896};
            std::vector<MCForce> forces = {{.Player = 0, .Team = InnerSphereTeam(), .Parts = {next[0]++}}};
            Game->NamesAtStart[0] = "ANN";

            for (const std::string_view name : names)
            {
                const auto player = static_cast<int32_t>(forces.size());
                MCTestGuest::Guest& guest = *Guests.emplace_back(
                    std::make_unique<MCTestGuest::Guest>(std::string(name), MCMatchRule::Supported));
                REQUIRE_EQ(JoinMatch(guest, port), player);
                guest.Watch(MCMPMessageType::EndScenario);
                Game->NamesAtStart[player] = name;
                const bool clan = std::ranges::contains(clans, player);
                // (The Clans' second unit: mission 1's vehicles.)
                const int32_t part = next[clan ? 1 : 0];
                next[clan ? 1 : 0] = clan && part == 896 ? 908 : part + 1;
                forces.push_back({.Player = player, .Team = clan ? ClanTeam() : InnerSphereTeam(), .Parts = {part}});
            }

            MakeMatch(*Game, forces);
            MCTestGuest::Settle();
            REQUIRE_EQ(ScenarioResult, 0u);
        }

        /// <summary>The match's end as <paramref name="guest"/> was told it; none, nothing.</summary>
        static std::optional<int32_t> Told(MCTestGuest::Guest& guest)
        {
            const std::vector<std::vector<uint8_t>> ends = guest.Watched(MCMPMessageType::EndScenario);
            return ends.size() == 1 ? std::optional(ReadLinkupMessage<MCMPLongMessage>(ends[0]).Value) : std::nullopt;
        }

        /// <summary>The player's leave handled here, and the turns after it.</summary>
        void Leave(size_t guest)
        {
            const uint32_t id = Guests[guest]->Id();
            Guests[guest]->Leave();
            REQUIRE(MCTestGuest::SettleUntil([&] { return Game->SessionManager->GetPlayer(id) == nullptr; }));
            MCTestGuest::Settle();
        }
    };
}

/// <summary>
/// Port fix (Redux HD): SALLY, alone against ANN and BOB, leaves the battle: her side loses at once and theirs has won,
/// on both games, though every unit of hers still stands. Red before: they had them all to hunt down.
/// </summary>
TEST_CASE_ISOLATED("game: a side whose last player leaves the battle loses, its units still standing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCSidesMatch match("28732", {"SALLY", "BOB"}, {1});
    match.Guests[0]->Leave();
    CHECK(MCTestGuest::SettleUntil([] { return ScenarioResult != 0; }));
    CHECK_EQ(ScenarioResult, static_cast<uint32_t>(InnerSphereWins));
    CHECK(GetMoverFromPartId(896)->IsDisabled() == 0);
    CHECK(MCTestGuest::SettleUntil([&] { return MCSidesMatch::Told(*match.Guests[1]) == InnerSphereWins; }));
}

/// <summary>
/// Port fix (Redux HD): two against two: one of the Clans' side leaves and the battle goes on, his unit his teammate's;
/// she leaves too, and it's over. Red before: it went on.
/// </summary>
TEST_CASE_ISOLATED("game: a side one of whose players leaves the battle plays on until the other does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCSidesMatch match("28734", {"SALLY", "BOB", "EVE"}, {1, 3});
    match.Leave(0);
    CHECK_EQ(ScenarioResult, 0u);
    CHECK(match.Guests[1]->Watched(MCMPMessageType::EndScenario).empty());
    match.Guests[2]->Leave();
    CHECK(MCTestGuest::SettleUntil([] { return ScenarioResult != 0; }));
    CHECK_EQ(ScenarioResult, static_cast<uint32_t>(InnerSphereWins));
    CHECK(MCTestGuest::SettleUntil([&] { return MCSidesMatch::Told(*match.Guests[1]) == InnerSphereWins; }));
}

/// <summary>
/// Port-only (Redux HD): what doesn't end a battle by its sides: an end already heard, which stands; a co-op mission,
/// whose players are all on one side; a match everyone started on one side; and one player left alone, whose match ends as
/// it always did. Everyone of the Inner Sphere's gone at once is the Clans' win.
/// </summary>
TEST_CASE_ISOLATED("game: a battle is over for an empty side only in a match that had two")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCSidesMatch match("28736", {"SALLY", "BOB"}, {1});
    MCMultiPlayer& game = *match.Game;
    const auto numbers = [&](int32_t ann, int32_t sally, int32_t bob)
    {
        const std::array ids = {game.SessionManager->MyPlayer()->Id, match.Guests[0]->Id(), match.Guests[1]->Id()};
        const std::array given = {ann, sally, bob};

        for (size_t i = 0; i < ids.size(); i++)
        {
            const std::shared_ptr<MCFidpPlayer> player = game.SessionManager->GetPlayer(ids[i]);
            player->PlayerNumber = given[i];
            player->HasPlayerNumber = given[i] >= 0;
        }

        return game.EmptySideResult();
    };

    // (A fourth who started it has left; each case reads the players as numbered, no turn between them.)
    game.NamesAtStart[3] = "EVE";
    CHECK_EQ(game.PlayersLeftOn(*InnerSphereTeam()), 2);
    CHECK_EQ(game.PlayersLeftOn(*ClanTeam()), 1);
    CHECK_EQ(numbers(0, 1, 2), 0);
    CHECK_EQ(numbers(0, -1, 2), InnerSphereWins);
    CHECK_EQ(numbers(0, -1, -1), 0);

    game.ScenarioResult = ClansWin;
    CHECK_EQ(numbers(0, -1, 2), 0);
    game.ScenarioResult = 0;

    MCSetMatchFeaturesInForce(MCMatchFeature::Coop);
    CHECK_EQ(numbers(0, -1, 2), 0);
    MCSetMatchFeaturesInForce(0);

    game.NamesAtStart.erase(1);
    CHECK_EQ(numbers(0, -1, 2), 0);

    // Two of the Clans' left: ANN's number read as SALLY's too.
    game.NamesAtStart[1] = "SALLY";
    CHECK_EQ(numbers(1, 1, -1), ClansWin);
    CHECK_EQ(numbers(0, 1, 2), 0);
}
