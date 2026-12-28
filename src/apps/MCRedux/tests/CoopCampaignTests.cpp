#include "stdafx.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "ai/MCMoveGeometry.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
#include "lib/MCRandomId.h"
#include "lib/MCSha256.h"
#include "lib/MCZstd.h"
#include "logistics/MCComStar.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopStates.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCSaves.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGamePaths.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "mission/MCMission.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCMultiPlayer.h"
#include "object/MCMasterComponent.h"
#include "platform/MCFileSystem.h"

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's seats, each player's
// own company, the host seating players by key, a new campaign's start dealt among the seats, the campaign's save and
// the copies a game keeps of it, and the 'MECH BAY's orders done on a seat as single player's screen does them.

namespace
{
    /// <summary>The keys (a public key's 64 hex digits), names and session ids of the players the seating tests seat.</summary>
    constexpr std::string_view AnnKey = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1";
    constexpr std::string_view BobKey = "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2";
    constexpr std::string_view CyKey = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3";
    constexpr std::string_view DeeKey = "d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4";
    /// <summary>A campaign's and a room's ids, as the messages tests name them (MCRandomId's 32 digits).</summary>
    constexpr std::string_view SomeCampaign = "e5e5e5e5e5e5e5e5e5e5e5e5e5e5e5e5";
    constexpr std::string_view SomeRoom = "f6f6f6f6f6f6f6f6f6f6f6f6f6f6f6f6";
    constexpr std::string_view Ann = "Ann";
    constexpr std::string_view Bob = "Bob";
    constexpr std::string_view Cy = "Cy";
    constexpr std::string_view Dee = "Dee";
    constexpr uint32_t AnnPlayer = 11;
    constexpr uint32_t BobPlayer = 12;
    constexpr uint32_t CyPlayer = 13;
    constexpr uint32_t DeePlayer = 14;
    constexpr uint32_t LaterPlayer = 21;

    /// <summary>The resource points that mark each opening's company in the seating tests (seat index n's: (n+1)00).</summary>
    constexpr int32_t OpeningMark = 100;

    /// <summary>1998's campaign's start file (NEW CAMPAIGN's).</summary>
    constexpr std::string_view StartFile = "start0";

    /// <summary>The expansion's start file.</summary>
    constexpr std::string_view ExpansionStartFile = "xstart0";

    /// <summary>A campaign whose openings are marked: seat index n's company holds (n+1) * <see cref="OpeningMark"/> points.</summary>
    MCCoopCampaign MarkedCampaign()
    {
        MCCoopCampaign campaign;

        for (size_t seat = 0; seat < MCCoopCampaign::MostSeats; seat++)
        {
            campaign.Openings.emplace_back().ResourcePoints = static_cast<int32_t>(seat + 1) * OpeningMark;
        }

        return campaign;
    }

    /// <summary>A company's holdings as text, each kind in list order, to compare and show.</summary>
    struct Holdings
    {
        /// <summary>The force mechs, each with its pilot's callsign: "Commando/LYNX".</summary>
        std::string Force;
        std::string Mechs;
        std::string Vehicles;
        std::string ForceVehicles;
        std::string Pilots;
        /// <summary>The spare components with copies: "Name xCount".</summary>
        std::string Components;
        int32_t Points = 0;
    };

    /// <summary><paramref name="text"/> joined after <paramref name="list"/>'s last, with a comma.</summary>
    void Append(std::string& list, std::string_view text)
    {
        list += list.empty() ? std::string(text) : std::format(", {}", text);
    }

    /// <summary>The holdings of <paramref name="company"/>.</summary>
    Holdings HoldingsOf(const MCCoopCompany& company)
    {
        Holdings held;

        for (const std::shared_ptr<MCLogMech>& mech : company.ForceMechList->Mechs)
        {
            std::shared_ptr<MCLogWarrior> pilot;
            company.AssignedWarriorList->GetWarriorInfo(mech->PilotIndex, pilot);
            Append(held.Force, std::format("{}/{}", mech->FileName, pilot != nullptr ? pilot->Callsign : "-"));
        }

        for (const std::shared_ptr<MCLogMech>& mech : company.MechList->Mechs)
        {
            Append(held.Mechs, mech->FileName);
        }

        for (const std::shared_ptr<MCLogVehicle>& vehicle : company.VehicleList->Vehicles)
        {
            Append(held.Vehicles, vehicle->FileName);
        }

        for (const std::shared_ptr<MCLogVehicle>& vehicle : company.ForceVehicleList->Vehicles)
        {
            Append(held.ForceVehicles, vehicle->FileName);
        }

        for (const std::shared_ptr<MCLogWarrior>& pilot : company.WarriorList->Warriors)
        {
            Append(held.Pilots, pilot->Callsign);
        }

        for (const std::shared_ptr<MCLogInventoryItem>& item : company.ComponentInventory->Items)
        {
            if (item->Count > 0)
            {
                Append(held.Components, std::format("{} x{}", item->Name, item->Count));
            }
        }

        held.Points = company.ResourcePoints;
        return held;
    }

    /// <summary>Checks <paramref name="actual"/>'s holdings against <paramref name="expected"/>'s, kind by kind.</summary>
    void CheckHoldings(const Holdings& actual, const Holdings& expected)
    {
        CHECK_EQ(actual.Force, expected.Force);
        CHECK_EQ(actual.Mechs, expected.Mechs);
        CHECK_EQ(actual.Vehicles, expected.Vehicles);
        CHECK_EQ(actual.ForceVehicles, expected.ForceVehicles);
        CHECK_EQ(actual.Pilots, expected.Pilots);
        CHECK_EQ(actual.Components, expected.Components);
        CHECK_EQ(actual.Points, expected.Points);
    }

    /// <summary>
    /// Checks that <paramref name="company"/>'s lists agree as a load makes them: the force's mechs and pilots assigned,
    /// the spares not, each force mech flown by a pilot of its own and each force pilot flying one.
    /// </summary>
    void CheckConsistent(const MCCoopCompany& company)
    {
        std::vector<bool> flown(company.AssignedWarriorList->Warriors.size());

        for (const std::shared_ptr<MCLogMech>& mech : company.ForceMechList->Mechs)
        {
            CHECK(mech->Assigned != 0);
            REQUIRE(mech->PilotIndex >= 0);
            REQUIRE(static_cast<size_t>(mech->PilotIndex) < flown.size());
            CHECK(!flown[static_cast<size_t>(mech->PilotIndex)]);
            flown[static_cast<size_t>(mech->PilotIndex)] = true;
        }

        CHECK(std::ranges::all_of(flown, std::identity()));
        CHECK(std::ranges::all_of(company.AssignedWarriorList->Warriors,
                                  [](const std::shared_ptr<MCLogWarrior>& pilot) { return pilot->Assigned; }));
        CHECK(std::ranges::none_of(company.WarriorList->Warriors,
                                   [](const std::shared_ptr<MCLogWarrior>& pilot) { return pilot->Assigned; }));
        CHECK(std::ranges::none_of(company.MechList->Mechs,
                                   [](const std::shared_ptr<MCLogMech>& mech) { return mech->Assigned != 0; }));
    }

    /// <summary>The holdings of <paramref name="logistics"/> itself (taken out into a company and put back).</summary>
    Holdings OwnHoldings(MCLogistics& logistics)
    {
        MCCoopCompany own;
        own.SwapWith(logistics);
        Holdings held = HoldingsOf(own);
        own.SwapWith(logistics);
        return held;
    }

    /// <summary>A campaign with the first <paramref name="players"/> of Ann, Bob and Cy seated, its start dealt from START0.</summary>
    MCCoopCampaign DealtCampaign(size_t players)
    {
        MCCoopCampaign campaign;
        constexpr std::array<std::string_view, 3> keys = {AnnKey, BobKey, CyKey};
        constexpr std::array<std::string_view, 3> names = {Ann, Bob, Cy};
        constexpr std::array<uint32_t, 3> ids = {AnnPlayer, BobPlayer, CyPlayer};

        for (size_t player = 0; player < players; player++)
        {
            CHECK_EQ(campaign.Seat(keys[player], names[player], ids[player]), std::optional(player));
        }

        REQUIRE(campaign.DealStart(StartFile));
        return campaign;
    }

    /// <summary>
    /// The offset of the first byte <paramref name="actual"/> and <paramref name="expected"/> differ at (the shorter's
    /// length when one is the start of the other); none when they're the same.
    /// </summary>
    std::optional<size_t> FirstDifference(const std::expected<std::vector<uint8_t>, std::string>& actual,
                                          const std::expected<std::vector<uint8_t>, std::string>& expected)
    {
        REQUIRE(actual.has_value());
        REQUIRE(expected.has_value());
        const auto [differs, _] = std::ranges::mismatch(*actual, *expected);

        if (differs == actual->end() && actual->size() == expected->size())
        {
            return std::nullopt;
        }

        return static_cast<size_t>(differs - actual->begin());
    }

    /// <summary>Checks <paramref name="actual"/>'s seats and openings against <paramref name="expected"/>'s, company by company.</summary>
    void CheckCompanies(const MCCoopCampaign& actual, const MCCoopCampaign& expected)
    {
        REQUIRE_EQ(actual.Seats.size(), expected.Seats.size());
        REQUIRE_EQ(actual.Openings.size(), expected.Openings.size());

        for (size_t seat = 0; seat < actual.Seats.size(); seat++)
        {
            const std::string name = std::format("seat {}", seat);
            MCTest::Scope scope(name);
            CheckHoldings(HoldingsOf(actual.Seats[seat].Company), HoldingsOf(expected.Seats[seat].Company));
            CheckConsistent(actual.Seats[seat].Company);
        }

        for (size_t opening = 0; opening < actual.Openings.size(); opening++)
        {
            const std::string name = std::format("opening {}", opening);
            MCTest::Scope scope(name);
            CheckHoldings(HoldingsOf(actual.Openings[opening]), HoldingsOf(expected.Openings[opening]));
            CheckConsistent(actual.Openings[opening]);
        }
    }

    /// <summary>The bytes of <paramref name="image"/> with the bytes at <paramref name="first"/> and <paramref name="second"/> swapped.</summary>
    std::vector<uint8_t> Swapped(std::vector<uint8_t> image, size_t first, size_t second)
    {
        std::swap(image[first], image[second]);
        return image;
    }

    /// <summary>Starts logistics with its saves pinned, and NEW CAMPAIGN (1998's): the logistics START0 is read with.</summary>
    struct StartedCampaign
    {
        StartedCampaign()
        {
            REQUIRE(MCTestGame::StartLogistics([this] { Pinned.emplace(); }));
            MCTestGuest::Settle();
            NewCampaign();
            MCTestGuest::Settle();
            REQUIRE(GlobalLog() != nullptr);
            REQUIRE_EQ(GlobalLog()->CurrentMission, 0);
        }

        std::optional<MCTestGame::PinnedSaves> Pinned;
    };
}

/// <summary>
/// The host seats a player in the seat kept for their key, whatever name they give and in whatever order they come;
/// never by name or order.
/// </summary>
TEST_CASE("co-op seats: a player comes back to the seat kept for their key, whatever their name or order")
{
    MCCoopCampaign campaign = MarkedCampaign();
    CHECK_EQ(campaign.Seat(AnnKey, Ann, AnnPlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seat(BobKey, Bob, BobPlayer), std::optional<size_t>(1));
    CHECK(campaign.Leave(AnnPlayer));
    CHECK(campaign.Leave(BobPlayer));
    CHECK(!campaign.Leave(BobPlayer));
    CHECK(!campaign.Seats[0].Present);
    CHECK(!campaign.SeatOf(AnnPlayer).has_value());

    // Bob first, under Ann's name, then Ann under Bob's: each to their own key's seat.
    CHECK_EQ(campaign.Seat(BobKey, Ann, LaterPlayer), std::optional<size_t>(1));
    CHECK_EQ(campaign.Seat(AnnKey, Bob, AnnPlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seats[1].Name, std::string(Ann));
    CHECK_EQ(campaign.Seats[1].Player, LaterPlayer);
    CHECK_EQ(campaign.SeatOf(LaterPlayer), std::optional<size_t>(1));
    CHECK_EQ(campaign.Seats[0].Company.ResourcePoints, OpeningMark);
    CHECK_EQ(campaign.Seats[1].Company.ResourcePoints, 2 * OpeningMark);
    CHECK_EQ(campaign.Seats.size(), size_t{2});

    // Seated again with the same key: the same seat.
    CHECK_EQ(campaign.Seat(AnnKey, Ann, AnnPlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seats.size(), size_t{2});
}

/// <summary>
/// A newcomer takes the first seat whose player is away (its key and name become theirs), not the seat of a player
/// with their name. Port fix (Redux HD): a key whose seat another player sits in now (a copied user folder, a player's
/// old connection) is given no second seat; red before, it was a newcomer's.
/// </summary>
TEST_CASE("co-op seats: a newcomer takes the first seat whose player is away, never one by name")
{
    MCCoopCampaign campaign = MarkedCampaign();
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.Seat(BobKey, Bob, BobPlayer).has_value());
    CHECK(campaign.Leave(AnnPlayer));
    CHECK(campaign.Leave(BobPlayer));

    // Cy, named Bob: Ann's seat, the first away.
    CHECK_EQ(campaign.Seat(CyKey, Bob, CyPlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seats[0].Key, std::string(CyKey));
    CHECK_EQ(campaign.Seats[0].Name, std::string(Bob));
    CHECK_EQ(campaign.Seats[0].Company.ResourcePoints, OpeningMark);
    CHECK_EQ(campaign.Seats[1].Key, std::string(BobKey));

    // A second game with Cy's key while Cy sits: neither Bob's seat, away, nor a new one.
    CHECK(!campaign.Seat(CyKey, Dee, DeePlayer).has_value());
    CHECK(!campaign.SeatAt(CyKey, Dee, DeePlayer, 1));
    CHECK(!campaign.SeatAt(CyKey, Dee, DeePlayer, campaign.Seats.size()));
    CHECK_EQ(campaign.Seats.size(), size_t{2});
    CHECK_EQ(campaign.Seats[1].Key, std::string(BobKey));

    // Cy away: their own seat is theirs again, no other.
    CHECK(campaign.Leave(CyPlayer));
    CHECK(!campaign.SeatAt(CyKey, Cy, LaterPlayer, 1));
    CHECK(campaign.SeatAt(CyKey, Cy, LaterPlayer, 0));
    CHECK_EQ(campaign.SeatOf(LaterPlayer), std::optional<size_t>(0));

    // An empty key is never a seat's.
    campaign.Seats[1].Key.clear();
    CHECK_EQ(campaign.Seat({}, Ann, AnnPlayer), std::optional<size_t>(1));
    // Asked again, still the one seat: never a second as a newcomer's.
    CHECK_EQ(campaign.Seat({}, Ann, AnnPlayer), std::optional<size_t>(1));
    CHECK_EQ(std::ranges::count_if(campaign.Seats, [](const MCCoopSeat& seat) { return seat.Player == AnnPlayer; }), 1);
    CHECK(campaign.Leave(AnnPlayer));
    CHECK_EQ(campaign.Seat(DeeKey, Dee, DeePlayer), std::optional<size_t>(1));
    CHECK_EQ(campaign.Seats[1].Key, std::string(DeeKey));
}

/// <summary>
/// With every seat taken, a newcomer opens a new seat holding the next opening (what that seat would have been dealt at
/// the start), up to three; an empty company when there is none.
/// </summary>
TEST_CASE("co-op seats: a third seat opens with its opening's company, and none past three")
{
    MCCoopCampaign campaign = MarkedCampaign();
    CHECK_EQ(campaign.Seat(AnnKey, Ann, AnnPlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seat(BobKey, Bob, BobPlayer), std::optional<size_t>(1));
    CHECK_EQ(campaign.Openings.size(), size_t{1});
    CHECK_EQ(campaign.Seat(CyKey, Cy, CyPlayer), std::optional<size_t>(2));
    CHECK_EQ(campaign.Seats[2].Company.ResourcePoints, 3 * OpeningMark);
    CHECK(campaign.Openings.empty());
    CHECK(!campaign.Seat(DeeKey, Dee, DeePlayer).has_value());
    CHECK_EQ(campaign.Seats.size(), MCCoopCampaign::MostSeats);

    // Ann away: Dee takes her seat and company.
    CHECK(campaign.Leave(AnnPlayer));
    CHECK_EQ(campaign.Seat(DeeKey, Dee, DeePlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seats[0].Company.ResourcePoints, OpeningMark);

    // No openings: an empty company, its lists made.
    MCCoopCampaign bare;
    CHECK_EQ(bare.Seat(AnnKey, Ann, AnnPlayer), std::optional<size_t>(0));
    const MCCoopCompany& company = bare.Seats[0].Company;
    CHECK_EQ(company.ResourcePoints, 0);
    REQUIRE(company.ForceMechList != nullptr);
    CHECK_EQ(company.ForceMechList->GetMechCount(), 0);
    REQUIRE(company.ComponentInventory != nullptr);
    CHECK_EQ(company.DeploySlots[0][0].Unit, -1);
}

/// <summary>
/// The host moves a player to another seat: whoever had it (away or not) takes the player's old one; the companies stay
/// with the seats.
/// </summary>
TEST_CASE("co-op seats: the host moves a player to another seat, whoever had it taking theirs, the companies staying")
{
    MCCoopCampaign campaign = MarkedCampaign();
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.Seat(BobKey, Bob, BobPlayer).has_value());
    REQUIRE(campaign.Seat(CyKey, Cy, CyPlayer).has_value());

    CHECK(campaign.MoveSeat(AnnPlayer, 1));
    CHECK_EQ(campaign.SeatOf(AnnPlayer), std::optional<size_t>(1));
    CHECK_EQ(campaign.SeatOf(BobPlayer), std::optional<size_t>(0));
    CHECK_EQ(campaign.Seats[1].Key, std::string(AnnKey));
    CHECK_EQ(campaign.Seats[1].Name, std::string(Ann));
    CHECK_EQ(campaign.Seats[0].Key, std::string(BobKey));
    CHECK_EQ(campaign.Seats[0].Company.ResourcePoints, OpeningMark);
    CHECK_EQ(campaign.Seats[1].Company.ResourcePoints, 2 * OpeningMark);

    // To an away player's seat: theirs becomes the mover's old one, still away and kept for their key.
    CHECK(campaign.Leave(CyPlayer));
    CHECK(campaign.MoveSeat(AnnPlayer, 2));
    CHECK_EQ(campaign.SeatOf(AnnPlayer), std::optional<size_t>(2));
    CHECK(!campaign.Seats[1].Present);
    CHECK_EQ(campaign.Seats[1].Key, std::string(CyKey));
    CHECK_EQ(campaign.Seat(CyKey, Cy, CyPlayer), std::optional<size_t>(1));

    // Not seated, or no such seat: nothing moves.
    CHECK(!campaign.MoveSeat(DeePlayer, 0));
    CHECK(!campaign.MoveSeat(AnnPlayer, MCCoopCampaign::MostSeats));
    CHECK(campaign.MoveSeat(AnnPlayer, 2));
    CHECK_EQ(campaign.SeatOf(AnnPlayer), std::optional<size_t>(2));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a mission's earnings paid alike to the
/// players who finished it, half each to two and 40% each to three, the rest a point each from the deal's turn; a player
/// who left before the end paid nothing.
/// </summary>
TEST_CASE("co-op after a mission: half the earnings each to two finishers, 40% each to three, the rest from the turn")
{
    constexpr int32_t Even = 3000;
    constexpr int32_t Odd = 3001;
    constexpr int32_t ThreeWays = 1000;
    const std::array<size_t, 2> two{0, 1};
    const std::array<size_t, 3> three{0, 1, 2};
    const std::array<size_t, 2> leftOne{0, 2};

    // Two finishers, even and odd: the odd point to the deal's turn's seat (1), or the first after it.
    CHECK_EQ(MCCoopCampaign::SplitEarnings(Even, two, 2, 0), (std::vector<int32_t>{1500, 1500}));
    CHECK_EQ(MCCoopCampaign::SplitEarnings(Odd, two, 2, 0), (std::vector<int32_t>{1501, 1500}));
    CHECK_EQ(MCCoopCampaign::SplitEarnings(Odd, two, 2, 1), (std::vector<int32_t>{1500, 1501}));

    // Three: 40% each, what is over a point each from the turn.
    CHECK_EQ(MCCoopCampaign::SplitEarnings(ThreeWays * 3, three, 3, 2), (std::vector<int32_t>{1200, 1200, 1200}));
    CHECK_EQ(MCCoopCampaign::SplitEarnings(ThreeWays * 3 + 1, three, 3, 2), (std::vector<int32_t>{1200, 1200, 1201}));
    CHECK_EQ(MCCoopCampaign::SplitEarnings(ThreeWays * 3 + 2, three, 3, 2), (std::vector<int32_t>{1201, 1200, 1201}));

    // Seat 1's player left before the end: the two who finished split it all, the turn (1) passing to seat 2.
    CHECK_EQ(MCCoopCampaign::SplitEarnings(Odd, leftOne, 3, 1), (std::vector<int32_t>{1500, 0, 1501}));
    // Nobody finished, or nothing earned: nothing paid.
    CHECK_EQ(MCCoopCampaign::SplitEarnings(Odd, std::span<const size_t>(), 2, 0), (std::vector<int32_t>{0, 0}));
    CHECK_EQ(MCCoopCampaign::SplitEarnings(0, two, 2, 0), (std::vector<int32_t>{0, 0}));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the things a mission hands over are dealt one
/// at a time round the finishers from the deal's turn, a player who left skipped; the turn moves on a seat each mission.
/// </summary>
TEST_CASE("co-op after a mission: things dealt in turn round the finishers from the deal's turn, which rotates")
{
    const std::array<size_t, 2> two{0, 1};
    const std::array<size_t, 3> three{0, 1, 2};
    const std::array<size_t, 2> leftOne{0, 2};
    constexpr size_t Things = 5;

    CHECK_EQ(MCCoopCampaign::DealRound(three, 1), (std::vector<size_t>{1, 2, 0}));
    CHECK_EQ(MCCoopCampaign::DealRound(leftOne, 1), (std::vector<size_t>{2, 0}));
    CHECK_EQ(MCCoopCampaign::DealInTurn(two, 0, Things), (std::vector<size_t>{0, 1, 0, 1, 0}));
    CHECK_EQ(MCCoopCampaign::DealInTurn(two, 1, Things), (std::vector<size_t>{1, 0, 1, 0, 1}));
    CHECK_EQ(MCCoopCampaign::DealInTurn(three, 2, Things), (std::vector<size_t>{2, 0, 1, 2, 0}));
    CHECK_EQ(MCCoopCampaign::DealInTurn(leftOne, 1, Things), (std::vector<size_t>{2, 0, 2, 0, 2}));
    CHECK(MCCoopCampaign::DealInTurn(std::span<const size_t>(), 0, Things).empty());

    // The turn goes round the seats a mission at a time, with or without anything dealt.
    MCCoopCampaign campaign;
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.Seat(BobKey, Bob, BobPlayer).has_value());
    REQUIRE(campaign.Seat(CyKey, Cy, CyPlayer).has_value());
    std::vector<uint32_t> turns;

    for (size_t mission = 0; mission < Things; mission++)
    {
        turns.push_back(campaign.DealTurn);
        campaign.RotateDeal();
    }

    CHECK_EQ(turns, (std::vector<uint32_t>{0, 1, 2, 0, 1}));
}

/// <summary>
/// A seat put into a logistics trades its holdings (lists, drop, resource points) with the logistics' own, and
/// gives them back as it goes; nested, the inner one gives back the outer one's.
/// </summary>
TEST_CASE("co-op seats: a seat put in and taken back out leaves the logistics' own holdings as they were")
{
    constexpr int32_t OwnPoints = 1234;
    constexpr int32_t SeatPoints = 55;
    constexpr int32_t OtherPoints = 66;
    const auto logistics = std::make_shared<MCLogistics>();
    const int32_t keptPoints = ResourcePoints;
    ResourcePoints = OwnPoints;
    logistics->DeploySlots[0][0] = {.Unit = 2, .Vehicle = -1};
    const MCLogMechList& ownForce = *logistics->ForceMechList;
    const MCInventoryList& ownSpares = *logistics->ComponentInventory;
    MCCoopCompany seat;
    seat.ResourcePoints = SeatPoints;
    const MCLogMechList& seatForce = *seat.ForceMechList;
    MCCoopCompany other;
    other.ResourcePoints = OtherPoints;

    {
        const MCCoopSeatInUse inUse(seat, *logistics);
        CHECK_EQ(logistics->ForceMechList.get(), &seatForce);
        CHECK_EQ(ResourcePoints, SeatPoints);
        CHECK_EQ(logistics->DeploySlots[0][0].Unit, -1);

        {
            const MCCoopSeatInUse inner(other, *logistics);
            CHECK_EQ(ResourcePoints, OtherPoints);
        }

        CHECK_EQ(logistics->ForceMechList.get(), &seatForce);
        CHECK_EQ(ResourcePoints, SeatPoints);
        ResourcePoints += SeatPoints;
    }

    CHECK_EQ(logistics->ForceMechList.get(), &ownForce);
    CHECK_EQ(logistics->ComponentInventory.get(), &ownSpares);
    CHECK_EQ(logistics->DeploySlots[0][0].Unit, 2);
    CHECK_EQ(ResourcePoints, OwnPoints);
    CHECK_EQ(seat.ForceMechList.get(), &seatForce);
    CHECK_EQ(seat.ResourcePoints, 2 * SeatPoints);
    CHECK_EQ(other.ResourcePoints, OtherPoints);
    ResourcePoints = keptPoints;
}

/// <summary>
/// 1998's campaign's start (START0: in the force a Commando A flown by BEAST, a Commando W by HUNTER and a Firestarter W
/// by LYNX; HAWK spare; seven spare components of six kinds; 5000 RP), as single player's NEW CAMPAIGN reads it, dealt
/// in one running turn: between two seats and among three, each mech with its pilot, the points whole to each; a third seat
/// opened later holds what the three-seat deal's third had; the logistics' own holdings as they were, and a seat's
/// while it is put in.
/// </summary>
TEST_CASE_ISOLATED("game: co-op seats: START0 dealt between two seats and among three, each mech with its pilot")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogistics& logistics = *GlobalLog();
    const Holdings own = OwnHoldings(logistics);
    const MCLogMechList& ownForce = *logistics.ForceMechList;
    const int32_t ownPoints = ResourcePoints;

    // Single player's start, as the deal reads it.
    CheckHoldings(own,
                  {.Force = "Commando A/BEAST, Commando W/HUNTER, Firestarter W/LYNX",
                   .Pilots = "HAWK",
                   .Components = "Heavy Flamer x1, Laser x1, SR Missile Pack x2, LRM Rack x1, Light Autocannon x1, "
                                 "Sensor - Basic x1",
                   .Points = 5000});

    // The running turn: the force from seat 0, HAWK next, then the components' copies in the inventory's order.
    MCCoopCampaign two = DealtCampaign(2);
    CHECK(MCIsRandomId(two.Id));
    CHECK_EQ(two.Planet, 0);
    CHECK_EQ(two.Mission, 0);
    CheckHoldings(HoldingsOf(two.Seats[0].Company),
                  {.Force = "Commando A/BEAST, Firestarter W/LYNX",
                   .Components = "Heavy Flamer x1, SR Missile Pack x1, LRM Rack x1, Sensor - Basic x1",
                   .Points = 5000});
    CheckHoldings(HoldingsOf(two.Seats[1].Company), {.Force = "Commando W/HUNTER",
                                                     .Pilots = "HAWK",
                                                     .Components = "Laser x1, SR Missile Pack x1, Light Autocannon x1",
                                                     .Points = 5000});
    REQUIRE_EQ(two.Openings.size(), size_t{1});

    MCCoopCampaign three = DealtCampaign(3);
    CHECK(three.Openings.empty());
    CheckHoldings(HoldingsOf(three.Seats[0].Company), {.Force = "Commando A/BEAST",
                                                       .Pilots = "HAWK",
                                                       .Components = "SR Missile Pack x1, Light Autocannon x1",
                                                       .Points = 5000});
    CheckHoldings(HoldingsOf(three.Seats[1].Company),
                  {.Force = "Commando W/HUNTER",
                   .Components = "Heavy Flamer x1, SR Missile Pack x1, Sensor - Basic x1",
                   .Points = 5000});
    CheckHoldings(HoldingsOf(three.Seats[2].Company),
                  {.Force = "Firestarter W/LYNX", .Components = "Laser x1, LRM Rack x1", .Points = 5000});

    // A third player later: what the three-seat deal's third had.
    CHECK_EQ(two.Seat(CyKey, Cy, CyPlayer), std::optional<size_t>(2));
    CheckHoldings(HoldingsOf(two.Seats[2].Company), HoldingsOf(three.Seats[2].Company));

    for (const MCCoopCampaign* campaign : {&two, &three})
    {
        for (const MCCoopSeat& seat : campaign->Seats)
        {
            MCTest::Scope scope(seat.Name);
            CheckConsistent(seat.Company);
        }
    }

    // The logistics' own holdings as they were; a seat's while it's put in.
    CHECK_EQ(logistics.ForceMechList.get(), &ownForce);
    CheckHoldings(OwnHoldings(logistics), own);
    CHECK_EQ(ResourcePoints, ownPoints);

    {
        const Holdings seated = HoldingsOf(two.Seats[1].Company);
        const MCCoopSeatInUse inUse(two.Seats[1].Company);
        CheckHoldings(OwnHoldings(logistics), seated);
    }

    CheckHoldings(OwnHoldings(logistics), own);
}

/// <summary>
/// A dealt seat's company saved by single player's save with the seat put in, and loaded back by single player's load
/// into an empty company put in, is the same: its mechs, each force mech's pilot, its spare pilots, components and
/// points.
/// </summary>
/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): Prometheus and Repulse start with two
/// vehicles and no 'Mech, so a third player had nothing to field in the first mission.
/// </summary>
TEST_CASE_ISOLATED("game: co-op seats: a start of two vehicles is dealt round again, so a third player has one too")
{
    if (!MCTestGame::Available() || !MCTestGame::StartLogistics())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    static constexpr std::string_view Lighter = "pv21800";
    static constexpr std::string_view Heavier = "pv21900";
    constexpr int32_t Points = 1000;
    // START0's campaign, its company Prometheus' start.
    const auto twoVehicles = []
    {
        std::optional<MCCoopCompany> start = MCCoopCompany::ReadStart(StartFile);
        REQUIRE(start.has_value());
        MCCoopCompany company;
        company.ForceVehicleList->AddVehicle(Heavier, false, false, true);
        company.ForceVehicleList->AddVehicle(Lighter, false, false, true);
        company.ResourcePoints = Points;
        return std::optional(std::move(company));
    };

    const std::optional<MCCoopCompany> start = twoVehicles();
    REQUIRE_EQ(start->ForceVehicleList->Vehicles.size(), size_t{2});
    const std::string lighter = start->ForceVehicleList->Vehicles.front()->FileName;
    const std::string heavier = start->ForceVehicleList->Vehicles.back()->FileName;
    REQUIRE(lighter != heavier);

    const std::optional<std::vector<MCCoopCompany>> two = MCCoopCompany::DealFor(2, twoVehicles);
    REQUIRE(two.has_value());
    REQUIRE_EQ(two->size(), size_t{2});
    CheckHoldings(HoldingsOf((*two)[0]), {.ForceVehicles = lighter, .Points = Points});
    CheckHoldings(HoldingsOf((*two)[1]), {.ForceVehicles = heavier, .Points = Points});

    const std::optional<std::vector<MCCoopCompany>> three = MCCoopCompany::DealFor(3, twoVehicles);
    REQUIRE(three.has_value());
    REQUIRE_EQ(three->size(), size_t{3});
    CheckHoldings(HoldingsOf((*three)[0]), {.ForceVehicles = lighter, .Points = Points});
    CheckHoldings(HoldingsOf((*three)[1]), {.ForceVehicles = heavier, .Points = Points});
    CheckHoldings(HoldingsOf((*three)[2]), {.ForceVehicles = lighter, .Points = Points});
    // One each of its own.
    CHECK((*three)[0].ForceVehicleList->Vehicles.front() != (*three)[2].ForceVehicleList->Vehicles.front());

    // A start with no vehicle to go round again is dealt as it is; one that's refused isn't dealt.
    const std::optional<std::vector<MCCoopCompany>> none =
        MCCoopCompany::DealFor(2, [] { return std::optional<MCCoopCompany>(std::in_place); });
    REQUIRE(none.has_value());
    CheckHoldings(HoldingsOf((*none)[1]), {});
    CHECK(!MCCoopCompany::DealFor(2, [] { return std::optional<MCCoopCompany>(); }).has_value());
}

TEST_CASE_ISOLATED("game: co-op seats: a seat's company saved and loaded back by single player's save is the same")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogistics& logistics = *GlobalLog();
    MCCoopCampaign campaign = DealtCampaign(2);

    for (size_t seat = 0; seat < campaign.Seats.size(); seat++)
    {
        const std::string name = std::format("co-op seat {}", seat);
        MCTest::Scope scope(name);
        MCCoopCompany& company = campaign.Seats[seat].Company;
        const Holdings dealt = HoldingsOf(company);

        {
            const MCCoopSeatInUse inUse(company);
            REQUIRE_EQ(MCLogistics::SaveCampaign(name), 0);
        }

        MCCoopCompany loaded;

        {
            const MCCoopSeatInUse inUse(loaded);
            REQUIRE_EQ(logistics.LoadCampaign(name, ".sav", false, true), 0);
        }

        CheckHoldings(HoldingsOf(loaded), dealt);
        CheckConsistent(loaded);
    }
}

/// <summary>
/// The expansion's start (XSTART0: five mechs in the force, each with its pilot; two spare Centipedes; SIREN spare;
/// 28 spare components; 10000 RP) dealt between two seats: the force from seat 0, the spare vehicles on in turn, then
/// SIREN, then the components' copies, 14 each.
/// </summary>
TEST_CASE_ISOLATED("game: co-op seats: the expansion's start dealt between two seats, its spare vehicles in turn")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    std::optional<MCCoopCompany> start = MCCoopCompany::ReadStart(ExpansionStartFile);
    REQUIRE(start.has_value());
    CheckHoldings(
        HoldingsOf(*start),
        {.Force = "Commando J/ROOSTER, Raven J/BARON, Centurion W/SPICE, Bushwacker W/THUNDER, JagerMech A/GOBLIN",
         .Vehicles = "Centipede, Centipede",
         .Pilots = "SIREN",
         .Components = "Heavy Flamer x2, PPC x1, Laser x4, Large PS Laser x1, Large Laser x1, ST SR Missile Pack "
                       "x3, SR Missile Pack x6, LRM Rack x5, Autocannon x1, Light Autocannon x2, Sensor - Basic x2",
         .Points = 10000});

    MCCoopCampaign campaign;
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.Seat(BobKey, Bob, BobPlayer).has_value());
    REQUIRE(campaign.DealStart(ExpansionStartFile));
    CHECK_EQ(campaign.Planet, 1);
    CheckHoldings(HoldingsOf(campaign.Seats[0].Company),
                  {.Force = "Commando J/ROOSTER, Centurion W/SPICE, JagerMech A/GOBLIN",
                   .Vehicles = "Centipede",
                   .Components =
                       "Heavy Flamer x1, PPC x1, Laser x2, Large Laser x1, ST SR Missile Pack x1, SR Missile Pack "
                       "x3, LRM Rack x3, Light Autocannon x1, Sensor - Basic x1",
                   .Points = 10000});
    CheckHoldings(HoldingsOf(campaign.Seats[1].Company),
                  {.Force = "Raven J/BARON, Bushwacker W/THUNDER",
                   .Vehicles = "Centipede",
                   .Pilots = "SIREN",
                   .Components =
                       "Heavy Flamer x1, Laser x2, Large PS Laser x1, ST SR Missile Pack x2, SR Missile Pack x3, "
                       "LRM Rack x2, Autocannon x1, Light Autocannon x1, Sensor - Basic x1",
                   .Points = 10000});

    for (const MCCoopSeat& seat : campaign.Seats)
    {
        MCTest::Scope scope(seat.Name);
        CheckConsistent(seat.Company);
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-campaigns.md, "ALL"; you, 13 Dec: the host's choice): a co-op campaign whose tech base is
/// ALL deals its start with the Clan side in the shop (every seat's, the logistics' one), and keeps it through its save:
/// read back, ALL, its facts say so, and it gives the same bytes. One without leaves the header as it was.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a campaign on ALL deals the Clan side into its shop and keeps ALL in its save")
{
    constexpr size_t FirstMechs = 10;
    constexpr size_t ClanMechs = 11;
    constexpr std::string_view AllTechHeader = "AllTech";

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogistics& logistics = *GlobalLog();
    const std::expected<std::vector<uint8_t>, std::string> plain = DealtCampaign(1).Image();
    REQUIRE(plain.has_value());
    CHECK(std::ranges::search(*plain, AllTechHeader).empty());
    CHECK_EQ(logistics.PurMechList->Mechs.size(), FirstMechs);

    MCCoopCampaign campaign;
    campaign.AllTech = true;
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.DealStart(StartFile));
    CHECK(!logistics.StartAllTech);
    CHECK(logistics.CampaignAllTech);
    CHECK_EQ(logistics.PurMechList->Mechs.size(), FirstMechs + ClanMechs);

    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*image);
    REQUIRE(facts.has_value());
    CHECK(facts->AllTech);
    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*image);
    REQUIRE(read.has_value());
    CHECK(read->AllTech);
    CHECK_EQ(logistics.PurMechList->Mechs.size(), FirstMechs + ClanMechs);
    CHECK_EQ(FirstDifference(read->Image(), image), std::optional<size_t>());
}

/// <summary>
/// A dealt two-seat campaign's save read back is the same campaign: each seat's key and name (as a FIT text holds it),
/// away, and company (its mechs, each force mech's pilot, its spare pilots, components and points), its opening, its id,
/// serial, mission and deal's turn; a third player later takes what the three-seat deal's third had. The same campaign
/// gives the same bytes, whatever the time played, and the campaign read back gives them again; the logistics is left at
/// the campaign's mission, its own holdings as they were. A campaign never dealt, or one the logistics isn't at, isn't
/// saved.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a dealt campaign's save read back is the same campaign, and gives the same bytes")
{
    constexpr uint32_t SavedSerial = 7;
    constexpr uint32_t SavedDealTurn = 1;
    constexpr float PlayedSeconds = 1234.5f;

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogistics& logistics = *GlobalLog();
    const Holdings own = OwnHoldings(logistics);
    MCCoopCampaign campaign = DealtCampaign(2);
    campaign.Serial = SavedSerial;
    campaign.DealTurn = SavedDealTurn;
    // A quote and a line's end, which a FIT text can't hold, left out.
    campaign.Seats[1].Name = "Bo\"b\r\n";
    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());

    // The time played isn't the campaign's.
    TotalScenarioTime += PlayedSeconds;
    TotalLogisticsTime += PlayedSeconds;
    CHECK_EQ(FirstDifference(campaign.Image(), image), std::optional<size_t>());

    const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(*image);
    REQUIRE(facts.has_value());
    CHECK_EQ(facts->Id, campaign.Id);
    CHECK_EQ(facts->Serial, SavedSerial);
    CHECK_EQ(facts->Mission, 0);
    CHECK_EQ(facts->Names, (std::vector<std::string>{std::string(Ann), std::string(Bob)}));

    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*image);
    REQUIRE(read.has_value());
    CHECK_EQ(read->Id, campaign.Id);
    CHECK_EQ(read->Serial, SavedSerial);
    CHECK_EQ(read->Planet, 0);
    CHECK_EQ(read->Mission, 0);
    CHECK_EQ(read->DealTurn, SavedDealTurn);
    CheckCompanies(*read, campaign);
    REQUIRE_EQ(read->Seats.size(), size_t{2});
    CHECK_EQ(read->Seats[0].Key, std::string(AnnKey));
    CHECK_EQ(read->Seats[0].Name, std::string(Ann));
    CHECK_EQ(read->Seats[1].Key, std::string(BobKey));
    CHECK_EQ(read->Seats[1].Name, std::string(Bob));
    CHECK(std::ranges::none_of(read->Seats, &MCCoopSeat::Present));
    CHECK_EQ(FirstDifference(read->Image(), image), std::optional<size_t>());

    // The logistics at the campaign's mission, its own holdings as they were.
    CHECK_EQ(logistics.CurrentMission, 0);
    CHECK_EQ(CurPlanet, 0);
    CheckHoldings(OwnHoldings(logistics), own);

    // Ann and Bob back in their seats, and a third player after the round trip: what the three-seat deal's third had.
    const MCCoopCampaign three = DealtCampaign(3);
    CHECK_EQ(read->Seat(AnnKey, Ann, AnnPlayer), std::optional<size_t>(0));
    CHECK_EQ(read->Seat(BobKey, Bob, BobPlayer), std::optional<size_t>(1));
    REQUIRE_EQ(read->Seat(CyKey, Cy, CyPlayer), std::optional<size_t>(2));
    CheckHoldings(HoldingsOf(read->Seats[2].Company), HoldingsOf(three.Seats[2].Company));
    CHECK(read->Openings.empty());

    // At another mission than the logistics', or never dealt: no save.
    campaign.Mission = 1;
    CHECK(!campaign.Image().has_value());
    CHECK(!MCCoopCampaign().Image().has_value());
}

/// <summary>
/// Seats' companies changed between missions round-trip: a mech one seat bought from the store and a pilot the other
/// hired, each with the seat put in, and points added: read back, each seat's holdings and the store's stock and hired
/// pilot as they were, and the same bytes.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a mech one seat bought, a pilot the other hired and points round-trip")
{
    // START0's store has no mech in stock and no pilot for hire: a later mission's purchase file stocks them.
    constexpr int32_t Stocked = 2;
    constexpr int32_t AddedPoints = 321;

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    MCLogistics& logistics = *GlobalLog();
    REQUIRE(!logistics.PurMechList->Mechs.empty());
    MCPurMech& bought = *logistics.PurMechList->Mechs.front();
    bought.CurVariant = 0;
    MCPurMechData& shown = *bought.Variants.front();
    shown.NumAvailable = Stocked;
    const std::string boughtFile = shown.FileName;
    const auto offShop = std::ranges::find(logistics.PurPilotList->Pilots, MCPurPilotData::OffShop,
                                           [](const std::shared_ptr<MCPurPilotData>& pilot) { return pilot->Status; });
    REQUIRE(offShop != logistics.PurPilotList->Pilots.end());
    MCPurPilotData& hired = **offShop;
    hired.Status = MCPurPilotData::ForHire;
    const std::string hiredCallsign = hired.Callsign;
    const int32_t buyerPoints = campaign.Seats[1].Company.ResourcePoints;
    const int32_t hirerPoints = campaign.Seats[0].Company.ResourcePoints;

    {
        const MCCoopSeatInUse inUse(campaign.Seats[1].Company);
        MCStore::BuyMechs(bought, 1, shown.Cost);
    }

    {
        const MCCoopSeatInUse inUse(campaign.Seats[0].Company);
        MCStore::HirePilot(hired, hired.Cost);
    }

    campaign.Seats[0].Company.ResourcePoints += AddedPoints;
    CHECK_EQ(campaign.Seats[1].Company.ResourcePoints, buyerPoints - shown.Cost);
    CHECK_EQ(campaign.Seats[1].Company.MechList->GetMechCount(), 1);
    CHECK_EQ(campaign.Seats[0].Company.ResourcePoints, hirerPoints - hired.Cost + AddedPoints);
    CHECK_EQ(campaign.Seats[0].Company.WarriorList->GetWarriorCount(), 1);
    CHECK_EQ(hired.Status, MCPurPilotData::Hired);

    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*image);
    REQUIRE(read.has_value());
    CheckCompanies(*read, campaign);
    CHECK_EQ(FirstDifference(read->Image(), image), std::optional<size_t>());

    // The store read back: the mech's stock one fewer, the pilot hired.
    const auto variant = std::ranges::find_if(
        GlobalLog()->PurMechList->Mechs, [&](const std::shared_ptr<MCPurMech>& mech)
        { return mech->Variants.front() != nullptr && mech->Variants.front()->FileName == boughtFile; });
    REQUIRE(variant != GlobalLog()->PurMechList->Mechs.end());
    CHECK_EQ((*variant)->Variants.front()->NumAvailable, Stocked - 1);
    const auto pilot = std::ranges::find(GlobalLog()->PurPilotList->Pilots, hiredCallsign,
                                         [](const std::shared_ptr<MCPurPilotData>& kept) { return kept->Callsign; });
    REQUIRE(pilot != GlobalLog()->PurPilotList->Pilots.end());
    CHECK_EQ((*pilot)->Status, MCPurPilotData::Hired);
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a MechWarrior a seat lost in a mission round-trips
/// killed, as the host's shop has them, though the campaign's opening (the next seat's company) holds a copy of them
/// alive: read back, the shop says killed, and the campaign gives the same bytes, as each guest's copy must. Red before:
/// the opening, read last, left the shop saying the MechWarrior lived (a guest's save after 1-1 had them alive).
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a MechWarrior a seat lost round-trips killed, the opening's copy alive")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    REQUIRE_EQ(campaign.Openings.size(), size_t{1});
    const auto holds = [](const MCCoopCompany& company, int32_t descIndex)
    {
        const auto in = [descIndex](const MCLogWarriorList& list)
        {
            return std::ranges::any_of(list.Warriors, [descIndex](const std::shared_ptr<MCLogWarrior>& warrior)
                                       { return warrior->DescIndex == descIndex; });
        };

        return in(*company.WarriorList) || in(*company.AssignedWarriorList);
    };

    // A seat's MechWarrior the opening holds a copy of, killed in a mission: their 'Mech released to the bay, they leave
    // the seat, and the shop marks them killed (MCLogistics::ReleaseFallen, ReadCampaignShopEnd; MCCoopSession::Apply).
    std::shared_ptr<MCLogWarrior> lost;
    MCCoopCompany* loser = nullptr;

    for (MCCoopSeat& seat : campaign.Seats)
    {
        for (const std::shared_ptr<MCLogWarrior>& warrior : seat.Company.AssignedWarriorList->Warriors)
        {
            if (lost == nullptr && holds(campaign.Openings.front(), warrior->DescIndex))
            {
                lost = warrior;
                loser = &seat.Company;
            }
        }
    }

    REQUIRE(lost != nullptr);
    const int32_t descIndex = lost->DescIndex;

    {
        const MCCoopSeatInUse inUse(*loser);
        lost->Health = 0.0f;
        lost->WarriorStatus = MCLogWarrior::StatusKilled;
        GlobalLog()->ReleaseFallen();
        REQUIRE_EQ(GlobalLog()->WarriorList->RemoveWarrior(*lost), 0);
    }

    REQUIRE(!holds(*loser, descIndex));
    GlobalLog()->PurPilotList->SetPilotStatus(descIndex, MCPurPilotData::Killed);
    const auto shopStatus = [descIndex]
    {
        const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = GlobalLog()->PurPilotList->Pilots;
        const auto found = std::ranges::find(pilots, descIndex, &MCPurPilotData::DescIndex);
        return found != pilots.end() ? (*found)->Status : -1;
    };

    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*image);
    REQUIRE(read.has_value());
    CHECK_EQ(shopStatus(), MCPurPilotData::Killed);
    CHECK(read->Openings.size() == 1 && holds(read->Openings.front(), descIndex));
    CHECK_EQ(FirstDifference(read->Image(), image), std::optional<size_t>());
}

/// <summary>
/// A seat's units keep their order through its image (the scan's co-op 4, campaigns 1 to 3): the orders, the drop and a
/// mission's losses name a unit by its place, on games that last read the seat at different times. Two vehicles in the
/// force and two spare, two 'Mechs alike in the bay, one damaged, and in the force: read back, each is where it was, and
/// the bytes the same. Red before: the vehicles came back the other way round, and the 'Mechs alike.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a seat's vehicles and 'Mechs alike come back in the order they were")
{
    constexpr std::array<std::string_view, 2> VehicleProfiles = {"PV20600", "PV21800"};
    constexpr std::string_view MechProfile = "PM100100";
    constexpr std::array<uint8_t, 2> Conditions = {1, 7};

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    MCCoopCompany& company = campaign.Seats[1].Company;

    {
        const MCCoopSeatInUse inUse(company);
        MCLogistics& logistics = *GlobalLog();

        for (const std::string_view profile : VehicleProfiles)
        {
            logistics.VehicleList->AddVehicle(profile, false, false, false);
            logistics.ForceVehicleList->AddVehicle(profile, false, false, false)->Assigned = true;
        }

        for (const uint8_t armor : Conditions)
        {
            logistics.MechList->AddMech(MechProfile, false, true, false)->Armor[0].CurArmor = armor;
        }

        logistics.NumberHoldings();
    }

    const auto vehicles = [](const MCLogVehicleList& list)
    {
        std::string names;

        for (const std::shared_ptr<MCLogVehicle>& vehicle : list.Vehicles)
        {
            names += std::format("{} ", vehicle->NameIndex);
        }

        return names;
    };

    const auto mechs = [](const MCLogMechList& list)
    {
        std::string names;

        for (const std::shared_ptr<MCLogMech>& mech : list.Mechs)
        {
            names += std::format("{}:{} ", mech->FileName, mech->Armor[0].CurArmor);
        }

        return names;
    };

    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*image);
    REQUIRE(read.has_value());
    const MCCoopCompany& back = read->Seats[1].Company;
    CHECK_EQ(vehicles(*back.ForceVehicleList), vehicles(*company.ForceVehicleList));
    CHECK_EQ(vehicles(*back.VehicleList), vehicles(*company.VehicleList));
    CHECK_EQ(mechs(*back.MechList), mechs(*company.MechList));
    CHECK_EQ(mechs(*back.ForceMechList), mechs(*company.ForceMechList));
    CHECK_EQ(FirstDifference(read->Image(), image), std::optional<size_t>());
}

/// <summary>
/// OB-098 (fixed; the scan's co-op 3): MechWarriors are numbered as they're read, never again from the start while the
/// logistics is up, and every co-op order reads a seat anew: the numbers pass 255. One dismissed past it goes himself,
/// paid once, and the one whose number is the low byte of his stays; one killed past it is gone as the seat is next
/// read. Red before: the other went, and the killed stayed.
/// </summary>
TEST_CASE_ISOLATED("game: a MechWarrior numbered past 255 is dismissed, or lost, himself (OB-098)")
{
    constexpr int32_t Past = 300;
    constexpr int32_t LowByte = Past & 0xff;
    constexpr float Deadly = 6.0f;
    constexpr size_t Hired = 3;

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    MCCoopCompany& company = campaign.Seats[1].Company;
    std::string dismissed;
    std::string stays;
    std::string killed;

    {
        const MCCoopSeatInUse inUse(company);
        MCLogistics& logistics = *GlobalLog();

        for (const std::shared_ptr<MCPurPilotData>& pilot : logistics.PurPilotList->Pilots)
        {
            if (pilot->Status == MCPurPilotData::OffShop && logistics.WarriorList->Warriors.size() < Hired)
            {
                MCStore::HirePilot(*pilot, 0);
            }
        }

        const std::vector<std::shared_ptr<MCLogWarrior>> spares = logistics.WarriorList->Warriors;
        REQUIRE_EQ(spares.size(), Hired);
        spares[0]->Id = LowByte;
        spares[1]->Id = Past;
        stays = spares[0]->Callsign;
        dismissed = spares[1]->Callsign;
        killed = spares[2]->Callsign;
        const int32_t points = ResourcePoints;
        const int32_t price = MCStore::Offer(*spares[1]).Each;
        CHECK(price > 0);
        CHECK(MCStore::Sell(*spares[1]) == MCStore::MCRefusal::None);
        CHECK_EQ(ResourcePoints, points + price);
        CHECK(!logistics.WarriorList->Exists(dismissed));
        CHECK(logistics.WarriorList->Exists(stays));
        CHECK(spares[1]->Sold);

        // Not the company's any more: nothing paid again.
        CHECK(MCStore::Sell(*spares[1]) == MCStore::MCRefusal::NotSpare);
        CHECK_EQ(ResourcePoints, points + price);
        CHECK_EQ(logistics.WarriorList->GetWarriorCount(), static_cast<int32_t>(Hired - 1));
        spares[2]->SetWounds(Deadly);
        CHECK_EQ(spares[2]->WarriorStatus, MCLogWarrior::StatusKilled);
    }

    const std::expected<std::vector<uint8_t>, std::string> image = company.Image();
    REQUIRE(image.has_value());
    GlobalLog()->NextWarriorID = Past;
    const std::expected<MCCoopCompany, std::string> read = MCCoopCompany::FromImage(*image);
    REQUIRE(read.has_value());
    CHECK(read->WarriorList->Exists(stays));
    CHECK(!read->WarriorList->Exists(killed));
}

/// <summary>
/// A game keeps the newest copy of each campaign in its save folder (<i>Id</i>.coop), which LOAD GAME doesn't list:
/// a save whose serial is newer takes the copy's place, an older or the same one doesn't; each campaign's copy apart,
/// listed by its id, serial, mission and names. A copy that doesn't read (another campaign's under its name, one cut
/// short) is refused and left out of the list, and the next save takes its place.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a game keeps the newest copy of each campaign, never an older or the same")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    campaign.Serial = 1;
    const std::expected<std::vector<uint8_t>, std::string> first = campaign.Image();
    REQUIRE(first.has_value());
    campaign.Serial = 2;
    const std::expected<std::vector<uint8_t>, std::string> second = campaign.Image();
    REQUIRE(second.has_value());

    CHECK(!MCCoopCampaign::ReadCopy(campaign.Id).has_value());
    CHECK(MCCoopCampaign::KeepCopy(*first) == MCCoopKept::Kept);
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(campaign.Id), first), std::optional<size_t>());
    CHECK(MCCoopCampaign::KeepCopy(*first) == MCCoopKept::NotNewer);
    CHECK(MCCoopCampaign::KeepCopy(*second) == MCCoopKept::Kept);
    CHECK(MCCoopCampaign::KeepCopy(*first) == MCCoopKept::NotNewer);
    CHECK(MCCoopCampaign::KeepCopy(*second) == MCCoopKept::NotNewer);
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(campaign.Id), second), std::optional<size_t>());

    // Another campaign's copy kept beside it.
    MCCoopCampaign other = DealtCampaign(2);
    const std::expected<std::vector<uint8_t>, std::string> otherImage = other.Image();
    REQUIRE(otherImage.has_value());
    CHECK(MCCoopCampaign::KeepCopy(*otherImage) == MCCoopKept::Kept);
    std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies();
    REQUIRE_EQ(copies.size(), size_t{2});
    const auto kept = std::ranges::find(copies, campaign.Id, &MCCoopCopy::Id);
    REQUIRE(kept != copies.end());
    CHECK_EQ(kept->Serial, uint32_t{2});
    CHECK_EQ(kept->Mission, 0);
    CHECK_EQ(kept->Names, (std::vector<std::string>{std::string(Ann), std::string(Bob)}));
    CHECK(std::ranges::find(copies, other.Id, &MCCoopCopy::Id) != copies.end());

    // LOAD GAME lists saves alone: the pinned save folder holds none, and making and reading the copies wrote none.
    MCSaves::Game().Refresh();
    CHECK(MCSaves::Game().All().empty());

    // Another campaign's save under a third id's name: refused, and left out.
    const auto writeCopy = [](std::string_view id, std::span<const uint8_t> bytes)
    {
        std::ofstream file(MCFileSystem::ResolveWrite(GamePath(SavePath, id, ".coop")), std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };

    const std::string foreign = MCRandomId();
    writeCopy(foreign, *otherImage);
    CHECK(!MCCoopCampaign::ReadCopy(foreign).has_value());
    copies = MCCoopCampaign::Copies();
    CHECK_EQ(copies.size(), size_t{2});
    CHECK(std::ranges::find(copies, foreign, &MCCoopCopy::Id) == copies.end());

    // The copy kept cut short: refused, and the next save, older or not, takes its place.
    writeCopy(campaign.Id, std::span(*second).first(second->size() / 2));
    CHECK(!MCCoopCampaign::ReadCopy(campaign.Id).has_value());
    CHECK(MCCoopCampaign::KeepCopy(*first) == MCCoopKept::Kept);
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(campaign.Id), first), std::optional<size_t>());

    // An id that isn't one names no file.
    CHECK(!MCCoopCampaign::ReadCopy("../start0").has_value());
}

/// <summary>
/// Port-only (Redux HD): HOST GAME's and CHOOSE CAMPAIGN's lists of kept copies read a copy whole only once its file has
/// changed (its size or time): a copy unchanged since it was read is listed as it was, unread; one written since is read
/// again; loading a copy reads it whole.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: the kept copies' list reads a copy again only once its file has changed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    campaign.Serial = 1;
    const std::expected<std::vector<uint8_t>, std::string> first = campaign.Image();
    REQUIRE(first.has_value());
    campaign.Serial = 2;
    const std::expected<std::vector<uint8_t>, std::string> second = campaign.Image();
    REQUIRE(second.has_value());
    REQUIRE(MCCoopCampaign::KeepCopy(*first) == MCCoopKept::Kept);
    const auto serialListed = [&campaign]() -> std::optional<uint32_t>
    {
        const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies();
        const auto copy = std::ranges::find(copies, campaign.Id, &MCCoopCopy::Id);
        return copy != copies.end() ? std::optional(copy->Serial) : std::nullopt;
    };

    CHECK_EQ(serialListed(), std::optional<uint32_t>(1));

    // Its bytes spoilt behind the list's back, its size and time as they were: listed as read, unread; loading it
    // reads it whole, and refuses it.
    const std::filesystem::path file =
        MCFileSystem::Resolve(GamePath(SavePath, campaign.Id, MCCoopCampaign::CopyExtension));
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(file);
    const auto overwrite = [&file](std::span<const uint8_t> bytes)
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };

    overwrite(std::vector<uint8_t>(first->size()));
    std::filesystem::last_write_time(file, written);
    CHECK_EQ(serialListed(), std::optional<uint32_t>(1));
    CHECK(!MCCoopCampaign::ReadCopy(campaign.Id).has_value());

    // Its time moved on: read again, refused, left out.
    constexpr std::chrono::seconds Later{2};
    std::filesystem::last_write_time(file, written + Later);
    CHECK_EQ(serialListed(), std::nullopt);

    // A newer save kept in its place: read, listed.
    REQUIRE(MCCoopCampaign::KeepCopy(*second) == MCCoopKept::Kept);
    CHECK_EQ(serialListed(), std::optional<uint32_t>(2));
}

/// <summary>
/// Port-only (the r16 review): a copy kept that this game doesn't read (another kind of file, one cut short, as a later
/// version's or a damaged one is) may still be its campaign's furthest: before a save takes its place, the host's or a
/// newer one, its bytes are backed up beside it (<i>Id</i>-0-<i>time</i>.coopbackup), as they were. One that can't be
/// read at all (a folder in its place) stays, the save not kept (red before: the save written over it, no backup).
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a copy kept that doesn't read is backed up before a save takes its place")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    const std::string copy = GamePath(SavePath, campaign.Id, MCCoopCampaign::CopyExtension);
    const std::string backups = GamePath(SavePath, "*", MCCoopCampaign::BackupExtension);
    const std::string garbage = "not a co-op save";
    const std::vector<std::pair<std::string_view, std::vector<uint8_t>>> unread = {
        {"another kind of file", std::vector<uint8_t>(garbage.begin(), garbage.end())},
        {"cut short",
         std::vector<uint8_t>(image->begin(), image->begin() + static_cast<std::ptrdiff_t>(image->size() / 2))},
    };

    for (const bool hosts : {true, false})
    {
        for (const auto& [what, bytes] : unread)
        {
            MCTest::Scope scope(std::format("{}, {}", what, hosts ? "the host's save" : "a newer save"));

            {
                std::ofstream file(MCFileSystem::ResolveWrite(copy), std::ios::binary | std::ios::trunc);
                file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            }

            REQUIRE(!MCCoopCampaign::ReadCopy(campaign.Id).has_value());
            CHECK((hosts ? MCCoopCampaign::KeepHostsCopy(*image, true) : MCCoopCampaign::KeepCopy(*image)) ==
                  MCCoopKept::Kept);
            CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(campaign.Id), image), std::optional<size_t>());
            const std::vector<std::string> made = MCFileSystem::FindFiles(backups);
            REQUIRE_EQ(made.size(), size_t{1});
            CHECK(made[0].starts_with(std::format("{}-0-", campaign.Id)));
            const std::filesystem::path backup = MCFileSystem::Resolve(GamePath(SavePath, made[0]));
            std::ifstream read(backup, std::ios::binary);
            CHECK(std::vector<uint8_t>(std::istreambuf_iterator<char>(read), {}) == bytes);
            read.close();
            REQUIRE(MCFileSystem::RemoveFile(GamePath(SavePath, made[0])));
        }
    }

    // A folder in its place: it doesn't read at all, so it stays, the save not kept.
    MCTestGuest::BlockCoopCopy(campaign.Id);
    CHECK(MCCoopCampaign::KeepHostsCopy(*image, true) == MCCoopKept::NotWritten);
    CHECK(MCCoopCampaign::KeepCopy(*image) == MCCoopKept::NotWritten);
    CHECK(std::filesystem::is_directory(MCFileSystem::Resolve(copy)));
    MCTestGuest::UnblockCoopCopy(campaign.Id);

    // One this game may not read stays too: red before, taken for none and written over. (Windows' permissions here only
    // stop a file being written.)
    const std::filesystem::path locked = MCFileSystem::Resolve(copy);

    {
        // (Written past this game, which knows what it wrote itself.)
        std::ofstream file(locked, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(image->data()), static_cast<std::streamsize>(image->size()));
    }

    std::filesystem::last_write_time(locked, std::filesystem::last_write_time(locked) - std::chrono::hours(1));
    const std::filesystem::perms readable = std::filesystem::status(locked).permissions();
    std::filesystem::permissions(locked, std::filesystem::perms::none);

    if (!std::ifstream(locked, std::ios::binary).is_open())
    {
        campaign.Serial++;
        const std::expected<std::vector<uint8_t>, std::string> later = campaign.Image();
        REQUIRE(later.has_value());
        CHECK(MCCoopCampaign::KeepHostsCopy(*later, false) == MCCoopKept::NotWritten);
        CHECK(MCCoopCampaign::KeepCopy(*later) == MCCoopKept::NotWritten);
    }

    std::filesystem::permissions(locked, readable);
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(campaign.Id), image), std::optional<size_t>());
}

/// <summary>
/// A co-op save damaged (a byte changed, two swapped so its checksum still adds up, cut short, empty, another file) is
/// refused before anything loads: read, checked or offered to keep; a seat's image damaged too. The logistics stays at
/// its campaign, its own holdings as they were, and the save itself still reads.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a damaged co-op save or seat's image is refused before anything loads")
{
    // Two places in the save's last image (an opening's), well inside its checksum's bytes.
    constexpr size_t NearEnd = 100;
    constexpr size_t NearerEnd = 50;

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogistics& logistics = *GlobalLog();
    MCCoopCampaign campaign = DealtCampaign(2);
    const Holdings own = OwnHoldings(logistics);
    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    REQUIRE(image->size() > NearEnd);
    const size_t first = image->size() - NearEnd;
    // The first byte past it that differs from it, so the swap changes the image.
    const auto differing = std::ranges::find_if(image->begin() + static_cast<std::ptrdiff_t>(image->size() - NearerEnd),
                                                image->end(), [&](uint8_t byte) { return byte != (*image)[first]; });
    REQUIRE(differing != image->end());
    std::vector<uint8_t> flipped = *image;
    flipped[image->size() / 2] ^= 1;
    MCFileSystem::RemoveFile(GamePath(SavePath, campaign.Id, ".coop"));

    const std::vector<std::pair<std::string_view, std::vector<uint8_t>>> damaged = {
        {"a byte changed", flipped},
        {"two bytes swapped", Swapped(*image, first, static_cast<size_t>(differing - image->begin()))},
        {"cut short", std::vector<uint8_t>(image->begin(), image->begin() + static_cast<std::ptrdiff_t>(first))},
        {"empty", {}},
        {"a seat's image alone", *campaign.Seats[0].Company.Image()},
    };

    for (const auto& [what, bytes] : damaged)
    {
        MCTest::Scope scope(what);
        CHECK(!MCCoopCampaign::Facts(bytes).has_value());
        CHECK(!MCCoopCampaign::FromImage(bytes).has_value());
        CHECK(MCCoopCampaign::KeepCopy(bytes) == MCCoopKept::Refused);
    }

    CHECK(!MCCoopCampaign::ReadCopy(campaign.Id).has_value());

    // A seat's image damaged: refused by its own check, before the load.
    std::expected<std::vector<uint8_t>, std::string> seat = campaign.Seats[0].Company.Image();
    REQUIRE(seat.has_value());
    (*seat)[seat->size() / 2] ^= 1;
    CHECK(!MCCoopCompany::FromImage(*seat).has_value());
    CHECK(!MCCoopCompany::FromImage(*image).has_value());

    // The logistics at its campaign, its own holdings as they were; the save itself still reads.
    CHECK_EQ(logistics.CurrentMission, 0);
    CheckHoldings(OwnHoldings(logistics), own);
    CHECK(MCCoopCampaign::FromImage(*image).has_value());
}

namespace
{
    /// <summary>The packets of <paramref name="file"/> (a save's image), unpacked.</summary>
    std::vector<std::vector<uint8_t>> PacketsIn(std::span<const uint8_t> file)
    {
        MCPacketFile packed;
        REQUIRE_EQ(packed.OpenImage("image", {file.begin(), file.end()}), 0);
        std::vector<std::vector<uint8_t>> packets;

        for (int32_t packet = 0; packet < packed.GetNumPackets(); packet++)
        {
            REQUIRE_EQ(packed.SeekPacket(packet), 0);
            std::vector<uint8_t>& bytes = packets.emplace_back(static_cast<size_t>(packed.GetPacketSize()));
            REQUIRE_EQ(packed.ReadPacket(packet, bytes), packed.GetPacketSize());
        }

        return packets;
    }

    /// <summary><paramref name="packets"/> as a co-op save's file holds them: each raw.</summary>
    std::vector<uint8_t> CoopFileOf(std::span<const std::vector<uint8_t>> packets)
    {
        MCPacketFile file;
        REQUIRE_EQ(file.Open("coop", MCFileMode::CreateInMemory), 0);
        file.Reserve(static_cast<int32_t>(packets.size()), true);

        for (size_t packet = 0; packet < packets.size(); packet++)
        {
            file.WritePacket(static_cast<int32_t>(packet), packets[packet], MCPacketStorage::Raw);
        }

        return file.CloseToImage();
    }

    /// <summary>A save's text <paramref name="bytes"/> without its lines that name <paramref name="entry"/> (and how many went).</summary>
    size_t TakeLinesOut(std::vector<uint8_t>& bytes, std::string_view entry)
    {
        std::string text(bytes.begin(), bytes.end());
        const std::string wanted = std::format(" {}=", entry);
        size_t gone = 0;

        for (size_t at = text.find(wanted); at != std::string::npos; at = text.find(wanted))
        {
            const size_t start = text.rfind('\n', at) + 1;
            text.erase(start, text.find('\n', at) + 1 - start);
            gone++;
        }

        bytes.assign(text.begin(), text.end());
        return gone;
    }

    /// <summary><paramref name="text"/>'s every <paramref name="from"/> made <paramref name="to"/>.</summary>
    void Replace(std::string& text, std::string_view from, std::string_view to)
    {
        for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
        {
            text.replace(at, from.size(), to);
        }
    }

    /// <summary>
    /// Co-op save <paramref name="save"/>, the parts of each seat's and opening's image as <paramref name="change"/>
    /// leaves them, each image's digest in the save's header its own.
    /// </summary>
    std::vector<uint8_t> WithImages(std::span<const uint8_t> save,
                                    const std::function<void(std::vector<std::vector<uint8_t>>& parts)>& change)
    {
        std::vector<std::vector<uint8_t>> packets = PacketsIn(save);
        std::string header(packets.front().begin(), packets.front().end());

        for (std::vector<uint8_t>& image : std::views::drop(packets, 1))
        {
            std::vector<std::vector<uint8_t>> parts = PacketsIn(image);
            change(parts);
            const std::expected<std::vector<uint8_t>, int32_t> packed =
                MCMissionLogisticsBridge::PackSaveImage("seat", parts);
            REQUIRE(packed.has_value());
            Replace(header, MCSha256::Hex(MCSha256::Of(image)), MCSha256::Hex(MCSha256::Of(*packed)));
            image = *packed;
        }

        packets.front().assign(header.begin(), header.end());
        return CoopFileOf(packets);
    }

    /// <summary>
    /// Co-op save <paramref name="save"/> as version <paramref name="version"/> made it before the numbers: none in its
    /// seats' images.
    /// </summary>
    std::vector<uint8_t> WithoutNumbers(std::span<const uint8_t> save, int32_t version)
    {
        const std::vector<uint8_t> unnumbered =
            WithImages(save,
                       [](std::vector<std::vector<uint8_t>>& parts)
                       {
                           size_t gone = 0;

                           for (std::vector<uint8_t>& part : parts)
                           {
                               gone += TakeLinesOut(part, MCLogistics::SeatNumberEntry);
                               gone += TakeLinesOut(part, MCLogistics::NextSeatNumberEntry);
                           }

                           CHECK(gone > 1);
                       });
        std::vector<std::vector<uint8_t>> packets = PacketsIn(unnumbered);
        std::string header(packets.front().begin(), packets.front().end());
        Replace(header, "Version=4", std::format("Version={}", version));
        packets.front().assign(header.begin(), header.end());
        return CoopFileOf(packets);
    }

    /// <summary>
    /// Co-op save <paramref name="save"/>, the first unit's profile with <paramref name="mark"/> in it (a kind's own) of
    /// each image that has one as <paramref name="change"/> leaves it.
    /// </summary>
    std::vector<uint8_t> WithFirstUnits(std::span<const uint8_t> save, std::string_view mark,
                                        const std::function<void(std::string& profile)>& change)
    {
        size_t changed = 0;
        std::vector<uint8_t> made = WithImages(save,
                                               [&](std::vector<std::vector<uint8_t>>& parts)
                                               {
                                                   for (std::vector<uint8_t>& part : parts)
                                                   {
                                                       std::string text(part.begin(), part.end());

                                                       if (text.contains(mark))
                                                       {
                                                           const std::string before = text;
                                                           change(text);
                                                           changed += text != before ? 1 : 0;
                                                           part.assign(text.begin(), text.end());
                                                           return;
                                                       }
                                                   }
                                               });
        CHECK(changed > 0);
        return made;
    }

    /// <summary>The numbers of <paramref name="company"/>'s things, in its lists' order (MCLogistics::GiveSeatNumbers').</summary>
    std::vector<uint32_t> NumbersOf(const MCCoopCompany& company)
    {
        std::vector<uint32_t> numbers;
        const auto add = [&numbers](const auto& things)
        {
            for (const auto& thing : things)
            {
                numbers.push_back(thing->SeatNumber);
            }
        };

        add(company.ForceMechList->Mechs);
        add(company.MechList->Mechs);
        add(company.ForceVehicleList->Vehicles);
        add(company.VehicleList->Vehicles);
        add(company.AssignedWarriorList->Warriors);
        add(company.WarriorList->Warriors);
        return numbers;
    }
}

/// <summary>
/// Port fix (Redux HD): a save another game sends, one of its units without its [General] block, or a 'Mech with a
/// vehicle's chassis or without an engine, is refused: the guest leaves the room with a line. Red before: it ended the guest's game, each time it joined.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: one with a unit that would end the game is refused")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The expansion's start: it deals each seat a vehicle too.
    const StartedCampaign started;
    MCCoopCampaign campaign;
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.Seat(BobKey, Bob, BobPlayer).has_value());
    REQUIRE(campaign.DealStart(ExpansionStartFile));
    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());

    // Its block named another way: refused as the save is read, so it never takes the place of the copy kept.
    constexpr std::string_view mechs = "\"MechProfile\"";

    for (const std::string_view mark :
         {mechs, std::string_view("\"GroundVehicleProfile\""), std::string_view("[PersonalityTraits]")})
    {
        const std::vector<uint8_t> noGeneral =
            WithFirstUnits(*image, mark, [](std::string& profile) { Replace(profile, "[General]", "[Generally]"); });
        CHECK(!MCCoopCampaign::Facts(noGeneral).has_value());
        CHECK(!MCCoopCampaign::FromImage(noGeneral).has_value());
    }

    // Its chassis a vehicle's, or a number the game's object file has no packet of: refused as early.
    const MCCoopCompany& dealt = campaign.Seats.front().Company;
    const std::vector<std::shared_ptr<MCLogVehicle>>& vehicles =
        dealt.VehicleList->Vehicles.empty() ? dealt.ForceVehicleList->Vehicles : dealt.VehicleList->Vehicles;
    REQUIRE(!vehicles.empty());
    constexpr uint32_t pastTheFile = 0x7fffffff;

    for (const uint32_t chassis : {static_cast<uint32_t>(vehicles.front()->Chassis), pastTheFile})
    {
        const std::vector<uint8_t> otherChassis =
            WithFirstUnits(*image, mechs,
                           [&](std::string& profile)
                           {
                               constexpr std::string_view entry = " Chassis=";
                               const size_t found = profile.find(entry);
                               REQUIRE(found != std::string::npos);
                               const size_t number = found + entry.size();
                               profile.replace(number, profile.find_first_not_of("0123456789", number) - number,
                                               std::to_string(chassis));
                           });
        REQUIRE(!MCCoopCampaign::Facts(otherChassis).has_value());
        CHECK(!MCCoopCampaign::FromImage(otherChassis).has_value());
    }

    // Its engine made another component.
    const auto lineOf = [](size_t component) { return std::format("MasterID={}\r\n", component); };
    const auto sensor = std::ranges::find(MasterComponentList, MCComponentForm::Sensor, &MCMasterComponent::Form);
    REQUIRE(sensor != MasterComponentList.end());
    const std::string sensorLine = lineOf(static_cast<size_t>(sensor - MasterComponentList.begin()));
    const std::vector<uint8_t> noEngine =
        WithFirstUnits(*image, mechs,
                       [&](std::string& profile)
                       {
                           for (size_t component = 0; component < MasterComponentList.size(); component++)
                           {
                               if (MasterComponentList[component].Form == MCComponentForm::Engine)
                               {
                                   Replace(profile, lineOf(component), sensorLine);
                               }
                           }
                       });
    CHECK(!MCCoopCampaign::FromImage(noEngine).has_value());
    CHECK(MCCoopCampaign::FromImage(*image).has_value());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a dealt campaign's things are each numbered in
/// their seat, from 1 in their lists' order; its save keeps them and each seat's next. A version 3 save, from before the
/// numbers, opens the same campaign, numbered so; its next save is of this version. Another version's is refused.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: one from before the numbers opens, its things numbered in their lists' order")
{
    constexpr int32_t BeforeNumbers = 3;

    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    const auto inOrder = [](const MCCoopCompany& company)
    {
        std::vector<uint32_t> numbers(NumbersOf(company).size());
        std::ranges::iota(numbers, 1u);
        return !numbers.empty() && NumbersOf(company) == numbers && company.NextSeatNumber == numbers.size() + 1;
    };

    for (const MCCoopSeat& seat : campaign.Seats)
    {
        CHECK(inOrder(seat.Company));
    }

    std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(*image);
    REQUIRE(read.has_value());

    for (const MCCoopSeat& seat : read->Seats)
    {
        CHECK(inOrder(seat.Company));
    }

    std::expected<MCCoopCampaign, std::string> older = MCCoopCampaign::FromImage(WithoutNumbers(*image, BeforeNumbers));
    REQUIRE(older.has_value());
    REQUIRE_EQ(older->Seats.size(), campaign.Seats.size());

    for (const MCCoopSeat& seat : older->Seats)
    {
        CHECK(inOrder(seat.Company));
    }

    const std::expected<std::vector<uint8_t>, std::string> again = older->Image();
    CHECK((again.has_value() && *again == *image));

    for (const int32_t version : {BeforeNumbers - 1, BeforeNumbers + 2})
    {
        CHECK(!MCCoopCampaign::FromImage(WithoutNumbers(*image, version)).has_value());
    }
}

/// <summary>
/// The drop isn't saved (the load takes a force vehicle out of it): the expansion's campaign, a seat's spare Centipede
/// in the drop, gives the same save as with it out, and it's still in the drop after.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a vehicle in the drop gives the same save as one out of it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign;
    REQUIRE(campaign.Seat(AnnKey, Ann, AnnPlayer).has_value());
    REQUIRE(campaign.Seat(BobKey, Bob, BobPlayer).has_value());
    REQUIRE(campaign.DealStart(ExpansionStartFile));
    const std::expected<std::vector<uint8_t>, std::string> image = campaign.Image();
    REQUIRE(image.has_value());
    REQUIRE_EQ(campaign.Seats[0].Company.VehicleList->GetVehicleCount(), 1);
    MCLogVehicle& centipede = *campaign.Seats[0].Company.VehicleList->Vehicles.front();
    centipede.Deployed = true;
    CHECK_EQ(FirstDifference(campaign.Image(), image), std::optional<size_t>());
    CHECK(centipede.Deployed);
}

namespace
{
    /// <summary><paramref name="message"/> with its byte at <paramref name="at"/> set to <paramref name="value"/>.</summary>
    std::vector<uint8_t> WithByte(std::vector<uint8_t> message, size_t at, uint8_t value)
    {
        REQUIRE(at < message.size());
        message[at] = value;
        return message;
    }

    /// <summary><paramref name="message"/> one byte longer (padded) or shorter (cut short).</summary>
    std::vector<uint8_t> Padded(std::vector<uint8_t> message)
    {
        message.push_back(0);
        return message;
    }

    std::vector<uint8_t> CutShort(std::vector<uint8_t> message)
    {
        message.pop_back();
        return message;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): co-op's messages between missions carry
/// what they say: a guest's ask for its seat (its key, signature and name), the host's seat table (its room's nonce,
/// the host's key and signature), a save in pieces under the wire's most put back together, and a logistics operation; one malformed (cut short, padded, an id that isn't one,
/// a name a save can't hold, a piece outside its image, an operation unknown) is refused.
/// </summary>
TEST_CASE("co-op: the seat, seat table, save and order messages carry what they say, and a malformed one is refused")
{
    // A guest's ask: its key, signature and name; a name too long is cut at a character's start. (The table's copy, port-
    // only, "Joining": when the host's copy's file was written.)
    constexpr int64_t CopyWritten = 1'765'000'000'000'000'000;
    MCCoopSignature signature{};
    std::iota(signature.begin(), signature.end(), uint8_t{1});
    const MCCoopSeatAsk ask{.Key = std::string(AnnKey), .Signature = signature, .Name = "Ann"};
    const std::vector<uint8_t> askMessage = MCCoopSeatMessage(ask);
    CHECK_EQ(LinkupHeaderOf(askMessage), GuaranteedHeader(MCMPMessageType::CoopSeat));
    CHECK(MCReadCoopSeat(askMessage) == std::optional(ask));
    const std::string longName = std::string(MCCoopMostName - 1, 'x') + "\xc3\xa9";
    const std::optional<MCCoopSeatAsk> cut =
        MCReadCoopSeat(MCCoopSeatMessage({.Key = std::string(AnnKey), .Name = longName}));
    REQUIRE(cut.has_value());
    CHECK_EQ(cut->Name, std::string(MCCoopMostName - 1, 'x'));
    CHECK(!MCReadCoopSeat(Padded(askMessage)).has_value());
    CHECK(!MCReadCoopSeat(CutShort(askMessage)).has_value());
    // No key; a name a save can't hold.
    CHECK(!MCReadCoopSeat(MCCoopSeatMessage({.Name = "Ann"})).has_value());
    CHECK(!MCReadCoopSeat(MCCoopSeatMessage({.Key = std::string(AnnKey), .Name = "A\"nn"})).has_value());
    CHECK(!MCReadCoopSeat(MCCoopSeatMessage({.Key = std::string(AnnKey), .Name = "A\nnn"})).has_value());

    // The host's seat table: its campaign, then each seat, present or away (an away seat's player none); port-only
    // ("Joining"): the copy played, its planet and mission, the host's difficulty, each seat's company and the new one's.
    constexpr uint16_t TableMission = 13;
    constexpr uint8_t HardDifficulty = 2;
    const MCCoopSeatTable table{.CampaignId = std::string(SomeCampaign),
                                .Nonce = std::string(SomeRoom),
                                .HostKey = std::string(BobKey),
                                .HostSignature = signature,
                                .Serial = 4,
                                .CopyPlayer = BobPlayer,
                                .CopySaved = CopyWritten,
                                .Planet = 1,
                                .Mission = TableMission,
                                .Difficulty = HardDifficulty,
                                .Opening = MCCoopStock{.Mechs = 2, .Pilots = 3, .Points = 90'000},
                                .Rows = {{.Name = "Bob",
                                          .Player = BobPlayer,
                                          .Present = true,
                                          .Stock = {.Mechs = 6, .Pilots = 8, .Points = 412'800}},
                                         {.Name = "Ann", .Stock = {.Mechs = 5, .Pilots = 7, .Points = 268'000}}}};
    const std::vector<uint8_t> tableMessage = MCCoopSeatsMessage(table);
    CHECK_EQ(LinkupHeaderOf(tableMessage), GuaranteedHeader(MCMPMessageType::CoopSeats));
    CHECK(MCReadCoopSeats(tableMessage) == std::optional(table));
    CHECK(!MCReadCoopSeats(Padded(tableMessage)).has_value());
    CHECK(!MCReadCoopSeats(CutShort(tableMessage)).has_value());
    CHECK(!MCReadCoopSeats(MCCoopSeatsMessage({.Serial = 4})).has_value());
    // No nonce, or no host's key.
    MCCoopSeatTable bare = table;
    bare.Nonce.clear();
    CHECK(!MCReadCoopSeats(MCCoopSeatsMessage(bare)).has_value());
    bare = table;
    bare.HostKey.clear();
    CHECK(!MCReadCoopSeats(MCCoopSeatsMessage(bare)).has_value());
    // More seats than a campaign has; a seat neither present nor away.
    const size_t countAt = sizeof(MCMPCoopSeatsMessage) - 1;
    CHECK(!MCReadCoopSeats(WithByte(tableMessage, countAt, MCCoopMostSeats + 1)).has_value());
    const size_t presentAt = sizeof(MCMPCoopSeatsMessage) + offsetof(MCMPCoopSeatsEntry, Present);
    CHECK(!MCReadCoopSeats(WithByte(tableMessage, presentAt, 2)).has_value());
    // A difficulty, planet or new seat's flag past those there are (the bytes before the count, as the head lays them).
    const size_t hasOpeningAt = countAt - 1;
    const size_t planetAt = hasOpeningAt - 1;
    const size_t difficultyAt = planetAt - 1;
    CHECK(!MCReadCoopSeats(WithByte(tableMessage, difficultyAt, MCCoopDifficulties)).has_value());
    CHECK(!MCReadCoopSeats(WithByte(tableMessage, planetAt, MCCoopPlanets)).has_value());
    CHECK(!MCReadCoopSeats(WithByte(tableMessage, hasOpeningAt, 2)).has_value());
    // No new seat at a campaign's most seats.
    MCCoopSeatTable full = table;
    full.Opening.reset();
    CHECK(MCReadCoopSeats(MCCoopSeatsMessage(full)) == std::optional(full));

    // A save in pieces, each under the wire's most, put back together whole in order.
    constexpr size_t ImageBytes = 1500;
    std::vector<uint8_t> image(ImageBytes);

    for (size_t i = 0; i < image.size(); i++)
    {
        image[i] = static_cast<uint8_t>(i * 7);
    }

    const MCCoopImageHead head{.CampaignId = std::string(SomeCampaign), .Serial = 5};
    const std::vector<std::vector<uint8_t>> pieces = MCCoopImageMessages(MCMPMessageType::CoopSave, head, image);
    REQUIRE(pieces.size() >= 3);
    MCCoopAssembly assembly;
    std::vector<uint8_t> whole;
    MCCoopImageHead wholeHead;

    for (size_t i = 0; i < pieces.size(); i++)
    {
        CHECK(pieces[i].size() <= MCMultiPlayer::MaxWireMessage);
        CHECK_EQ(LinkupHeaderOf(pieces[i]), GuaranteedHeader(MCMPMessageType::CoopSave));
        std::optional<MCCoopImagePiece> piece = MCReadCoopImage(pieces[i]);
        REQUIRE(piece.has_value());
        CHECK(piece->Head == head);
        CHECK_EQ(assembly.Take(std::move(*piece), whole, wholeHead),
                 i + 1 < pieces.size() ? MCCoopAssembly::MCTaken::More : MCCoopAssembly::MCTaken::Whole);
    }

    CHECK(whole == image);
    CHECK(wholeHead == head);
    // A piece lost: the next is out of order, and the image is dropped.
    REQUIRE(assembly.Take(*MCReadCoopImage(pieces[0]), whole, wholeHead) == MCCoopAssembly::MCTaken::More);
    CHECK_EQ(assembly.Take(*MCReadCoopImage(pieces[2]), whole, wholeHead), MCCoopAssembly::MCTaken::OutOfOrder);
    CHECK_EQ(assembly.Take(*MCReadCoopImage(pieces[1]), whole, wholeHead), MCCoopAssembly::MCTaken::OutOfOrder);

    // A seat's state names its seat and the order it answers.
    const MCCoopImageHead stateHead{.CampaignId = std::string(SomeCampaign),
                                    .Serial = 6,
                                    .Revision = 2,
                                    .Order = 9,
                                    .Seat = 1,
                                    .Answer = MCCoopAnswer::Done,
                                    .Next = 70'000};
    const std::vector<std::vector<uint8_t>> states =
        MCCoopImageMessages(MCMPMessageType::CoopSeatState, stateHead, std::span(image).first(10));
    REQUIRE(states.size() == 1);
    CHECK_EQ(LinkupHeaderOf(states[0]), GuaranteedHeader(MCMPMessageType::CoopSeatState));
    REQUIRE(MCReadCoopImage(states[0]).has_value());
    CHECK(MCReadCoopImage(states[0])->Head == stateHead);
    // Cut short or padded; a piece past its image's end, of an image too long, of a seat past three, an answer unknown.
    CHECK(!MCReadCoopImage(Padded(states[0])).has_value());
    CHECK(!MCReadCoopImage(CutShort(states[0])).has_value());
    const auto withField = [&states](size_t at, auto value)
    {
        std::vector<uint8_t> message = states[0];
        std::memcpy(message.data() + at, &value, sizeof(value));
        return message;
    };

    // The piece's fields, from its end: its seat's next number, its answer, seat, order, count, total and offset
    // (MCMPCoopImageMessage).
    constexpr size_t answerAt = sizeof(MCMPCoopImageMessage) - sizeof(uint32_t) - sizeof(uint8_t);
    constexpr size_t seatAt = answerAt - sizeof(uint8_t);
    constexpr size_t totalAt = seatAt - 2 * sizeof(uint16_t) - sizeof(uint32_t);
    constexpr size_t offsetAt = totalAt - sizeof(uint32_t);
    CHECK(!MCReadCoopImage(withField(offsetAt, uint32_t{1})).has_value());
    CHECK(!MCReadCoopImage(withField(totalAt, MCCoopMostImage + 1)).has_value());
    CHECK(!MCReadCoopImage(withField(seatAt, static_cast<uint8_t>(MCCoopMostSeats))).has_value());
    CHECK(!MCReadCoopImage(withField(answerAt, uint8_t{4})).has_value());
    CHECK(!MCReadCoopImage(withField(sizeof(MCFIGuaranteedMessageHeader), uint8_t{'g'})).has_value());

    // A seat's state: what its save leaves out, a 'Mech's and a vehicle's each by its number, then the save; a save alone
    // (no order yet) too. A slider off its track put on it.
    MCCoopUnsaved unsaved;
    unsaved.Mechs.push_back(
        {.Number = 70'004,
         .Price = 9'275,
         .Rating = 41,
         .Arrived = {.Armor = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 255},
                     .Internals = {11, 12, 13, 14, 15, 16, 17, 18},
                     .EngineHits = 2},
         .Sliders = {.Armor = MCMechBay::KnobLeft, .Internal = 250, .Engine = MCMechBay::KnobRight}});
    unsaved.Mechs.push_back({.Number = 3, .Sliders = {.Armor = 0, .Internal = 30'000, .Engine = -1}});
    unsaved.Vehicles.push_back({.Number = 70'005, .Price = 1'200});
    const std::vector<uint8_t> stateImage = MCCoopStateImage(unsaved, image);
    const std::optional<MCCoopSeatState> state = MCReadCoopState(stateImage);
    REQUIRE(state.has_value());
    CHECK(state->Image == image);
    REQUIRE_EQ(state->Unsaved.Mechs.size(), 2u);
    CHECK(state->Unsaved.Mechs.front() == unsaved.Mechs.front());
    CHECK((state->Unsaved.Mechs.back().Sliders == MCLogMech::RepairSliderKnobs{.Armor = MCMechBay::KnobLeft,
                                                                               .Internal = MCMechBay::KnobRight,
                                                                               .Engine = MCMechBay::KnobLeft}));
    CHECK(state->Unsaved.Vehicles == unsaved.Vehicles);
    const std::optional<MCCoopSeatState> savedAlone = MCReadCoopState(MCCoopStateImage({}, image));
    REQUIRE(savedAlone.has_value());
    CHECK(savedAlone->Image == image);
    CHECK(savedAlone->Unsaved.Mechs.empty());
    // Cut short anywhere before the save's first byte, and no save at all: nothing.
    const size_t saveAt = stateImage.size() - image.size();

    for (size_t bytes = 0; bytes <= saveAt; bytes++)
    {
        CHECK(!MCReadCoopState(std::span(stateImage).first(bytes)).has_value());
    }

    // An order: its number, operation, kind, indexes, count, its seat, its things' numbers there, and their names.
    const MCCoopOrder order{.Number = 3,
                            .Op = MCCoopOp::BoardPilot,
                            .Kind = MCCoopUnitKind::Mech,
                            .Index = 2,
                            .Other = 1,
                            .Count = 1,
                            .Seat = 2,
                            .Unit = 70'001,
                            .OtherUnit = 12,
                            .First = 70'002,
                            .Name = "HUNTER",
                            .OtherName = "atlas"};
    const std::vector<uint8_t> orderMessage = MCCoopOrderMessage(order);
    CHECK_EQ(LinkupHeaderOf(orderMessage), GuaranteedHeader(MCMPMessageType::CoopOrder));
    CHECK(MCReadCoopOrder(orderMessage) == std::optional(order));
    CHECK(!MCReadCoopOrder(Padded(orderMessage)).has_value());
    CHECK(!MCReadCoopOrder(CutShort(orderMessage)).has_value());
    // A 'Mech bay order: its 'Mech's list and its setting too.
    const MCCoopOrder bayOrder{.Number = 4,
                               .Op = MCCoopOp::TakeOutPart,
                               .Index = 1,
                               .Other = 5,
                               .Name = "Commando W",
                               .Place = MCCoopBayList::Spare,
                               .Value = 7};
    CHECK(MCReadCoopOrder(MCCoopOrderMessage(bayOrder)) == std::optional(bayOrder));
    // A MechWarrior moved: both 'Mechs' rows and files.
    const MCCoopOrder moveOrder{.Number = 5,
                                .Op = MCCoopOp::MovePilot,
                                .Index = 0,
                                .Other = 1,
                                .Pilot = 70'003,
                                .Name = "Commando A",
                                .OtherName = "Firestarter W"};
    CHECK(MCReadCoopOrder(MCCoopOrderMessage(moveOrder)) == std::optional(moveOrder));
    // No number; an operation, kind or list unknown; a place before the first; none of a thing, or more than a deal's
    // most; a setting below zero.
    const auto changed = [&order](auto change)
    {
        MCCoopOrder bad = order;
        change(bad);
        return MCReadCoopOrder(MCCoopOrderMessage(bad));
    };

    CHECK(!changed([](MCCoopOrder& bad) { bad.Number = 0; }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Op = static_cast<MCCoopOp>(MCCoopOps); }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Kind = static_cast<MCCoopUnitKind>(2); }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Index = -1; }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Other = -1; }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Count = 0; }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Count = 200; }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Place = static_cast<MCCoopBayList>(2); }).has_value());
    CHECK(!changed([](MCCoopOrder& bad) { bad.Value = -1; }).has_value());
}

/// <summary>
/// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "After the mission"): the host's results of a
/// co-op mission carry each seat's share and every MechWarrior's skills and rank before and after; one malformed (cut
/// short, padded, more seats than a campaign has, a rank past Elite) is refused.
/// </summary>
TEST_CASE("co-op: the results message carries the host's shares and gains, and a malformed one is refused")
{
    constexpr auto Elite = static_cast<uint8_t>(MCPilotRank::Elite);
    const MCCoopResults results{
        .Shares = {4'000, 4'000, 2'000},
        .Pilots = {
            MCCoopGains{.Fielded = 0, .Before = {40, 50, 30, 20}, .After = {41, 50, 30, 21}, .OldRank = 1, .Rank = 2},
            MCCoopGains{
                .Fielded = 7, .Before = {79, 80, 1, 0}, .After = {80, 80, 1, 0}, .OldRank = Elite, .Rank = Elite}}};
    const std::vector<uint8_t> message = MCCoopResultsMessage(results);
    CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::CoopResults));
    CHECK(MCReadCoopResults(message) == std::optional(results));
    CHECK(MCReadCoopResults(MCCoopResultsMessage({})) == std::optional(MCCoopResults{}));
    CHECK(!MCReadCoopResults(Padded(message)).has_value());
    CHECK(!MCReadCoopResults(CutShort(message)).has_value());

    // More seats than a campaign has; a rank past Elite, before or after.
    std::vector<uint8_t> seats = MCCoopResultsMessage({.Shares = {1, 2, 3}});
    seats[sizeof(MCFIGuaranteedMessageHeader)] = static_cast<uint8_t>(MCCoopMostSeats + 1);
    seats.insert(seats.end(), sizeof(int32_t), 0);
    CHECK(!MCReadCoopResults(seats).has_value());
    MCCoopResults ranked = results;
    ranked.Pilots[0].Rank = Elite + 1;
    CHECK(!MCReadCoopResults(MCCoopResultsMessage(ranked)).has_value());
    ranked = results;
    ranked.Pilots[1].OldRank = Elite + 1;
    CHECK(!MCReadCoopResults(MCCoopResultsMessage(ranked)).has_value());
}

/// <summary>
/// Port-only (Redux HD): what a co-op host's mission gave each seat travels whole, the first of more than a message
/// carries; one malformed (cut short, padded, a seat past the most a campaign has, none of a component) is refused.
/// </summary>
TEST_CASE("co-op: the salvage message says who got what, and a malformed one is refused")
{
    const std::vector<MCCoopSpoil> spoils = {{.Seat = 0, .Unit = 513}, {.Seat = 1, .MasterId = 12, .Count = 3}};
    const std::vector<uint8_t> message = MCCoopSpoilsMessage(spoils);
    CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCMPMessageType::CoopSpoils));
    CHECK(MCReadCoopSpoils(message) == std::optional(spoils));
    CHECK(MCReadCoopSpoils(MCCoopSpoilsMessage({})) == std::optional(std::vector<MCCoopSpoil>()));
    CHECK(!MCReadCoopSpoils(Padded(message)).has_value());
    CHECK(!MCReadCoopSpoils(CutShort(message)).has_value());
    const std::vector<MCCoopSpoil> farSeat = {{.Seat = static_cast<uint8_t>(MCCoopMostSeats), .Unit = 1}};
    CHECK(!MCReadCoopSpoils(MCCoopSpoilsMessage(farSeat)).has_value());
    const std::vector<MCCoopSpoil> none = {{.Seat = 0, .MasterId = 1, .Count = 0}};
    CHECK(!MCReadCoopSpoils(MCCoopSpoilsMessage(none)).has_value());
    const std::vector<MCCoopSpoil> many(MCCoopMostSpoils + 1, spoils[0]);
    const std::optional<std::vector<MCCoopSpoil>> read = MCReadCoopSpoils(MCCoopSpoilsMessage(many));
    REQUIRE(read.has_value());
    CHECK_EQ(read->size(), MCCoopMostSpoils);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): a co-op trade's message carries both sides
/// whole, a player's word and the host's each in its own type; one malformed (cut short, padded, a seat with itself or past
/// the most, a thing twice or none of it, less than no points, a word in the other's type) is refused.
/// </summary>
TEST_CASE("co-op: a trade's message carries both its sides, and a malformed one is refused")
{
    const MCCoopTrade trade{.Number = 7,
                            .From = 1,
                            .To = 2,
                            .Gives = {.Things = {{.Kind = MCCoopThing::Mech, .Thing = 513},
                                                 {.Kind = MCCoopThing::Part, .Thing = 12, .Count = 300}},
                                      .Points = 0},
                            .Asks = {.Things = {{.Kind = MCCoopThing::MechWarrior, .Thing = 4}}, .Points = 1'250'000}};

    for (uint8_t act = 0; act <= static_cast<uint8_t>(MCCoopTradeAct::Refused); act++)
    {
        const auto word = static_cast<MCCoopTradeAct>(act);
        const std::vector<uint8_t> message = MCCoopTradeMessage(word, trade);
        CHECK_EQ(LinkupHeaderOf(message), GuaranteedHeader(MCCoopTradeAsked(word) ? MCMPMessageType::CoopTradeAsk
                                                                                  : MCMPMessageType::CoopTradeTold));
        CHECK(MCReadCoopTrade(message) == std::optional(std::pair(word, trade)));
    }

    const std::vector<uint8_t> message = MCCoopTradeMessage(MCCoopTradeAct::Make, trade);
    CHECK(!MCReadCoopTrade(Padded(message)).has_value());
    CHECK(!MCReadCoopTrade(CutShort(message)).has_value());

    // The word the other's, or none there is.
    for (const uint8_t act : {static_cast<uint8_t>(MCCoopTradeAct::Done), uint8_t{200}})
    {
        MCMPCoopTradeMessage head;
        std::memcpy(&head, message.data(), sizeof(head));
        head.Act = act;
        std::vector<uint8_t> wrong = message;
        std::memcpy(wrong.data(), &head, sizeof(head));
        CHECK(!MCReadCoopTrade(wrong).has_value());
    }

    const auto changed = [&trade](const auto& change)
    {
        MCCoopTrade bad = trade;
        change(bad);
        return MCReadCoopTrade(MCCoopTradeMessage(MCCoopTradeAct::Make, bad));
    };

    CHECK(changed([](MCCoopTrade& same) { same.Asks = {}; }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.Number = 0; }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.To = bad.From; }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.To = static_cast<uint8_t>(MCCoopMostSeats); }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.Asks.Points = -1; }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.Gives.Things[1].Count = 0; }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.Gives.Things[0].Thing = 0; }).has_value());
    CHECK(!changed([](MCCoopTrade& bad) { bad.Gives.Things[0].Kind = static_cast<MCCoopThing>(9); }).has_value());

    // The longest there can be is one message.
    MCCoopTrade most = trade;
    most.Gives.Things.clear();
    most.Asks.Things.clear();

    for (uint32_t thing = 1; thing <= MCCoopMostTraded; thing++)
    {
        most.Gives.Things.push_back({.Kind = MCCoopThing::Mech, .Thing = thing});
    }

    CHECK(MCReadCoopTrade(MCCoopTradeMessage(MCCoopTradeAct::Make, most)) ==
          std::optional(std::pair(MCCoopTradeAct::Make, most)));
}

namespace
{
    /// <summary>Numbers <paramref name="company"/>'s things as a co-op campaign's seat's are.</summary>
    void GiveNumbers(MCCoopCompany& company)
    {
        const MCCoopSeatInUse inUse(company);
        GlobalLog()->NextSeatNumber = std::max(GlobalLog()->NextSeatNumber, uint32_t{1});
        GlobalLog()->GiveSeatNumbers();
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): a seat's account with ComStar: points lent and
/// paid back, no more than owed or held; 15% interest and a lease's 15,000 a mission, from the seat's points as far as they
/// go and the rest owed; the Mad Cat A a spare as any other, one at a time, given back as it stands for nothing, and its
/// price owed when the seat has it no longer.
/// </summary>
TEST_CASE_ISOLATED("game: co-op's ComStar lends, takes back and leases, and a mission takes its interest and the lease")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Lent = 20'000;
    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    MCCoopCompany& company = campaign.Seats[1].Company;
    GiveNumbers(company);
    const MCComStarAccount& account = company.ComStar;
    const int32_t held = company.ResourcePoints;
    const auto onSeat = [&company](const auto& act)
    {
        const MCCoopSeatInUse inUse(company);
        return act();
    };

    // Points: no less than one, no more than owed or held.
    CHECK(!onSeat([] { return MCComStar::Borrow(0) || MCComStar::Borrow(MCComStar::MostOwed + 1); }));
    CHECK(!onSeat([] { return MCComStar::PayBack(1); }));
    REQUIRE(onSeat([] { return MCComStar::Borrow(Lent); }));
    CHECK_EQ(company.ResourcePoints, held + Lent);
    CHECK_EQ(account.Owed, Lent);
    CHECK_EQ(onSeat([] { return MCComStar::MostToBorrow(); }), MCComStar::MostOwed - Lent);
    CHECK(!onSeat([] { return MCComStar::PayBack(Lent + 1); }));
    // A mission: the interest from the points while they last, the debt as it was; short of it, all of them, the rest owed.
    const auto mission = [&company, &account](int32_t points, int32_t taken, int32_t owed, bool finished = true)
    {
        const MCComStarAccount before = account;
        company.ResourcePoints = points;
        MCComStar::AfterMission(company, finished);
        CHECK_EQ(company.ResourcePoints, points - taken);
        CHECK_EQ(account.Owed, owed);
        CHECK_EQ(account.Taken, taken);
        CHECK_EQ(account.Added, owed - before.Owed);
        CHECK_EQ(account.Charges - before.Charges, (taken > 0 || owed > before.Owed ? 1U : 0U));
    };

    mission(50'000, 3'000, Lent);
    mission(3'000, 3'000, Lent);
    mission(1'000, 1'000, 22'000);
    mission(0, 0, 25'300);
    // One its player was away from: nothing.
    mission(50'000, 0, 25'300, false);
    company.ComStar.Owed = MCComStar::MostOwed;
    mission(0, 0, MCComStar::MostOwed);
    company.ComStar.Owed = Lent;
    CHECK_EQ(MCComStar::Interest(3), 0);
    CHECK_EQ(MCComStar::Interest(4), 1);
    company.ResourcePoints = 100;
    CHECK_EQ(onSeat([] { return MCComStar::MostToPayBack(); }), 100);
    company.ComStar.Owed = 0;

    // The lease: a new Mad Cat A, a spare as any other, and no second while it runs.
    const auto mechs = [&company] { return company.MechList->Mechs.size(); };
    const size_t before = mechs();
    REQUIRE(onSeat([] { return MCComStar::Lease(); }));
    CHECK_EQ(mechs(), before + 1);
    CHECK(!onSeat([] { return MCComStar::Lease(); }));
    CHECK_EQ(mechs(), before + 1);
    const std::shared_ptr<MCLogMech> leased = onSeat([] { return MCComStar::LeasedMech(); });
    REQUIRE(leased != nullptr);
    CHECK_EQ(leased->CurTonnage, 75.0f);
    CHECK(onSeat([&leased] { return MCStore::Offer(*leased).Why; }) == MCStore::MCRefusal::None);
    mission(20'000, MCComStar::LeaseCost, 0);
    mission(5'000, 5'000, 10'000);
    // The interest and the lease at once.
    mission(16'600, 16'500, 10'000);

    // Given back: nothing more owed, and no more of the lease.
    REQUIRE(onSeat([] { return MCComStar::Return(); }));
    CHECK_EQ(mechs(), before);
    CHECK_EQ(account.Owed, 10'000);
    CHECK(!onSeat([] { return MCComStar::Return(); }));
    CHECK_EQ(account.Owed, 10'000);
    mission(20'000, 1'500, 10'000);

    // Damaged, and in the force with a MechWarrior: taken as it stands, the force's row closed up, the MechWarrior a spare.
    company.ComStar.Owed = 0;
    const size_t force = company.ForceMechList->Mechs.size();
    const size_t aboard = company.AssignedWarriorList->Warriors.size();
    const size_t pilots = company.WarriorList->Warriors.size();
    REQUIRE(onSeat([] { return MCComStar::Lease(); }));
    REQUIRE(onSeat(
        []
        {
            const std::shared_ptr<MCLogMech> mech = MCComStar::LeasedMech();
            mech->Armor[0].CurArmor -= 1;
            return MCMechBay::JoinForce(*mech);
        }));
    CHECK_EQ(company.ForceMechList->Mechs.size(), force + 1);
    CHECK(onSeat([] { return MCComStar::LeasedMech(); }) == company.ForceMechList->Mechs.front());
    REQUIRE(onSeat([] { return MCComStar::Return(); }));
    CHECK_EQ(company.ForceMechList->Mechs.size(), force);
    CHECK_EQ(company.AssignedWarriorList->Warriors.size() + company.WarriorList->Warriors.size(), aboard + pilots);
    CHECK_EQ(mechs(), before);
    CHECK_EQ(account.Owed, 0);

    // Sold as any other: its lease runs on till it's ended, which its price is owed for, once.
    REQUIRE(onSeat([] { return MCComStar::Lease(); }));
    const std::shared_ptr<MCLogMech> sold = onSeat([] { return MCComStar::LeasedMech(); });
    REQUIRE(sold != nullptr);
    CHECK_EQ(onSeat([&sold] { return MCStore::Sell(*sold); }), MCStore::MCRefusal::None);
    CHECK_EQ(mechs(), before);
    CHECK(onSeat([] { return MCComStar::Leasing(); }));
    CHECK(onSeat([] { return MCComStar::LeasedMech(); }) == nullptr);
    mission(20'000, MCComStar::LeaseCost, 0);
    // A guest's RETURN that comes just after a trade took the 'Mech: refused, its price not asked of one who saw none, nor
    // another Mad Cat of theirs taken for it.
    const auto returned = [&onSeat]
    {
        return onSeat(
            []
            {
                const uint32_t leasedNumber = GlobalLog()->ComStar.Leased;
                return MCCoopOrders::Apply(
                    {.Op = MCCoopOp::ReturnLease, .Unit = leasedNumber, .OtherUnit = leasedNumber});
            });
    };

    const auto players = [&onSeat]
    {
        return onSeat(
            []
            {
                std::shared_ptr<MCLogMech> mech =
                    GlobalLog()->MechList->AddMech(MCComStar::LeasedProfile, false, true, true);
                GlobalLog()->GiveSeatNumbers();
                return mech;
            });
    };

    CHECK(returned() == MCCoopAnswer::NotThere);
    CHECK_EQ(account.Owed, 0);
    const std::shared_ptr<MCLogMech> other = players();
    CHECK(onSeat([] { return MCComStar::LeasedMech(); }) == other);
    CHECK(returned() == MCCoopAnswer::NotThere);
    CHECK_EQ(mechs(), before + 1);
    onSeat([&other] { GlobalLog()->MechList->RemoveMech(*other); });
    REQUIRE(onSeat([] { return MCComStar::Return(); }));
    CHECK_EQ(mechs(), before);
    CHECK_EQ(account.Owed, MCComStar::MechPrice);
    CHECK_EQ(company.ResourcePoints, 5'000);
    CHECK(!onSeat([] { return MCComStar::Leasing() || MCComStar::Return(); }));
    CHECK_EQ(account.Owed, MCComStar::MechPrice);

    // The one leased goes back before the player's own; traded away and back, by another number, it does so still, for nothing.
    company.ComStar.Owed = 0;
    REQUIRE(onSeat([] { return MCComStar::Lease(); }));
    const std::shared_ptr<MCLogMech> back = onSeat([] { return MCComStar::LeasedMech(); });
    REQUIRE(back != nullptr);
    CHECK_EQ(back->DescIndex, MCComStar::LeasedDescIndex);
    const std::shared_ptr<MCLogMech> own = players();
    CHECK(own->SeatNumber > back->SeatNumber);
    CHECK(onSeat([] { return MCComStar::LeasedMech(); }) == back);
    back->SeatNumber = 0;
    onSeat([] { GlobalLog()->GiveSeatNumbers(); });
    CHECK(back->SeatNumber > own->SeatNumber);
    CHECK(onSeat([] { return MCComStar::LeasedMech(); }) == back);
    REQUIRE(onSeat([] { return MCComStar::Return(); }));
    CHECK(std::ranges::contains(company.MechList->Mechs, own));
    CHECK_EQ(mechs(), before + 1);
    CHECK_EQ(account.Owed, 0);

    // That price is the store's reckoning of the 'Mech, by its parts.
    CHECK_EQ(MCPurMechList::ReadVariant(MCComStar::LeasedProfile)->Cost, MCComStar::MechPrice);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): a seat's account is in its save, and a seat
/// with nothing on it saves the bytes it saved before there was one; figures no game gives are held to the rules'.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a seat's account with ComStar round-trips, and an empty one isn't in the bytes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    MCCoopCompany& company = campaign.Seats[1].Company;
    GiveNumbers(company);
    constexpr std::string_view Entries = "ComStar";
    const auto image = [&company]
    {
        std::expected<std::vector<uint8_t>, std::string> made = company.Image();
        REQUIRE(made.has_value());
        return *made;
    };

    const auto saysComStar = [&Entries](const std::vector<uint8_t>& bytes)
    {
        return std::ranges::any_of(PacketsIn(bytes), [&Entries](const std::vector<uint8_t>& packet)
                                   { return std::string(packet.begin(), packet.end()).contains(Entries); });
    };

    const std::vector<uint8_t> empty = image();
    CHECK(!saysComStar(empty));

    {
        const MCCoopSeatInUse inUse(company);
        REQUIRE(MCComStar::Borrow(12'345));
        REQUIRE(MCComStar::Lease());
    }

    constexpr int32_t Taken = 678;
    constexpr int32_t Added = 90;
    constexpr uint32_t Charges = 3;
    company.ComStar.Taken = Taken;
    company.ComStar.Added = Added;
    company.ComStar.Charges = Charges;
    const std::vector<uint8_t> kept = image();
    CHECK(saysComStar(kept));
    std::expected<MCCoopCompany, std::string> read = MCCoopCompany::FromImage(kept);
    REQUIRE(read.has_value());
    CHECK(read->ComStar == company.ComStar);
    CHECK_EQ(read->ComStar.Owed, 12'345);
    CHECK_EQ(read->ComStar.Taken, Taken);
    CHECK_EQ(read->ComStar.Added, Added);
    CHECK_EQ(read->ComStar.Charges, Charges);

    {
        const MCCoopSeatInUse inUse(*read);
        CHECK(MCComStar::LeasedMech() != nullptr);
    }

    // An account settled is none: as the seat was, but for the number its lease used.
    company.ComStar.Owed = -1;
    company.ComStar.Taken = -1;
    company.ComStar.Added = -1;
    std::expected<MCCoopCompany, std::string> bad = MCCoopCompany::FromImage(image());
    REQUIRE(bad.has_value());
    CHECK_EQ(bad->ComStar.Owed, 0);
    CHECK_EQ(bad->ComStar.Taken, 0);
    CHECK_EQ(bad->ComStar.Added, 0);

    // Single player's own campaign has no account.
    CHECK(GlobalLog()->ComStar == MCComStarAccount{});
}

namespace
{
    /// <summary>A dealt START0's seats in the 'Mech bay tests: seat 0's force a Commando A and a Firestarter W, seat 1's a Commando W.</summary>
    constexpr size_t TwoMechSeat = 0;
    constexpr size_t OneMechSeat = 1;

    /// <summary>
    /// A mission's damage in the 'Mech bay tests: the engine's hits, the armour and internal structure each location
    /// loses, and the body location destroyed (its structure none: single player won't drop the 'Mech).
    /// </summary>
    constexpr uint8_t EngineHitsTaken = 2;
    constexpr uint8_t ArmourTaken = 5;
    constexpr uint8_t StructureTaken = 2;
    constexpr size_t DestroyedLocation = 3;

    /// <summary>Points enough for every repair and refit the 'Mech bay tests make.</summary>
    constexpr int32_t PlentyOfPoints = 100000;

    /// <summary>A weapon copy's damage in the 'Mech bay tests.</summary>
    constexpr uint8_t WeaponHits = 1;

    /// <summary><paramref name="location"/>'s points less <paramref name="taken"/>, none below none.</summary>
    void Cut(MCLogMech::ArmorPoints& location, uint8_t taken)
    {
        location.CurArmor = location.CurArmor > taken ? static_cast<uint8_t>(location.CurArmor - taken) : 0;
    }

    /// <summary>
    /// <paramref name="mech"/> as a mission leaves a 'Mech single player won't drop: its engine hit, armour and internal
    /// structure off every location, one location destroyed.
    /// </summary>
    void Damage(MCLogMech& mech)
    {
        MCMechBay::EngineOf(mech)->Hits = EngineHitsTaken;

        for (MCLogMech::ArmorPoints& location : mech.Armor)
        {
            Cut(location, ArmourTaken);
        }

        for (MCLogMech::ArmorPoints& location : mech.Internals)
        {
            Cut(location, StructureTaken);
        }

        mech.Internals[DestroyedLocation].CurArmor = 0;
    }

    /// <summary>What REPAIR ALL on <paramref name="mech"/> costs, its three knobs' rest.</summary>
    int32_t RepairAllCost(const MCLogMech& mech)
    {
        return MCMechBay::RestCost(mech, MCMechBay::MCKnob::Armor) +
               MCMechBay::RestCost(mech, MCMechBay::MCKnob::Internal) +
               MCMechBay::RestCost(mech, MCMechBay::MCKnob::Engine);
    }

    /// <summary>The store's listed part of master component <paramref name="masterID"/>; none where it lists none.</summary>
    std::shared_ptr<MCLogInventoryItem> ListedPart(uint8_t masterID)
    {
        const std::vector<std::shared_ptr<MCLogInventoryItem>> parts = MCStore::ListedParts();
        const auto part = std::ranges::find(parts, masterID, &MCLogInventoryItem::MasterID);
        return part != parts.end() ? *part : nullptr;
    }

    /// <summary>
    /// <paramref name="mech"/>'s first weapon (other than master component <paramref name="other"/>) the store has
    /// (<paramref name="sold"/>) or has none of; none where it has no such weapon.
    /// </summary>
    std::shared_ptr<MCLogInventoryItem> StoreWeapon(const MCLogMech& mech, bool sold, int32_t other = -1)
    {
        for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
        {
            if (IsWeapon(ComponentForm(item->MasterID)) && !item->Stats.empty() && item->MasterID != other)
            {
                const std::shared_ptr<MCLogInventoryItem> part = ListedPart(item->MasterID);

                if (sold == (part != nullptr && part->Count != 0))
                {
                    return item;
                }
            }
        }

        return nullptr;
    }

    /// <summary>The spares in GlobalLog() of master component <paramref name="masterID"/> set to <paramref name="count"/>, listed again.</summary>
    void SetSpares(uint8_t masterID, int32_t count)
    {
        MCInventoryList& spares = *GlobalLog()->ComponentInventory;
        std::shared_ptr<MCLogInventoryItem> spare = spares.GetItemInfo(spares.GetIndexFromMasterID(masterID));

        if (spare == nullptr && count > 0)
        {
            spare = MCMechBay::AddSpare(masterID);
        }

        if (spare != nullptr)
        {
            spare->Count = count;
        }

        GlobalLog()->ReIndexInventory();
    }

    /// <summary>The spares in GlobalLog() of master component <paramref name="masterID"/>.</summary>
    int32_t SparesOf(uint8_t masterID)
    {
        const MCInventoryList& spares = *GlobalLog()->ComponentInventory;
        const std::shared_ptr<MCLogInventoryItem> spare = spares.GetItemInfo(spares.GetIndexFromMasterID(masterID));
        return spare != nullptr ? spare->Count : 0;
    }

    /// <summary>
    /// <paramref name="mech"/>'s first weapon damaged (a copy hit) as a mission leaves it, the store selling it
    /// (<paramref name="sold"/>) or not, with <paramref name="spares"/> of it in the spares; its master component.
    /// </summary>
    uint8_t DamageWeapon(MCLogMech& mech, bool sold, int32_t spares)
    {
        const std::shared_ptr<MCLogInventoryItem> weapon = StoreWeapon(mech, sold);
        REQUIRE(weapon != nullptr);
        weapon->Stats.front()->Hits = WeaponHits;
        SetSpares(weapon->MasterID, spares);
        return weapon->MasterID;
    }

    /// <summary>
    /// What the 'MECH BAY's orders change in the seat in GlobalLog(), to compare and show: each force and spare 'Mech's
    /// file, drop, armour and internal structure by location, knobs, tons, rating and fitted copies (component, item
    /// number, hits); the spares by component with their counts and rows; the points; the store's parts' counts.
    /// </summary>
    std::string BayText()
    {
        const MCLogistics& logistics = *GlobalLog();
        std::string text;

        for (const auto& [label, mechs] :
             {std::pair{"force", &logistics.ForceMechList->Mechs}, std::pair{"spare", &logistics.MechList->Mechs}})
        {
            for (const std::shared_ptr<MCLogMech>& mech : *mechs)
            {
                text += std::format("{} {} drop {} armour", label, mech->FileName, mech->Deployed);

                for (const MCLogMech::ArmorPoints& location : mech->Armor)
                {
                    text += std::format(" {}", location.CurArmor);
                }

                text += " structure";

                for (const MCLogMech::ArmorPoints& location : mech->Internals)
                {
                    text += std::format(" {}", location.CurArmor);
                }

                text += std::format(" knobs {} {} {} tons {:.2f} rating {} parts", mech->RepairSliders.Armor,
                                    mech->RepairSliders.Internal, mech->RepairSliders.Engine, mech->UsedTonnage,
                                    mech->BattleRating);

                for (const std::shared_ptr<MCLogInventoryItem>& item : mech->Inventory->Items)
                {
                    for (const std::shared_ptr<MCLogInventoryStat>& copy : item->Stats)
                    {
                        text += std::format(" {}:{}:{}", item->MasterID, copy->ItemNum, copy->Hits);
                    }
                }

                text += "\n";
            }
        }

        text += "spares";

        for (const std::shared_ptr<MCLogInventoryItem>& spare : logistics.ComponentInventory->Items)
        {
            text += std::format(" {}x{}@{}", spare->MasterID, spare->Count, spare->ListIndex);
        }

        text += std::format("\npoints {}\nstore", ResourcePoints);

        for (const std::shared_ptr<MCLogInventoryItem>& part : logistics.PurchaseComponents->Items)
        {
            text += std::format(" {}x{}", part->MasterID, part->Count);
        }

        return text;
    }

    /// <summary>A copy of a seat as the 'Mech bay tests see it: its BayText and its image.</summary>
    struct BaySeen
    {
        std::string Text;
        std::vector<uint8_t> Image;
    };

    /// <summary>The 'MECH BAY's calls a test makes on a seat, as MCLogisticsTabs makes them, the seat in GlobalLog().</summary>
    using BayCalls = std::function<void(MCLogistics&)>;

    /// <summary>An order a test gives (MCCoopOrders' function: out of a co-op session, done at once).</summary>
    using BayGive = std::function<std::optional<MCCoopAnswer>()>;

    /// <summary>
    /// A 'Mech bay order's test on one game: START0 dealt between two seats, seat <paramref name="seat"/> changed as a
    /// mission leaves it (the change's calls, the seat in GlobalLog()), and two copies of the seat read from its image,
    /// as the host reads a guest's seat back: the order's, on which MCCoopOrders does each order, and the screen's, on
    /// which the test calls MCMechBay as MCLogisticsTabs does. One store serves both: its parts' counts are put back
    /// before each.
    /// </summary>
    class BayTest
    {
    public:
        BayTest(size_t seat, const BayCalls& change)
        {
            MCCoopCampaign campaign = DealtCampaign(2);
            MCCoopCompany& company = campaign.Seats[seat].Company;

            {
                const MCCoopSeatInUse inUse(company);
                change(*GlobalLog());
            }

            const std::expected<std::vector<uint8_t>, std::string> image = company.Image();
            REQUIRE(image.has_value());

            for (std::optional<MCCoopCompany>* copy : {&_OrderSeat, &_ScreenSeat})
            {
                std::expected<MCCoopCompany, std::string> read = MCCoopCompany::FromImage(*image);
                REQUIRE(read.has_value());
                copy->emplace(std::move(*read));
            }

            // The store as the copies' image left it.
            for (const std::shared_ptr<MCLogInventoryItem>& part : GlobalLog()->PurchaseComponents->Items)
            {
                _Store.push_back(part->Count);
            }
        }

        /// <summary>
        /// <paramref name="give"/> done on the order's copy, then <paramref name="calls"/> on the screen's: the order
        /// answered <paramref name="expected"/>, and both copies the same after, the store and all, and not as before.
        /// </summary>
        void CheckAsScreen(const BayGive& give, MCCoopAnswer expected, const BayCalls& calls)
        {
            const BaySeen before = Seen(*_OrderSeat);
            const BaySeen ordered = GivenAsScreen(give, expected, calls);
            CHECK(ordered.Text != before.Text);
        }

        /// <summary>
        /// As <see cref="CheckAsScreen"/>, for a change the bay's text doesn't show (a MechWarrior's place): the seat's
        /// image not as before.
        /// </summary>
        void CheckImageAsScreen(const BayGive& give, MCCoopAnswer expected, const BayCalls& calls)
        {
            const BaySeen before = Seen(*_OrderSeat);
            const BaySeen ordered = GivenAsScreen(give, expected, calls);
            CHECK(ordered.Image != before.Image);
        }

        /// <summary><paramref name="give"/> answered <paramref name="expected"/> (refused, not there): nothing changed.</summary>
        void CheckNothingDone(const BayGive& give, MCCoopAnswer expected)
        {
            const BaySeen before = Seen(*_OrderSeat);
            CHECK_EQ(Answer(give), expected);
            const BaySeen after = Seen(*_OrderSeat);
            CHECK_EQ(after.Text, before.Text);
            CHECK(after.Image == before.Image);
        }

        /// <summary><paramref name="order"/> (made by the test) answered <paramref name="expected"/>: nothing changed.</summary>
        void CheckNothingDone(const MCCoopOrder& order, MCCoopAnswer expected)
        {
            CheckNothingDone([&order] { return std::optional(MCCoopOrders::Apply(MCCoopOrders::Numbered(order))); },
                             expected);
        }

        /// <summary><paramref name="look"/> with the order's copy in GlobalLog(), the store as before each: what it gives.</summary>
        template <class Look> auto OnOrderCopy(Look look)
        {
            StoreBack();
            const MCCoopSeatInUse inUse(*_OrderSeat);
            return look(*GlobalLog());
        }

    private:
        /// <summary>
        /// <paramref name="give"/> done on the order's copy, then <paramref name="calls"/> on the screen's: the order
        /// answered <paramref name="expected"/>, and both copies the same after; the order's copy as it is then.
        /// </summary>
        BaySeen GivenAsScreen(const BayGive& give, MCCoopAnswer expected, const BayCalls& calls)
        {
            CHECK_EQ(Answer(give), expected);
            BaySeen ordered = Seen(*_OrderSeat);
            StoreBack();

            {
                const MCCoopSeatInUse inUse(*_ScreenSeat);
                calls(*GlobalLog());
            }

            const BaySeen screened = Seen(*_ScreenSeat);
            CHECK_EQ(ordered.Text, screened.Text);
            CHECK(ordered.Image == screened.Image);
            return ordered;
        }

        /// <summary>The store's parts' counts as they were.</summary>
        void StoreBack()
        {
            const std::vector<std::shared_ptr<MCLogInventoryItem>>& parts = GlobalLog()->PurchaseComponents->Items;
            REQUIRE_EQ(parts.size(), _Store.size());

            for (size_t part = 0; part < parts.size(); part++)
            {
                parts[part]->Count = _Store[part];
            }
        }

        /// <summary><paramref name="give"/>'s answer, given with the order's copy in.</summary>
        MCCoopAnswer Answer(const BayGive& give)
        {
            const std::optional<MCCoopAnswer> answer = OnOrderCopy([&give](MCLogistics&) { return give(); });
            REQUIRE(answer.has_value());
            return *answer;
        }

        /// <summary><paramref name="copy"/> as it stands, the store as the last order or calls left it.</summary>
        static BaySeen Seen(MCCoopCompany& copy)
        {
            BaySeen seen;

            {
                const MCCoopSeatInUse inUse(copy);
                seen.Text = BayText();
            }

            const std::expected<std::vector<uint8_t>, std::string> image = copy.Image();
            REQUIRE(image.has_value());
            seen.Image = *image;
            return seen;
        }

        std::optional<MCCoopCompany> _OrderSeat;
        std::optional<MCCoopCompany> _ScreenSeat;
        std::vector<int32_t> _Store;
    };

    /// <summary>The force's first 'Mech in GlobalLog().</summary>
    MCLogMech& FirstForceMech(const MCLogistics& logistics)
    {
        REQUIRE(!logistics.ForceMechList->Mechs.empty());
        return *logistics.ForceMechList->Mechs.front();
    }

    /// <summary>The order on the force's first 'Mech, named <paramref name="name"/>, at <paramref name="index"/>.</summary>
    MCCoopOrder OrderNaming(MCCoopOp op, std::string_view name, int16_t index = 0)
    {
        return MCCoopOrder{.Number = 1, .Op = op, .Index = index, .Name = std::string(name)};
    }

    /// <summary>The 'Mech bay test seat's force's first 'Mech's damage, its points plenty.</summary>
    void DamagedWithPoints(MCLogistics& logistics)
    {
        Damage(FirstForceMech(logistics));
        ResourcePoints = PlentyOfPoints;
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a 'Mech bay order works on the force 'Mech
/// it names, as the 'MECH BAY works on the force's alone: a stored 'Mech is refused every one (shown as it is); a 'Mech
/// not at its place, or not the one named (the guest's view behind), isn't there. Nothing changes.
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: an order works on the force 'Mech it names, never a stored one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;

    // The Commando W damaged, then out of the force: a stored 'Mech.
    BayTest stored(OneMechSeat,
                   [](MCLogistics& logistics)
                   {
                       const std::shared_ptr<MCLogMech> mech = logistics.ForceMechList->Mechs.front();
                       DamagedWithPoints(logistics);
                       DamageWeapon(*mech, true, 1);
                       MCMechBay::LeaveForce(*mech);
                   });
    const auto spare = MCCoopBayList::Spare;
    const uint8_t weapon = stored.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            REQUIRE(logistics.ForceMechList->Mechs.empty());
            REQUIRE_EQ(logistics.MechList->Mechs.size(), 1u);
            return StoreWeapon(*logistics.MechList->Mechs.front(), true)->MasterID;
        });
    stored.CheckNothingDone([spare] { return MCCoopOrders::RepairMech(spare, 0); }, MCCoopAnswer::Refused);
    stored.CheckNothingDone(
        [spare] { return MCCoopOrders::MoveKnob(spare, 0, MCMechBay::MCKnob::Armor, MCMechBay::KnobRight); },
        MCCoopAnswer::Refused);
    stored.CheckNothingDone([spare] { return MCCoopOrders::RefitMech(spare, 0, true); }, MCCoopAnswer::Refused);
    stored.CheckNothingDone([spare, weapon] { return MCCoopOrders::FitPart(spare, 0, weapon); }, MCCoopAnswer::Refused);
    stored.CheckNothingDone([spare, weapon] { return MCCoopOrders::TakeOutPart(spare, 0, weapon, 0); },
                            MCCoopAnswer::Refused);

    // No force 'Mech there; one named otherwise, or past the list's end.
    stored.CheckNothingDone([] { return MCCoopOrders::RepairMech(MCCoopBayList::Force, 0); }, MCCoopAnswer::NotThere);
    MCCoopOrder renamed = OrderNaming(MCCoopOp::RepairMech, "Firestarter W");
    renamed.Place = spare;
    stored.CheckNothingDone(renamed, MCCoopAnswer::NotThere);
    MCCoopOrder past = OrderNaming(MCCoopOp::RepairMech, "Commando W", 1);
    past.Place = spare;
    stored.CheckNothingDone(past, MCCoopAnswer::NotThere);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): REPAIR ALL through an order, on a force
/// 'Mech a mission left undroppable (its engine hit, a location destroyed), does what the screen's does: the engine,
/// the structure and the armour whole at its price, the 'Mech droppable; short of points, what they pay for (still
/// done). With nothing damaged it's refused.
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: REPAIR ALL through an order repairs as the screen's, short of points too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    const BayCalls repairAll = [](MCLogistics& logistics)
    {
        MCLogMech& mech = FirstForceMech(logistics);
        MCMechBay::OutOfDrop(mech);
        static_cast<void>(MCMechBay::RepairAll(mech));
    };

    const BayGive order = [] { return MCCoopOrders::RepairMech(MCCoopBayList::Force, 0); };

    BayTest bay(OneMechSeat, DamagedWithPoints);
    const int32_t cost = bay.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            REQUIRE(MCDeploy::CantDrop(FirstForceMech(logistics)) != MCDeploy::MCRefusal::None);
            return RepairAllCost(FirstForceMech(logistics));
        });
    REQUIRE(cost > 0);
    bay.CheckAsScreen(order, MCCoopAnswer::Done, repairAll);
    bay.OnOrderCopy(
        [cost](MCLogistics& logistics)
        {
            CHECK(!MCMechBay::StructureDamaged(FirstForceMech(logistics)));
            CHECK(MCDeploy::CantDrop(FirstForceMech(logistics)) == MCDeploy::MCRefusal::None);
            CHECK_EQ(ResourcePoints, PlentyOfPoints - cost);
            return 0;
        });
    bay.CheckNothingDone(order, MCCoopAnswer::Refused);

    // Short of points: the engine a level, then what's left of them on the structure.
    BayTest shortOf(OneMechSeat,
                    [](MCLogistics& logistics)
                    {
                        Damage(FirstForceMech(logistics));
                        ResourcePoints = logistics.EngineCost + 1;
                    });
    shortOf.CheckAsScreen(order, MCCoopAnswer::Done, repairAll);
    shortOf.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            CHECK(MCMechBay::StructureDamaged(FirstForceMech(logistics)));
            CHECK_EQ(MCMechBay::EngineOf(FirstForceMech(logistics))->Hits, EngineHitsTaken - 1);
            CHECK(ResourcePoints < logistics.EngineCost);
            return 0;
        });
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): REPAIR FORCE through an order does what
/// the screen's does: each damaged force 'Mech's REPAIR ALL in turn; short of points the first whole, the second as far
/// as they go. With nothing damaged it's refused.
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: REPAIR FORCE through an order repairs as the screen's, short of points too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    const BayCalls repairForce = [](MCLogistics&)
    { static_cast<void>(MCMechBay::RepairEach(MCMechBay::ForceToRepair())); };
    const BayGive order = [] { return MCCoopOrders::RepairForce(); };
    const auto damageBoth = [](MCLogistics& logistics)
    {
        REQUIRE_EQ(logistics.ForceMechList->Mechs.size(), 2u);

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            Damage(*mech);
        }
    };

    BayTest whole(TwoMechSeat, [](MCLogistics&) { ResourcePoints = PlentyOfPoints; });
    whole.CheckNothingDone(order, MCCoopAnswer::Refused);

    BayTest bay(TwoMechSeat,
                [&damageBoth](MCLogistics& logistics)
                {
                    damageBoth(logistics);
                    ResourcePoints = PlentyOfPoints;
                });
    bay.CheckAsScreen(order, MCCoopAnswer::Done, repairForce);
    bay.OnOrderCopy(
        [](MCLogistics&)
        {
            CHECK(MCMechBay::ForceToRepair().empty());
            return 0;
        });
    bay.CheckNothingDone(order, MCCoopAnswer::Refused);

    BayTest shortOf(TwoMechSeat,
                    [&damageBoth](MCLogistics& logistics)
                    {
                        damageBoth(logistics);
                        const std::vector<std::shared_ptr<MCLogMech>>& mechs = logistics.ForceMechList->Mechs;
                        ResourcePoints = RepairAllCost(*mechs.front()) + RepairAllCost(*mechs.back()) / 2;
                    });
    shortOf.CheckAsScreen(order, MCCoopAnswer::Done, repairForce);
    shortOf.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            CHECK(!MCMechBay::StructureDamaged(*logistics.ForceMechList->Mechs.front()));
            CHECK(MCMechBay::StructureDamaged(*logistics.ForceMechList->Mechs.back()));
            return 0;
        });
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a repair knob moved through an order does
/// what the screen's slider does (MCMechBay::MoveKnob from where the 'Mech arrived): the armour whole, then back to
/// where it arrived (refunded), the engine whole, and again where it stands (a guest's drag back to it). Refused: a place
/// off the track or no engine level's, a knob the bay hasn't, an engine level the points don't reach.
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: a repair knob moved through an order repairs and refunds as the screen's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    const auto force = MCCoopBayList::Force;
    const auto armour = MCMechBay::MCKnob::Armor;
    const auto engine = MCMechBay::MCKnob::Engine;
    const auto moved = [](MCMechBay::MCKnob knob, int32_t place) -> BayCalls
    {
        return [knob, place](MCLogistics& logistics)
        {
            MCLogMech& mech = FirstForceMech(logistics);
            MCMechBay::OutOfDrop(mech);
            static_cast<void>(MCMechBay::MoveKnob(mech, MCMechBay::KnobsOf(mech), knob, place));
        };
    };

    const auto move = [force](MCMechBay::MCKnob knob, int32_t place) -> BayGive
    { return [force, knob, place] { return MCCoopOrders::MoveKnob(force, 0, knob, static_cast<int16_t>(place)); }; };

    BayTest bay(OneMechSeat, DamagedWithPoints);
    const int32_t armourStart = bay.OnOrderCopy([](MCLogistics& logistics)
                                                { return MCMechBay::KnobsOf(FirstForceMech(logistics)).ArmorStart; });
    const int32_t whole = MCMechBay::EngineKnob(0);
    bay.CheckAsScreen(move(armour, MCMechBay::KnobRight), MCCoopAnswer::Done, moved(armour, MCMechBay::KnobRight));
    bay.CheckAsScreen(move(armour, armourStart), MCCoopAnswer::Done, moved(armour, armourStart));
    bay.OnOrderCopy(
        [](MCLogistics&)
        {
            CHECK_EQ(ResourcePoints, PlentyOfPoints);
            return 0;
        });
    bay.CheckAsScreen(move(engine, whole), MCCoopAnswer::Done, moved(engine, whole));
    bay.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            CHECK_EQ(MCMechBay::EngineOf(FirstForceMech(logistics))->Hits, 0);
            CHECK_EQ(ResourcePoints, PlentyOfPoints - EngineHitsTaken * logistics.EngineCost);
            return 0;
        });

    // Where it stands (a guest's drag taken back to it before any other place went): done, not refused.
    bay.CheckNothingDone(move(engine, whole), MCCoopAnswer::Done);
    bay.CheckNothingDone(move(armour, MCMechBay::KnobRight + 1), MCCoopAnswer::Refused);
    bay.CheckNothingDone(move(engine, whole - 1), MCCoopAnswer::Refused);
    MCCoopOrder noKnob = OrderNaming(MCCoopOp::MoveKnob, "Commando W");
    noKnob.Other = static_cast<int16_t>(engine) + 1;
    noKnob.Value = static_cast<int16_t>(MCMechBay::KnobRight);
    bay.CheckNothingDone(noKnob, MCCoopAnswer::Refused);

    BayTest poor(OneMechSeat,
                 [](MCLogistics& logistics)
                 {
                     Damage(FirstForceMech(logistics));
                     ResourcePoints = 0;
                 });
    poor.CheckNothingDone(move(engine, whole), MCCoopAnswer::Refused);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): REFIT ALL through an order does what the
/// screen's does, the player's answer to its question carried: from a spare at once; the store's part bought on OK
/// (CANCEL refused, nothing done); its price short, the spares alone, then on OK the damaged weapon off; none to be
/// had, off on OK (CANCEL refused). With nothing damaged it's refused.
/// </summary>
TEST_CASE_ISOLATED(
    "game: co-op 'Mech bay: REFIT ALL through an order refits as the screen's, the player's answer carried")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    const auto force = MCCoopBayList::Force;
    const auto refit = [force](bool ok) -> BayGive
    { return [force, ok] { return MCCoopOrders::RefitMech(force, 0, ok); }; };
    const BayCalls fromSpares = [](MCLogistics& logistics)
    { static_cast<void>(MCMechBay::RefitEach({logistics.ForceMechList->Mechs.front()}, false)); };
    const BayCalls bought = [](MCLogistics& logistics)
    {
        const std::vector<std::shared_ptr<MCLogMech>> mechs = {logistics.ForceMechList->Mechs.front()};
        MCMechBay::BuyForRefit(MCMechBay::PlanRefit(mechs));
        static_cast<void>(MCMechBay::RefitEach(mechs, true));
    };

    const BayCalls stripped = [](MCLogistics& logistics)
    {
        const std::vector<std::shared_ptr<MCLogMech>> mechs = {logistics.ForceMechList->Mechs.front()};
        static_cast<void>(MCMechBay::RefitEach(mechs, false));
        MCMechBay::StripUnrepaired(*mechs.front());
        logistics.ReIndexInventory();
    };

    const auto weaponDamaged = [](MCLogistics& logistics)
    { return MCMechBay::ItemsDamaged(FirstForceMech(logistics)); };

    // A spare: refitted at once, the spare used.
    uint8_t weapon = 0;
    BayTest spare(OneMechSeat,
                  [&weapon](MCLogistics& logistics)
                  {
                      weapon = DamageWeapon(FirstForceMech(logistics), true, 1);
                      ResourcePoints = PlentyOfPoints;
                  });
    spare.CheckAsScreen(refit(false), MCCoopAnswer::Done, fromSpares);
    spare.OnOrderCopy(
        [weaponDamaged, weapon](MCLogistics& logistics)
        {
            CHECK(!weaponDamaged(logistics));
            CHECK_EQ(SparesOf(weapon), 0);
            CHECK_EQ(ResourcePoints, PlentyOfPoints);
            return 0;
        });
    spare.CheckNothingDone(refit(true), MCCoopAnswer::Refused);

    // The store's: CANCEL nothing, OK bought at its price.
    BayTest store(OneMechSeat,
                  [&weapon](MCLogistics& logistics)
                  {
                      weapon = DamageWeapon(FirstForceMech(logistics), true, 0);
                      ResourcePoints = PlentyOfPoints;
                  });
    store.CheckNothingDone(refit(false), MCCoopAnswer::Refused);
    store.CheckAsScreen(refit(true), MCCoopAnswer::Done, bought);
    store.OnOrderCopy(
        [weaponDamaged, weapon](MCLogistics& logistics)
        {
            CHECK(!weaponDamaged(logistics));
            CHECK_EQ(ResourcePoints, PlentyOfPoints - MasterComponentList[weapon].ResourcePoints);
            return 0;
        });

    // Its price short: the spares alone (none), then OK takes the weapon off.
    BayTest poor(OneMechSeat,
                 [&weapon](MCLogistics& logistics)
                 {
                     weapon = DamageWeapon(FirstForceMech(logistics), true, 0);
                     ResourcePoints = MasterComponentList[weapon].ResourcePoints - 1;
                 });
    const auto weaponsOf = [](MCLogistics& logistics, uint8_t masterID)
    {
        const MCInventoryList& fitted = *FirstForceMech(logistics).Inventory;
        return fitted.GetItemCount(masterID);
    };

    const int32_t fittedBefore = poor.OnOrderCopy([&](MCLogistics& logistics) { return weaponsOf(logistics, weapon); });
    poor.CheckAsScreen(refit(true), MCCoopAnswer::Done, stripped);
    poor.OnOrderCopy(
        [&](MCLogistics& logistics)
        {
            CHECK(!weaponDamaged(logistics));
            CHECK_EQ(weaponsOf(logistics, weapon), fittedBefore - 1);
            return 0;
        });

    // None to be had: CANCEL nothing, OK takes it off.
    BayTest none(OneMechSeat,
                 [&weapon](MCLogistics& logistics)
                 {
                     weapon = DamageWeapon(FirstForceMech(logistics), true, 0);
                     ListedPart(weapon)->Count = 0;
                     ResourcePoints = PlentyOfPoints;
                 });
    none.CheckNothingDone(refit(false), MCCoopAnswer::Refused);
    none.CheckAsScreen(refit(true), MCCoopAnswer::Done, bought);
    none.OnOrderCopy(
        [weaponDamaged](MCLogistics&)
        {
            CHECK_EQ(ResourcePoints, PlentyOfPoints);
            return 0;
        });
    CHECK(!none.OnOrderCopy(weaponDamaged));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): REFIT FORCE through an order does what the
/// screen's does on every force 'Mech with a part damaged: one from a spare, the other's from the store on OK (CANCEL
/// refused); short of the price, the spares alone, then on OK the rest off. With nothing damaged it's refused.
/// </summary>
TEST_CASE_ISOLATED(
    "game: co-op 'Mech bay: REFIT FORCE through an order refits as the screen's, the player's answer carried")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    const auto refit = [](bool ok) -> BayGive { return [ok] { return MCCoopOrders::RefitForce(ok); }; };
    const auto damageBoth = [](MCLogistics& logistics)
    {
        const std::vector<std::shared_ptr<MCLogMech>>& mechs = logistics.ForceMechList->Mechs;
        REQUIRE_EQ(mechs.size(), 2u);
        const uint8_t spared = DamageWeapon(*mechs.front(), true, 1);
        const std::shared_ptr<MCLogInventoryItem> bought = StoreWeapon(*mechs.back(), true, spared);
        REQUIRE(bought != nullptr);
        bought->Stats.front()->Hits = WeaponHits;
        SetSpares(bought->MasterID, 0);
    };

    BayTest whole(TwoMechSeat, [](MCLogistics&) { ResourcePoints = PlentyOfPoints; });
    whole.CheckNothingDone(refit(true), MCCoopAnswer::Refused);

    BayTest bay(TwoMechSeat,
                [&damageBoth](MCLogistics& logistics)
                {
                    damageBoth(logistics);
                    ResourcePoints = PlentyOfPoints;
                });
    bay.CheckNothingDone(refit(false), MCCoopAnswer::Refused);
    bay.CheckAsScreen(refit(true), MCCoopAnswer::Done,
                      [](MCLogistics&)
                      {
                          const std::vector<std::shared_ptr<MCLogMech>> mechs = MCMechBay::ForceToRefit();
                          MCMechBay::BuyForRefit(MCMechBay::PlanRefit(mechs));
                          static_cast<void>(MCMechBay::RefitEach(mechs, true));
                      });
    bay.OnOrderCopy(
        [](MCLogistics&)
        {
            CHECK(MCMechBay::ForceToRefit().empty());
            CHECK(ResourcePoints < PlentyOfPoints);
            return 0;
        });
    bay.CheckNothingDone(refit(true), MCCoopAnswer::Refused);

    // An OK to a question whose plan has changed since (another player spent the points: the weapons would come off).
    BayTest changed(TwoMechSeat,
                    [&damageBoth](MCLogistics& logistics)
                    {
                        damageBoth(logistics);
                        ResourcePoints = PlentyOfPoints;
                    });
    MCCoopOrder answered{.Op = MCCoopOp::RefitForce, .Value = 1};
    changed.OnOrderCopy(
        [&answered](MCLogistics&)
        {
            answered.OtherName = MCMechBay::RefitQuote(MCMechBay::PlanRefit(MCMechBay::ForceToRefit()));
            ResourcePoints = 0;
            return 0;
        });
    changed.CheckNothingDone([&answered] { return std::optional(MCCoopOrders::Apply(answered)); },
                             MCCoopAnswer::Refused);

    BayTest poor(TwoMechSeat,
                 [&damageBoth](MCLogistics& logistics)
                 {
                     damageBoth(logistics);
                     ResourcePoints = 0;
                 });
    poor.CheckAsScreen(refit(true), MCCoopAnswer::Done,
                       [](MCLogistics& logistics)
                       {
                           const std::vector<std::shared_ptr<MCLogMech>> mechs = MCMechBay::ForceToRefit();
                           static_cast<void>(MCMechBay::RefitEach(mechs, false));

                           for (const std::shared_ptr<MCLogMech>& mech : mechs)
                           {
                               MCMechBay::StripUnrepaired(*mech);
                           }

                           logistics.ReIndexInventory();
                       });
    poor.OnOrderCopy(
        [](MCLogistics&)
        {
            CHECK(MCMechBay::ForceToRefit().empty());
            CHECK_EQ(ResourcePoints, 0);
            return 0;
        });
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a spare part fitted through an order does
/// what the screen's does: a weapon taken out and its spare fitted back, the spare's count down, the tons back. Refused:
/// a part too heavy for the tons left; not there: a part the spares have no row of.
/// </summary>
TEST_CASE_ISOLATED(
    "game: co-op 'Mech bay: a spare part fitted through an order goes in as the screen's, refused too heavy")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    uint8_t weapon = 0;
    uint8_t heavy = 0;
    BayTest bay(OneMechSeat,
                [&](MCLogistics& logistics)
                {
                    // A weapon out to the spares, its tons free; and a spare of the heaviest weapon there is.
                    MCLogMech& mech = FirstForceMech(logistics);
                    const std::shared_ptr<MCLogInventoryItem> item = StoreWeapon(mech, true);
                    REQUIRE(item != nullptr);
                    weapon = item->MasterID;
                    const std::optional<MCMechBay::MCTaken> taken =
                        MCMechBay::TakeOut(mech, *item, static_cast<uint8_t>(item->Stats.front()->ItemNum));
                    REQUIRE(taken.has_value());
                    std::shared_ptr<MCLogInventoryItem> spare;
                    static_cast<void>(MCMechBay::ToSpares(*taken, spare));

                    for (int32_t id = 0; id < NumMasterComponents(); id++)
                    {
                        const auto masterID = static_cast<uint8_t>(id);

                        if (IsWeapon(ComponentForm(masterID)) &&
                            MCMechBay::FittedTons(masterID) > MCMechBay::FittedTons(heavy))
                        {
                            heavy = masterID;
                        }
                    }

                    SetSpares(heavy, 1);
                    ResourcePoints = PlentyOfPoints;
                });
    const auto force = MCCoopBayList::Force;
    const int32_t spares = bay.OnOrderCopy(
        [heavy, weapon](MCLogistics& logistics)
        {
            REQUIRE(MCMechBay::WhyNotFit(heavy, MCMechBay::FittedTons(heavy), std::cref(FirstForceMech(logistics))) ==
                    MCMechBay::MCFit::TooHeavy);
            return SparesOf(weapon);
        });
    REQUIRE(spares > 0);
    bay.CheckNothingDone([force, heavy] { return MCCoopOrders::FitPart(force, 0, heavy); }, MCCoopAnswer::Refused);
    bay.CheckAsScreen([force, weapon] { return MCCoopOrders::FitPart(force, 0, weapon); }, MCCoopAnswer::Done,
                      [weapon](MCLogistics& logistics)
                      {
                          MCInventoryList& inventory = *logistics.ComponentInventory;
                          MCLogInventoryItem& part = *inventory.GetItemInfo(inventory.GetIndexFromMasterID(weapon));

                          if (--part.Count == 0)
                          {
                              logistics.ReIndexInventory();
                          }

                          REQUIRE(MCMechBay::Fit(FirstForceMech(logistics), weapon));
                      });
    bay.OnOrderCopy(
        [weapon, spares](MCLogistics&)
        {
            CHECK_EQ(SparesOf(weapon), spares - 1);
            return 0;
        });

    // A component the spares have no row of.
    const uint8_t unheld = bay.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            for (int32_t id = 0; id < NumMasterComponents(); id++)
            {
                if (IsWeapon(ComponentForm(static_cast<uint8_t>(id))) &&
                    logistics.ComponentInventory->GetIndexFromMasterID(static_cast<uint8_t>(id)) < 0)
                {
                    return static_cast<uint8_t>(id);
                }
            }

            FAIL("every weapon has a row in the spares");
            return uint8_t{0};
        });
    bay.CheckNothingDone([force, unheld] { return MCCoopOrders::FitPart(force, 0, unheld); }, MCCoopAnswer::NotThere);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a fitted part taken out through an order
/// does what the screen's does: a whole one to the spares (their count up, the tons freed), a damaged one thrown away.
/// Not there: a copy the 'Mech's payload doesn't list (an item number it hasn't, the engine).
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: a part taken out through an order goes to the spares as the screen's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    BayTest bay(OneMechSeat,
                [](MCLogistics& logistics)
                {
                    // The last of its fitted copies damaged.
                    const std::vector<MCMechBay::MCFittedCopy> copies =
                        MCMechBay::FittedCopies(FirstForceMech(logistics));
                    REQUIRE(copies.size() >= 2);
                    copies.back().Copy->Hits = WeaponHits;
                });
    const auto copyAt = [](bool damaged)
    {
        return [damaged](MCLogistics& logistics)
        {
            const std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(FirstForceMech(logistics));
            const auto copy = std::ranges::find_if(copies, [damaged](const MCMechBay::MCFittedCopy& fitted)
                                                   { return (fitted.Copy->Hits != 0) == damaged; });
            REQUIRE(copy != copies.end());
            return std::pair{copy->Item->MasterID, static_cast<uint8_t>(copy->Copy->ItemNum)};
        };
    };

    const auto takenOut = [](uint8_t masterID, uint8_t itemNum) -> BayCalls
    {
        return [masterID, itemNum](MCLogistics& logistics)
        {
            MCLogMech& mech = FirstForceMech(logistics);
            const MCInventoryList& fitted = *mech.Inventory;
            const std::optional<MCMechBay::MCTaken> taken =
                MCMechBay::TakeOut(mech, *fitted.GetItemInfo(fitted.GetIndexFromMasterID(masterID)), itemNum);
            REQUIRE(taken.has_value());
            MCMechBay::OutOfDrop(mech);
            std::shared_ptr<MCLogInventoryItem> spare;

            if (MCMechBay::ToSpares(*taken, spare) == MCMechBay::MCSpareRow::Listed)
            {
                logistics.ReIndexInventory();
            }
        };
    };

    const auto force = MCCoopBayList::Force;
    const auto takeOut = [force](uint8_t masterID, uint8_t itemNum) -> BayGive
    { return [force, masterID, itemNum] { return MCCoopOrders::TakeOutPart(force, 0, masterID, itemNum); }; };

    // A whole one: to the spares.
    const auto [whole, wholeNum] = bay.OnOrderCopy(copyAt(false));
    const int32_t spares = bay.OnOrderCopy([whole](MCLogistics&) { return SparesOf(whole); });
    bay.CheckAsScreen(takeOut(whole, wholeNum), MCCoopAnswer::Done, takenOut(whole, wholeNum));
    bay.OnOrderCopy(
        [whole, spares](MCLogistics&)
        {
            CHECK_EQ(SparesOf(whole), spares + 1);
            return 0;
        });

    // A damaged one: thrown away.
    const auto [damaged, damagedNum] = bay.OnOrderCopy(copyAt(true));
    const int32_t damagedSpares = bay.OnOrderCopy([damaged](MCLogistics&) { return SparesOf(damaged); });
    bay.CheckAsScreen(takeOut(damaged, damagedNum), MCCoopAnswer::Done, takenOut(damaged, damagedNum));
    bay.OnOrderCopy(
        [damaged, damagedSpares](MCLogistics&)
        {
            CHECK_EQ(SparesOf(damaged), damagedSpares);
            return 0;
        });

    // Gone now, and the engine, which no payload list shows.
    bay.CheckNothingDone(takeOut(whole, wholeNum), MCCoopAnswer::NotThere);
    const uint8_t engine = bay.OnOrderCopy(
        [](MCLogistics& logistics)
        {
            for (const std::shared_ptr<MCLogInventoryItem>& item : FirstForceMech(logistics).Inventory->Items)
            {
                if (ComponentForm(item->MasterID) == MCComponentForm::Engine)
                {
                    return item->MasterID;
                }
            }

            FAIL("the 'Mech has no engine");
            return uint8_t{0};
        });
    bay.CheckNothingDone(takeOut(engine, 0), MCCoopAnswer::NotThere);
}

/// <summary>
/// Port-only: of two copies of a weapon with the same id (a copy's id is one of 256, given round again), the one picked is
/// taken out, and the hit one alone is stripped (red before: the first with the id went).
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech's hit copy of a weapon is the one taken out or stripped, its id another's too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogMech& mech = FirstForceMech(*GlobalLog());
    MCInventoryList& inventory = *mech.Inventory;

    MCTestGame::StripFitted(mech);

    const auto energy = std::ranges::find(MasterComponentList, MCComponentForm::WeaponEnergy, &MCMasterComponent::Form);
    REQUIRE(energy != MasterComponentList.end());
    const auto weapon = static_cast<uint8_t>(energy - MasterComponentList.begin());

    // Two copies, their ids a whole round apart, the second hit.
    const auto giveTwins = [&]
    {
        while (MCMechBay::FittedCopies(mech).size() < 2)
        {
            inventory.NextStatID = 0;
            inventory.AddItem(weapon, inventory.CreateStat(0, 0, 1, 1, 0xff), false);
        }

        const std::vector<MCMechBay::MCFittedCopy> twins = MCMechBay::FittedCopies(mech);
        REQUIRE_EQ(twins[0].Copy->StatID, twins[1].Copy->StatID);

        for (size_t copy = 0; copy < twins.size(); copy++)
        {
            twins[copy].Copy->ItemNum = static_cast<int32_t>(copy);
            twins[copy].Copy->Hits = copy == 0 ? 0 : WeaponHits;
        }

        return twins;
    };

    const auto checkWholeLeft = [&]
    {
        const std::vector<MCMechBay::MCFittedCopy> left = MCMechBay::FittedCopies(mech);
        REQUIRE_EQ(left.size(), size_t{1});
        CHECK_EQ(left.front().Copy->Hits, uint8_t{0});
    };

    const std::vector<MCMechBay::MCFittedCopy> twins = giveTwins();
    const std::optional<MCMechBay::MCTaken> taken =
        MCMechBay::TakeOut(mech, *twins[1].Item, static_cast<uint8_t>(twins[1].Copy->ItemNum));
    REQUIRE(taken.has_value());
    CHECK_EQ(taken->Hits, WeaponHits);
    checkWholeLeft();

    giveTwins();
    MCMechBay::StripUnrepaired(mech);
    checkWholeLeft();
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a MechWarrior moved from one force 'Mech into
/// another through an order, in one step, does what the screen's move does (out of the first, the second's MechWarrior
/// to the spares, aboard the second). Onto the same 'Mech, or from one carrying none, it's refused; 'Mechs not as named
/// (the guest's view behind) aren't there. Nothing changes then.
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: a MechWarrior moved through an order moves as the screen's, in one step")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    BayTest bay(TwoMechSeat, [](MCLogistics&) {});
    // (A 'Mech carrying none has PilotIndex -1, which GetWarriorInfo reads as the first, as 1998's did.)
    const auto callsignAboard = [](const MCLogistics& logistics, size_t mech)
    {
        const int32_t index = logistics.ForceMechList->Mechs[mech]->PilotIndex;
        std::shared_ptr<MCLogWarrior> pilot;
        logistics.AssignedWarriorList->GetWarriorInfo(index, pilot);
        return index >= 0 && pilot != nullptr ? pilot->Callsign : std::string();
    };

    const std::pair<std::string, std::string> before = bay.OnOrderCopy(
        [&callsignAboard](MCLogistics& logistics)
        {
            REQUIRE_EQ(logistics.ForceMechList->Mechs.size(), 2u);
            return std::pair{callsignAboard(logistics, 0), callsignAboard(logistics, 1)};
        });
    REQUIRE(!before.first.empty());
    REQUIRE(!before.second.empty());

    // The screen's: out of the first, the second's MechWarrior out to the spares, aboard the second.
    bay.CheckImageAsScreen([] { return MCCoopOrders::MovePilot(0, 1); }, MCCoopAnswer::Done,
                           [](MCLogistics& logistics)
                           {
                               MCLogMech& from = *logistics.ForceMechList->Mechs[0];
                               MCLogMech& to = *logistics.ForceMechList->Mechs[1];
                               const std::shared_ptr<MCLogWarrior> pilot = MCMechBay::PilotOut(from);
                               REQUIRE(pilot != nullptr);
                               logistics.NumberPilots();
                               REQUIRE(MCMechBay::PilotOut(to) != nullptr);
                               logistics.NumberPilots();
                               MCMechBay::Assign(*pilot);
                               MCMechBay::Board(*pilot, to, to.SlotIndex);
                               logistics.NumberPilots();
                           });
    bay.OnOrderCopy(
        [&](MCLogistics& logistics)
        {
            CHECK_EQ(callsignAboard(logistics, 0), std::string());
            CHECK_EQ(callsignAboard(logistics, 1), before.first);
            CHECK(std::ranges::contains(logistics.WarriorList->Warriors, before.second, &MCLogWarrior::Callsign));
            return 0;
        });

    // Onto the same 'Mech; from one carrying none; 'Mechs not as named.
    bay.CheckNothingDone([] { return MCCoopOrders::MovePilot(1, 1); }, MCCoopAnswer::Refused);
    bay.CheckNothingDone([] { return MCCoopOrders::MovePilot(0, 1); }, MCCoopAnswer::Refused);
    const MCCoopOrder renamed{.Number = 1,
                              .Op = MCCoopOp::MovePilot,
                              .Index = 1,
                              .Other = 0,
                              .Name = "Firestarter W",
                              .OtherName = "Firestarter W"};
    bay.CheckNothingDone(renamed, MCCoopAnswer::NotThere);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): 1998's REFIT ALL (the CLASSIC 'MECH BAY's)
/// through an order refits from the spares alone as the screen's does, and its question's OK through another takes off
/// what is still damaged as the screen's. A 'Mech not there isn't.
/// </summary>
TEST_CASE_ISOLATED("game: co-op 'Mech bay: 1998's REFIT ALL and its OK through orders refit and strip as the screen's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    const auto force = MCCoopBayList::Force;
    const auto damaged = [](MCLogistics& logistics) { return MCMechBay::ItemsDamaged(FirstForceMech(logistics)); };

    // From a spare: refitted, the spare used.
    uint8_t weapon = 0;
    BayTest spare(OneMechSeat,
                  [&weapon](MCLogistics& logistics) { weapon = DamageWeapon(FirstForceMech(logistics), true, 1); });
    spare.CheckAsScreen([force] { return MCCoopOrders::RefitSpares(force, 0); }, MCCoopAnswer::Done,
                        [](MCLogistics& logistics)
                        {
                            std::vector<std::shared_ptr<MCLogInventoryItem>> used;
                            static_cast<void>(MCMechBay::Refit(FirstForceMech(logistics), used));
                        });
    spare.OnOrderCopy(
        [&damaged, weapon](MCLogistics& logistics)
        {
            CHECK(!damaged(logistics));
            CHECK_EQ(SparesOf(weapon), 0);
            return 0;
        });

    // No spare: the question's OK takes the damaged weapon off.
    BayTest none(OneMechSeat,
                 [&weapon](MCLogistics& logistics) { weapon = DamageWeapon(FirstForceMech(logistics), true, 0); });
    const int32_t fitted = none.OnOrderCopy([&weapon](MCLogistics& logistics)
                                            { return FirstForceMech(logistics).Inventory->GetItemCount(weapon); });
    none.CheckAsScreen([force] { return MCCoopOrders::StripUnrepaired(force, 0); }, MCCoopAnswer::Done,
                       [](MCLogistics& logistics)
                       {
                           MCMechBay::StripUnrepaired(FirstForceMech(logistics));
                           logistics.ReIndexInventory();
                       });
    none.OnOrderCopy(
        [&damaged, weapon, fitted](MCLogistics& logistics)
        {
            CHECK(!damaged(logistics));
            CHECK_EQ(FirstForceMech(logistics).Inventory->GetItemCount(weapon), fitted - 1);
            return 0;
        });
    none.CheckNothingDone([force] { return MCCoopOrders::StripUnrepaired(force, 1); }, MCCoopAnswer::NotThere);
    none.CheckNothingDone([force] { return MCCoopOrders::RefitSpares(force, 1); }, MCCoopAnswer::NotThere);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a co-op mission too light to give each player
/// one unit (4-1's 15 tons) has its drop's limit raised just enough: the sum of each player's lightest unit that could
/// drop (START0's deal between two: a 25-ton Commando each); a heavier mission keeps its own. A 'Mech whose damage keeps
/// it out of a drop doesn't count (the first seat's next lightest is its 30-ton Firestarter), and a seat with no unit
/// adds nothing.
/// </summary>
TEST_CASE_ISOLATED("game: co-op drop: a mission too light for a unit each is raised just enough, a heavier one kept")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // 4-1's and X3-2's weights, and one heavier than two units.
    constexpr int32_t FourOneTons = 15;
    constexpr int32_t ThreeTwoTons = 70;
    constexpr int32_t HeavyTons = 200;
    constexpr float CommandoTons = 25.0f;
    constexpr float FirestarterTons = 30.0f;
    const StartedCampaign started;
    MCCoopCampaign two = DealtCampaign(2);
    const auto lightest = [](const MCCoopCompany& company)
    {
        return MCCoopLightestDrop(*company.ForceMechList, *company.MechList, *company.ForceVehicleList,
                                  *company.VehicleList);
    };

    const auto seats = [&]
    { return std::vector<std::optional<float>>{lightest(two.Seats[0].Company), lightest(two.Seats[1].Company)}; };
    const auto checkLightest = [&](float first, float second)
    {
        const std::vector<std::optional<float>> weights = seats();
        CHECK_EQ(weights[0].value_or(0.0f), first);
        CHECK_EQ(weights[1].value_or(0.0f), second);
    };

    checkLightest(CommandoTons, CommandoTons);
    CHECK_EQ(MCCoopDropWeight(FourOneTons, seats()), 50);
    CHECK_EQ(MCCoopDropWeight(ThreeTwoTons, seats()), ThreeTwoTons);
    CHECK_EQ(MCCoopDropWeight(HeavyTons, seats()), HeavyTons);

    // The first seat's Commando damaged out of a drop: its Firestarter counts.
    const std::vector<std::shared_ptr<MCLogMech>>& force = two.Seats[0].Company.ForceMechList->Mechs;
    const auto commando = std::ranges::find_if(force, [](const std::shared_ptr<MCLogMech>& mech)
                                               { return mech->CurTonnage == CommandoTons; });
    REQUIRE(commando != force.end());
    Damage(**commando);
    checkLightest(FirestarterTons, CommandoTons);
    CHECK_EQ(MCCoopDropWeight(FourOneTons, seats()), 55);
    CHECK_EQ(MCCoopDropWeight(ThreeTwoTons, seats()), ThreeTwoTons);

    // A seat with no unit adds nothing: the others' units still get theirs.
    const MCCoopCompany empty;
    CHECK(!lightest(empty).has_value());
    CHECK_EQ(MCCoopDropWeight(FourOneTons, (std::vector<std::optional<float>>{CommandoTons, std::nullopt})), 25);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a company is topped up only when it can't
/// field a 'Mech and a MechWarrior: none fit of its own, and its points short of both the least repair and the store's
/// cheapest; then up to the cheapest 'Mech and MechWarrior in the store. A vehicle doesn't count.
/// </summary>
TEST_CASE_ISOLATED("game: co-op seats: a company with nothing left to field is topped up, one that can pay isn't")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t DearMech = 20000;
    constexpr int32_t CheapMech = 14000;
    constexpr int32_t DearPilot = 5000;
    constexpr int32_t CheapPilot = 3200;
    constexpr int32_t Both = CheapMech + CheapPilot;
    const StartedCampaign started;
    const MCLogistics& logistics = *GlobalLog();
    // Bob's: a Commando W flown by HUNTER, no spare MechWarrior.
    MCCoopCampaign campaign = DealtCampaign(3);
    MCCoopCompany& company = campaign.Seats[1].Company;
    REQUIRE_EQ(company.ForceMechList->Mechs.size(), size_t{1});
    REQUIRE(company.WarriorList->Warriors.empty());

    for (const std::shared_ptr<MCPurMech>& mech : logistics.PurMechList->Mechs)
    {
        for (const std::unique_ptr<MCPurMechData>& variant : mech->Variants)
        {
            variant->Cost = DearMech;
            variant->NumAvailable = 1;
        }
    }

    for (const std::shared_ptr<MCPurPilotData>& pilot : logistics.PurPilotList->Pilots)
    {
        pilot->Cost = DearPilot;
        pilot->Status = MCPurPilotData::ForHire;
    }

    REQUIRE(logistics.PurMechList->Mechs.size() > 1);
    REQUIRE(logistics.PurPilotList->Pilots.size() > 1);
    logistics.PurMechList->Mechs.back()->Variants.back()->Cost = CheapMech;
    logistics.PurPilotList->Pilots.back()->Cost = CheapPilot;
    // Cheaper still, but sold out, and hired.
    logistics.PurMechList->Mechs.front()->Variants.front()->Cost = 1;
    logistics.PurMechList->Mechs.front()->Variants.front()->NumAvailable = 0;
    logistics.PurPilotList->Pilots.front()->Cost = 1;
    logistics.PurPilotList->Pilots.front()->Status = MCPurPilotData::Hired;

    const auto topUpAt = [&](int32_t points)
    {
        company.ResourcePoints = points;
        return MCCoopTopUp(company, logistics);
    };

    // Fit and flown: nothing, with no points at all.
    CHECK_EQ(topUpAt(0), 0);

    // Too damaged to drop: short of the least repair by a point, then not; its armour doesn't matter.
    MCLogMech& mech = *company.ForceMechList->Mechs.front();
    Damage(mech);
    const int32_t repair = EngineHitsTaken * logistics.EngineCost + logistics.InternalCost;
    CHECK_EQ(topUpAt(repair - 1), Both - (repair - 1));
    CHECK_EQ(topUpAt(repair), 0);

    // And its MechWarrior dead: the repair and the cheapest hire.
    const std::shared_ptr<MCLogWarrior> pilot = company.AssignedWarriorList->Warriors.front();
    company.AssignedWarriorList->Warriors.clear();
    CHECK_EQ(topUpAt(repair + CheapPilot - 1), Both - (repair + CheapPilot - 1));
    CHECK_EQ(topUpAt(repair + CheapPilot), 0);

    // No 'Mech, the MechWarrior alive: the cheapest 'Mech; a vehicle changes nothing.
    company.AssignedWarriorList->Warriors.push_back(pilot);
    company.ForceMechList->Mechs.clear();
    CHECK_EQ(topUpAt(CheapMech), 0);
    CHECK_EQ(topUpAt(0), Both);
    company.VehicleList->AddVehicle("PV20600", false, false, false);
    CHECK_EQ(topUpAt(0), Both);

    // Two players short at once: the one 'Mech and MechWarrior at those prices are the other's, perhaps.
    CHECK_EQ(MCCoopTopUp(company, logistics, 2), DearMech + DearPilot);

    // None to be had at any price: no points would help.
    for (const std::shared_ptr<MCPurMech>& sold : logistics.PurMechList->Mechs)
    {
        for (const std::unique_ptr<MCPurMechData>& variant : sold->Variants)
        {
            variant->NumAvailable = 0;
        }
    }

    CHECK_EQ(topUpAt(0), 0);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Nobody is left out"): with fewer MechWarriors for hire than seats
/// without one, as many of the campaign's next are for hire early: those its later stores put up, the soonest first, none
/// whom a seat has. Red before: a third player of Prometheus had nobody to hire for three missions.
/// </summary>
TEST_CASE_ISOLATED("game: co-op seats: with too few MechWarriors for hire, the campaign's next are for hire early")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCLogistics& logistics = *GlobalLog();
    MCCoopCampaign campaign = DealtCampaign(3);
    const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = logistics.PurPilotList->Pilots;
    // At 1998's second mission. Its store has SIREN and FIEND for hire, SIREN gone; ROOSTER comes with the third's, ISIS
    // and GUNMAN with the fourth's.
    logistics.CurrentMission = 1;
    logistics.SetUpOldPurchasing("purchase01");

    for (const std::shared_ptr<MCPurPilotData>& pilot : pilots)
    {
        if (pilot->Status == MCPurPilotData::ForHire && pilot->Callsign != "FIEND")
        {
            pilot->Status = MCPurPilotData::Hired;
        }
    }

    REQUIRE_EQ(logistics.PurPilotList->GetVisiblePilotCount(), 1);
    const auto early = [&campaign, &logistics]
    {
        std::vector<std::string> names;

        for (const std::shared_ptr<MCPurPilotData>& pilot : MCCoopHireEarly(campaign, logistics))
        {
            CHECK_EQ(pilot->Status, MCPurPilotData::ForHire);
            names.push_back(pilot->Callsign);
        }

        return names;
    };

    const auto leaveWithout = [&campaign](size_t seat)
    {
        campaign.Seats[seat].Company.WarriorList->Warriors.clear();
        campaign.Seats[seat].Company.AssignedWarriorList->Warriors.clear();
    };

    using Names = std::vector<std::string>;
    // Each with one of their own, then one without and one for hire: the store is as the campaign has it.
    CHECK(early() == Names{});
    leaveWithout(1);
    CHECK(early() == Names{});
    CHECK_EQ(logistics.PurPilotList->GetVisiblePilotCount(), 1);

    // Two without: one more, whom no seat has already.
    leaveWithout(2);
    MCLogWarriorList& own = campaign.Seats[0].Company.WarriorList->Warriors.empty()
                                ? *campaign.Seats[0].Company.AssignedWarriorList
                                : *campaign.Seats[0].Company.WarriorList;
    REQUIRE(!own.Warriors.empty());
    const std::string callsign = std::exchange(own.Warriors.front()->Callsign, "ROOSTER");
    CHECK(early() == Names{"ISIS"});
    std::ranges::find(pilots, "ISIS", &MCPurPilotData::Callsign)->get()->Status = MCPurPilotData::OffShop;
    own.Warriors.front()->Callsign = callsign;
    // Listed by another file of theirs than the store names (Bengal Lancers' are; red before: passed over).
    std::ranges::find(pilots, "ROOSTER", &MCPurPilotData::Callsign)->get()->FileName = "another";
    CHECK(early() == Names{"ROOSTER"});
    CHECK(early() == Names{});

    // All three without, and both of those hired by now: the next three.
    leaveWithout(0);

    for (const std::string_view hired : {"FIEND", "ROOSTER"})
    {
        std::ranges::find(pilots, hired, &MCPurPilotData::Callsign)->get()->Status = MCPurPilotData::Hired;
    }

    CHECK_EQ(early().size(), size_t{3});
    CHECK_EQ(logistics.PurPilotList->GetVisiblePilotCount(), 3);

    for (const std::shared_ptr<MCPurPilotData>& pilot : pilots)
    {
        pilot->Status = MCPurPilotData::OffShop;
    }

    // At the last mission nobody more, though 1998's campaign lists missions past it, and one of them has a store.
    constexpr uint32_t MatchStoresMission = 31;
    const uint32_t last = std::exchange(Mission()->LastScenario, MatchStoresMission);
    REQUIRE(last < MatchStoresMission);
    REQUIRE(MatchStoresMission < Mission()->Scenarios.size());
    logistics.CurrentMission = static_cast<int32_t>(last);
    // (Were it played: that store's MechWarriors have no status, which is for hire. Red before: passed over.)
    CHECK_EQ(early().size(), size_t{3});
    Mission()->LastScenario = last;

    for (const std::shared_ptr<MCPurPilotData>& pilot : pilots)
    {
        pilot->Status = MCPurPilotData::OffShop;
    }

    CHECK(early() == Names{});
}

/// <summary>
/// Port fix: of more than 256 spare 'Mechs or vehicles (a fan campaign's start may give them) the one sold is the one
/// picked. Red before: its row cut to 8 bits, the 257th's sale took the first away.
/// </summary>
TEST_CASE_ISOLATED("game: the 257th spare 'Mech and vehicle sold are the ones that go, not the first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    static constexpr size_t Spares = 257;
    const StartedCampaign started;
    const MCLogistics& logistics = *GlobalLog();
    logistics.MechList->Clear();
    logistics.VehicleList->Clear();

    for (size_t unit = 0; unit < Spares; unit++)
    {
        logistics.MechList->AddMech("PM100100", false, true, false);
        logistics.VehicleList->AddVehicle("PV20600", false, false, false);
    }

    const auto checkLastSold = [](const auto& units)
    {
        REQUIRE_EQ(units.size(), Spares);
        const auto first = units.front();
        const auto last = units.back();
        CHECK(MCStore::Sell(*last) == MCStore::MCRefusal::None);
        CHECK_EQ(units.size(), Spares - 1);
        CHECK(std::ranges::contains(units, first));
        CHECK(!std::ranges::contains(units, last));
    };

    checkLastSold(logistics.MechList->Mechs);
    checkLastSold(logistics.VehicleList->Vehicles);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a copy kept off the game's thread is the one
/// kept on it, byte for byte, by the same rules: a newer one only, unless it's the host's; this game's own line backed up
/// once; and a file changed behind this game's back backed up, whatever it holds. Whatever reads the copies waits for it.
/// </summary>
TEST_CASE_ISOLATED("game: co-op save: a copy kept off the game's thread is kept as on it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    const std::string& id = campaign.Id;
    const auto saveAt = [&campaign](uint32_t serial)
    {
        campaign.Serial = serial;
        std::expected<std::vector<uint8_t>, std::string> save = campaign.Image();
        REQUIRE(save.has_value());
        return *save;
    };

    const auto keep = [&id](const std::vector<uint8_t>& save, MCCoopKeepAs as)
    {
        const uint64_t write = MCCoopCampaign::KeepLater(id, save, std::move(as));
        MCCoopCampaign::FinishKeeping();
        const std::optional<MCCoopKept> kept = MCCoopCampaign::KeptLater(write);
        REQUIRE(kept.has_value());
        return *kept;
    };

    const auto backups = [&id]
    {
        return MCFileSystem::FindFiles(GamePath(SavePath, std::format("{}-*", id), MCCoopCampaign::BackupExtension))
            .size();
    };

    const std::vector<uint8_t> first = saveAt(1);
    const std::vector<uint8_t> second = saveAt(2);
    const std::vector<uint8_t> third = saveAt(3);

    // The newest asked is what's read, however many wait.
    static_cast<void>(MCCoopCampaign::KeepLater(id, first, {}));
    static_cast<void>(MCCoopCampaign::KeepLater(id, second, {}));
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(id), std::expected<std::vector<uint8_t>, std::string>(second)),
             std::optional<size_t>());
    CHECK(keep(first, {}) == MCCoopKept::NotNewer);
    CHECK(keep(second, {}) == MCCoopKept::NotNewer);
    CHECK_EQ(backups(), size_t{0});

    // The host's, whatever its serial: this game's own line backed up, once.
    const auto line = std::make_shared<MCCoopLine>();
    line->Own = true;
    CHECK(keep(first, {.Hosts = true, .Line = line}) == MCCoopKept::Kept);
    CHECK(!line->Own);
    CHECK(line->Kept == first);
    CHECK_EQ(backups(), size_t{1});
    CHECK(keep(third, {.Hosts = true, .Line = line}) == MCCoopKept::Kept);
    CHECK_EQ(backups(), size_t{1});
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(id), std::expected<std::vector<uint8_t>, std::string>(third)),
             std::optional<size_t>());

    // Another program's write between two of this game's: backed up before the next takes its place.
    {
        std::ofstream file(MCFileSystem::ResolveWrite(GamePath(SavePath, id, MCCoopCampaign::CopyExtension)),
                           std::ios::binary | std::ios::trunc);
        file << "not a save";
    }

    CHECK(keep(second, {.Hosts = true, .Line = line}) == MCCoopKept::Kept);
    CHECK_EQ(backups(), size_t{2});

    // One kept on the game's thread while another waits: that one's written first, never after it. An older one asked
    // for next takes nothing's place.
    static_cast<void>(MCCoopCampaign::KeepLater(id, second, {.Hosts = true}));
    CHECK(MCCoopCampaign::KeepCopy(third) == MCCoopKept::Kept);
    static_cast<void>(MCCoopCampaign::KeepLater(id, first, {}));
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(id), std::expected<std::vector<uint8_t>, std::string>(third)),
             std::optional<size_t>());
    CHECK(keep(second, {.Hosts = true, .Line = line}) == MCCoopKept::Kept);

    // Another campaign's save isn't kept as this one's.
    const std::expected<std::vector<uint8_t>, std::string> others = DealtCampaign(2).Image();
    REQUIRE(others.has_value());
    CHECK(keep(*others, {.Hosts = true}) == MCCoopKept::Refused);
    CHECK_EQ(FirstDifference(MCCoopCampaign::ReadCopy(id), std::expected<std::vector<uint8_t>, std::string>(second)),
             std::optional<size_t>());
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): bytes packed as what changed since others
/// unpack to themselves, on those others alone, and never to another size or from a frame cut short or damaged.
/// </summary>
TEST_CASE("zstd: what changed in some bytes makes them again of the ones before, and of no others")
{
    constexpr size_t Bytes = 50'000;
    constexpr size_t ChangedAt = 31'000;
    // (Bytes that don't pack by themselves: the change alone is small.)
    std::mt19937 random(7);
    std::vector<uint8_t> before(Bytes);
    std::ranges::generate(before, [&random] { return static_cast<uint8_t>(random()); });
    std::vector<uint8_t> after = before;
    after[ChangedAt]++;
    after.insert(after.begin() + ChangedAt / 2, {1, 2, 3});
    const std::expected<std::vector<uint8_t>, std::string> packed = MCZstd::PackChange(after, before);
    REQUIRE(packed.has_value());
    CHECK(packed->size() * 100 < after.size());
    const std::expected<std::vector<uint8_t>, std::string> same = MCZstd::UnpackChange(*packed, after.size(), before);
    REQUIRE(same.has_value());
    CHECK(*same == after);

    // Another base, another size, a frame cut short, one with a byte changed.
    CHECK(!MCZstd::UnpackChange(*packed, after.size(), after).has_value());
    CHECK(!MCZstd::UnpackChange(*packed, after.size() - 1, before).has_value());
    CHECK(!MCZstd::UnpackChange(*packed, after.size() + 1, before).has_value());
    CHECK(!MCZstd::UnpackChange(std::span(*packed).first(packed->size() - 1), after.size(), before).has_value());
    CHECK(!MCZstd::UnpackChange({}, after.size(), before).has_value());

    for (size_t at = 0; at < packed->size(); at++)
    {
        std::vector<uint8_t> damaged = *packed;
        damaged[at] ^= 0x10;
        const std::expected<std::vector<uint8_t>, std::string> made =
            MCZstd::UnpackChange(damaged, after.size(), before);
        CHECK((!made.has_value() || *made == after));
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a seat's states told as changes, from the
/// campaign's save on: a guest makes the host's bytes of each, in one message's room. One it missed, one that's damaged
/// and one of a seat it was told nothing of aren't taken, and leave what it holds; the seat told whole, it goes on.
/// </summary>
TEST_CASE_ISOLATED("game: co-op states: a seat told as what changed is the host's, or it's not taken")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr size_t Seat = 1;
    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    const std::expected<std::vector<uint8_t>, std::string> save = campaign.Image();
    REQUIRE(save.has_value());
    const std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(*save);
    REQUIRE(images.has_value());

    // The save made of its images again is the same.
    CHECK(campaign.SaveOf(*images) == save);
    MCCoopStates host;
    MCCoopStates guest;
    host.Begin(images->Seats);
    guest.Begin(images->Seats);
    // The seat with its points changed, and what its save leaves out: a step the host tells.
    struct MCStep
    {
        MCCoopSeatChange Change;
        std::vector<uint8_t> State;
    };

    const auto step = [&host, &campaign](int32_t points)
    {
        MCCoopCompany& company = campaign.Seats[Seat].Company;
        company.ResourcePoints = points;
        const MCCoopUnsaved unsaved{.Vehicles = {{.Number = 70'005, .Price = points}}};
        const std::expected<std::vector<uint8_t>, std::string> image = company.Image();
        REQUIRE(image.has_value());
        std::optional<MCCoopSeatChange> change = host.Tell(Seat, unsaved, *MCCoopImageParts(*image));
        REQUIRE(change.has_value());
        // Its bytes on the wire and back: one message.
        change->Lightest = 25.0f;
        const std::vector<uint8_t> bytes = MCCoopChangeImage(*change);
        CHECK(MCReadCoopChange(bytes) == change);
        CHECK_EQ(MCCoopImageMessages(MCMPMessageType::CoopSeatChange, {.CampaignId = campaign.Id}, bytes).size(),
                 size_t{1});
        CHECK(!MCReadCoopChange(std::span(bytes).first(sizeof(MCMPCoopSeatChange))).has_value());
        CHECK(!MCReadCoopChange(std::span(bytes).first(sizeof(MCMPCoopSeatChange) - 1)).has_value());
        return MCStep{.Change = std::move(*change), .State = MCCoopStateImage(unsaved, *image)};
    };

    const auto takes = [&guest](const MCStep& told)
    {
        const std::expected<std::vector<uint8_t>, std::string> state = guest.Take(Seat, told.Change);
        return state.has_value() && *state == told.State;
    };

    CHECK(takes(step(1000)));
    CHECK(takes(step(900)));

    // One missed: the next isn't taken, however often; the one missed still is.
    const MCStep missed = step(800);
    const MCStep next = step(700);
    CHECK(!guest.Take(Seat, next.Change).has_value());
    CHECK(!guest.Take(Seat, next.Change).has_value());
    MCStep damaged = missed;
    damaged.Change.Packed.back() ^= 1;
    CHECK(!guest.Take(Seat, damaged.Change).has_value());
    damaged = missed;
    damaged.Change.Made++;
    CHECK(!guest.Take(Seat, damaged.Change).has_value());
    CHECK(takes(missed));
    CHECK(takes(next));

    // Told whole: the next is of that.
    const MCStep dropped = step(600);
    guest.Hold(Seat, dropped.State);
    CHECK(takes(step(500)));
    CHECK(!guest.Take(images->Seats.size(), next.Change).has_value());

    // A state that isn't one leaves nothing to change.
    guest.Hold(Seat, std::vector<uint8_t>{1});
    CHECK(!guest.Take(Seat, step(400).Change).has_value());

    // A save of a few kilobytes that unpacks past what a state is laid out in: not one to change.
    constexpr size_t Parts = 3;
    const std::vector<std::vector<uint8_t>> zeros(Parts, std::vector<uint8_t>(MCCoopMostLaidOut / (Parts - 1)));
    const std::expected<std::vector<uint8_t>, std::string> vast = MCCoopImageOf(zeros);
    REQUIRE(vast.has_value());
    CHECK(vast->size() * 100 < size_t{MCCoopMostLaidOut});
    CHECK(!MCCoopImageParts(*vast).has_value());
    CHECK(MCCoopImageParts(*MCCoopImageOf(std::span(zeros).first(Parts - 1))).has_value());

    // A size no state has, a lightest drop that's no number.
    MCCoopSeatChange bad = next.Change;
    bad.Size = MCCoopMostLaidOut + 1;
    CHECK(!MCReadCoopChange(MCCoopChangeImage(bad)).has_value());
    bad = next.Change;
    bad.Lightest = std::numeric_limits<float>::quiet_NaN();
    CHECK(!MCReadCoopChange(MCCoopChangeImage(bad)).has_value());
    bad.Lightest.reset();
    CHECK(MCReadCoopChange(MCCoopChangeImage(bad)) == bad);
}

/// <summary>
/// Port-only (Redux HD): an image given another's shop is the bytes that seat's save would have with that shop, and has
/// its own seat still.
/// </summary>
TEST_CASE_ISOLATED("game: co-op states: an image given a newer shop is its own seat's with that shop")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const StartedCampaign started;
    MCCoopCampaign campaign = DealtCampaign(2);
    const auto image = [&campaign](size_t seat)
    {
        std::expected<std::vector<uint8_t>, std::string> made = campaign.Seats[seat].Company.Image();
        REQUIRE(made.has_value());
        return *made;
    };

    const std::vector<uint8_t> before = image(0);
    GlobalLog()->PurchaseComponents->Items.front()->Count += 7;
    const std::vector<uint8_t> after = image(0);
    const std::expected<std::vector<uint8_t>, std::string> shop = MCCoopShopOf(image(1));
    REQUIRE(shop.has_value());
    CHECK(MCCoopShopOf(before) != shop);
    CHECK(MCCoopShopOf(after) == shop);
    CHECK((MCCoopWithShop(before, *shop) == std::expected<std::vector<uint8_t>, std::string>(after)));
    CHECK(!MCCoopWithShop(std::span(before).first(before.size() / 2), *shop).has_value());
}
