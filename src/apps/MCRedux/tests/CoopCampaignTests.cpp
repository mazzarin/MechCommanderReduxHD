#include "stdafx.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "lib/MCRandomId.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCLogistics.h"

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's seats, each player's
// own company, the host seating players by key, and a new campaign's start dealt among the seats.

namespace
{
    /// <summary>The keys, names and session ids of the players the seating tests seat.</summary>
    constexpr std::string_view AnnKey = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1";
    constexpr std::string_view BobKey = "b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2";
    constexpr std::string_view CyKey = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3";
    constexpr std::string_view DeeKey = "d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4";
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
/// with their name; a key whose seat another player sits in now (a copied user folder) is a newcomer's.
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

    // A second game with Cy's key while Cy sits: Bob's seat, away, as a newcomer.
    CHECK_EQ(campaign.Seat(CyKey, Dee, DeePlayer), std::optional<size_t>(1));
    CHECK_EQ(campaign.Seats[1].Name, std::string(Dee));

    // An empty key is never a seat's.
    CHECK(campaign.Leave(DeePlayer));
    campaign.Seats[1].Key.clear();
    CHECK_EQ(campaign.Seat({}, Ann, AnnPlayer), std::optional<size_t>(1));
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
/// in one running turn: between two seats and among three, each mech with its pilot, the points split; a third seat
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
                   .Points = 2500});
    CheckHoldings(HoldingsOf(two.Seats[1].Company), {.Force = "Commando W/HUNTER",
                                                     .Pilots = "HAWK",
                                                     .Components = "Laser x1, SR Missile Pack x1, Light Autocannon x1",
                                                     .Points = 2500});
    REQUIRE_EQ(two.Openings.size(), size_t{1});

    MCCoopCampaign three = DealtCampaign(3);
    CHECK(three.Openings.empty());
    CheckHoldings(HoldingsOf(three.Seats[0].Company), {.Force = "Commando A/BEAST",
                                                       .Pilots = "HAWK",
                                                       .Components = "SR Missile Pack x1, Light Autocannon x1",
                                                       .Points = 1667});
    CheckHoldings(HoldingsOf(three.Seats[1].Company),
                  {.Force = "Commando W/HUNTER",
                   .Components = "Heavy Flamer x1, SR Missile Pack x1, Sensor - Basic x1",
                   .Points = 1667});
    CheckHoldings(HoldingsOf(three.Seats[2].Company),
                  {.Force = "Firestarter W/LYNX", .Components = "Laser x1, LRM Rack x1", .Points = 1666});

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
                   .Points = 5000});
    CheckHoldings(HoldingsOf(campaign.Seats[1].Company),
                  {.Force = "Raven J/BARON, Bushwacker W/THUNDER",
                   .Vehicles = "Centipede",
                   .Pilots = "SIREN",
                   .Components =
                       "Heavy Flamer x1, Laser x2, Large PS Laser x1, ST SR Missile Pack x2, SR Missile Pack x3, "
                       "LRM Rack x2, Autocannon x1, Light Autocannon x1, Sensor - Basic x1",
                   .Points = 5000});

    for (const MCCoopSeat& seat : campaign.Seats)
    {
        MCTest::Scope scope(seat.Name);
        CheckConsistent(seat.Company);
    }
}
