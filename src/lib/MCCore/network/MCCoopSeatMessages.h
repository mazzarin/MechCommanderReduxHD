#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): co-op's messages between missions, built and
// read here apart from the game, so the tests take them apart: a guest's ask for its seat (CoopSeat), the host's seat
// table (CoopSeats), a campaign's save and one seat's company (its save and what that leaves out: MCCoopStateImage) sent
// in pieces (CoopSave, CoopSeatState, CoopSeatChange) and put back together (MCCoopAssembly), a guest's logistics operation
// (CoopOrder), and the host's results of a mission (CoopResults). A read refuses what isn't as built: cut
// short or padded, an id or key that isn't one, a name too long or holding what a save can't, a piece outside its
// image, an operation, kind or place unknown, a setting below zero, a difficulty or planet unknown.

#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopUnsaved.h"
#include "network/MCMultiPlayerMessages.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>Port-only (Redux HD): the most bytes of a player's name, or an order's thing's, co-op's messages carry.</summary>
inline constexpr size_t MCCoopMostName = 63;

/// <summary>Port-only (Redux HD): the most seats a co-op campaign has (MCCoopCampaign::MostSeats).</summary>
inline constexpr size_t MCCoopMostSeats = 3;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "The room and the door"): the difficulties a co-op host's table
/// carries, Preferences' (GameDifficulty: 0 Easy, 1 Regular, 2 Hard).
/// </summary>
inline constexpr uint8_t MCCoopDifficulties = 3;

/// <summary>Port-only (Redux HD): the planets a co-op campaign is on (MCCoopCampaign::Planet: 1998's campaign, the expansion's).</summary>
inline constexpr uint8_t MCCoopPlanets = 2;

/// <summary>
/// Port-only (Redux HD): the longest image co-op's messages carry: a co-op save of three seats is some 45 KB, a seat's
/// some 15 KB; a piece naming a longer one is refused before anything is kept for it.
/// </summary>
inline constexpr uint32_t MCCoopMostImage = 4u << 20;

/// <summary>
/// Port-only (Redux HD): whether a co-op save holds <paramref name="name"/> as it is (a FIT text: no quote, no control
/// character, at most <see cref="MCCoopMostName"/> bytes).
/// </summary>
bool MCCoopNameHolds(std::string_view name);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a signature by a co-op seat's key
/// (Ed25519's 64 bytes).
/// </summary>
using MCCoopSignature = MCMPCoopSignature;

/// <summary>
/// Port-only (Redux HD): whether <paramref name="key"/> is a co-op seat's key as the game spells one: an Ed25519 public
/// key's 32 bytes as 64 lowercase hex digits (MCCoopSeatKey).
/// </summary>
bool MCCoopIsKey(std::string_view key);

/// <summary>Port-only (Redux HD): a co-op guest's ask for its seat (MCMPMessageType::CoopSeat).</summary>
struct MCCoopSeatAsk
{
    /// <summary>
    /// The guest's key in the room's campaign (MCCoopSeatKey: a public key), and its signature of the campaign, the
    /// room's nonce and the host's key (MCCoopSignedAsk), which the host checks before it seats the guest by the key.
    /// </summary>
    std::string Key;
    MCCoopSignature Signature{};
    std::string Name;

    bool operator==(const MCCoopSeatAsk&) const = default;
};

/// <summary>Port-only (Redux HD): the CoopSeat message for <paramref name="ask"/> (its name cut to MCCoopMostName bytes).</summary>
std::vector<uint8_t> MCCoopSeatMessage(const MCCoopSeatAsk& ask);

/// <summary>Port-only (Redux HD): what a CoopSeat message asks; none when malformed.</summary>
std::optional<MCCoopSeatAsk> MCReadCoopSeat(std::span<const uint8_t> message);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a seat's company as the room shows it: its 'Mechs (in
/// the force and spare), MechWarriors (assigned and spare) and resource points.
/// </summary>
struct MCCoopStock
{
    uint16_t Mechs = 0;
    uint16_t Pilots = 0;
    int32_t Points = 0;

    bool operator==(const MCCoopStock&) const = default;
};

/// <summary>
/// Port-only (Redux HD): a seat as a co-op host's table tells it: its name and company, not its key (which seats only
/// the game that signs with it: MCCoopAskSigned).
/// </summary>
struct MCCoopSeatRow
{
    std::string Name;
    /// <summary>The session's player sitting there, while <see cref="Present"/>.</summary>
    uint32_t Player = 0;
    bool Present = false;
    /// <summary>Port-only (the workspace's SPEC-coop.md, "Joining"): its company.</summary>
    MCCoopStock Stock;

    bool operator==(const MCCoopSeatRow&) const = default;
};

/// <summary>Port-only (Redux HD): a co-op host's seat table (MCMPMessageType::CoopSeats): its campaign and the seats.</summary>
struct MCCoopSeatTable
{
    std::string CampaignId;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the room's nonce (an MCRandomId, each room's own),
    /// the host's key in the campaign, and its signature of the two (MCCoopTableSigned): a guest's ask signs them.
    /// </summary>
    std::string Nonce;
    std::string HostKey;
    MCCoopSignature HostSignature{};
    uint32_t Serial = 0;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): the player whose copy the room plays (0: a new campaign's)
    /// and when that copy's file was written (SDL's time; 0 unknown).
    /// </summary>
    uint32_t CopyPlayer = 0;
    int64_t CopySaved = 0;
    /// <summary>The campaign's planet (MCCoopCampaign::Planet) and mission (its Mission), which the room plays.</summary>
    uint8_t Planet = 0;
    uint16_t Mission = 0;
    /// <summary>
    /// The host's difficulty (MCCoopDifficulties' one), which every game plays the campaign's mission at (the
    /// workspace's SPEC-coop.md, "The room and the door").
    /// </summary>
    uint8_t Difficulty = 0;
    /// <summary>The company of the seat the campaign would open next; none at its most seats.</summary>
    std::optional<MCCoopStock> Opening;
    std::vector<MCCoopSeatRow> Rows;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): a fan campaign's package as the host has it, which a guest lays
    /// over its data to take the campaign; none: 1998's, whose tables are as earlier builds send and read them.
    /// </summary>
    std::optional<MCCoopPackage> Package;

    bool operator==(const MCCoopSeatTable&) const = default;
};

/// <summary>Port-only (Redux HD): the CoopSeats message for <paramref name="table"/> (at most MCCoopMostSeats rows).</summary>
std::vector<uint8_t> MCCoopSeatsMessage(const MCCoopSeatTable& table);

/// <summary>Port-only (Redux HD): the table a CoopSeats message tells; none when malformed.</summary>
std::optional<MCCoopSeatTable> MCReadCoopSeats(std::span<const uint8_t> message);

/// <summary>
/// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "After the mission"): a fielded MechWarrior's
/// gains in a co-op mission, as its host awarded them (MCCoopSession::AwardExperience): its unit's place in the mission's
/// fielded units (MCCoopSession::Fielded), its skills (MCMechWarrior::SkillRank, whole) and its rank before and after.
/// </summary>
struct MCCoopGains
{
    uint16_t Fielded = 0;
    std::array<uint8_t, MCMPCoopSkills> Before{};
    std::array<uint8_t, MCMPCoopSkills> After{};
    uint8_t OldRank = 0;
    uint8_t Rank = 0;

    bool operator==(const MCCoopGains&) const = default;
};

/// <summary>
/// Port-only (the 0.8.6 trial's review; the workspace's SPEC-coop.md, "After the mission"): a co-op host's results of its
/// mission (MCMPMessageType::CoopResults): each seat's share of the resource points earned (MCCoopCampaign::SplitEarnings
/// among the players there at its end), and every fielded MechWarrior's gains.
/// </summary>
struct MCCoopResults
{
    std::vector<int32_t> Shares;
    std::vector<MCCoopGains> Pilots;

    bool operator==(const MCCoopResults&) const = default;
};

/// <summary>Port-only (the 0.8.6 trial's review): the most MechWarriors' gains a CoopResults message carries.</summary>
inline constexpr size_t MCCoopMostGains = 255;

/// <summary>
/// Port-only (the 0.8.6 trial's review): the CoopResults message for <paramref name="results"/> (at most MCCoopMostSeats
/// shares and MCCoopMostGains MechWarriors).
/// </summary>
std::vector<uint8_t> MCCoopResultsMessage(const MCCoopResults& results);

/// <summary>
/// Port-only (the 0.8.6 trial's review): the results a CoopResults message tells; none when malformed (more seats than a
/// campaign has, a rank past Elite).
/// </summary>
std::optional<MCCoopResults> MCReadCoopResults(std::span<const uint8_t> message);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a thing a co-op mission gave a seat beside
/// its own units' results (MCMPMessageType::CoopSpoils).
/// </summary>
struct MCCoopSpoil
{
    uint8_t Seat = 0;
    /// <summary>A 'Mech's part id in the mission; 0: components.</summary>
    int32_t Unit = 0;
    /// <summary>A component's master id, and how many.</summary>
    uint8_t MasterId = 0;
    uint16_t Count = 1;

    bool operator==(const MCCoopSpoil&) const = default;
};

/// <summary>Port-only (Redux HD): the most things a CoopSpoils message carries.</summary>
inline constexpr size_t MCCoopMostSpoils = 255;

/// <summary>
/// Port-only (Redux HD): the CoopSpoils message for <paramref name="spoils"/> (the first MCCoopMostSpoils of them).
/// </summary>
std::vector<uint8_t> MCCoopSpoilsMessage(std::span<const MCCoopSpoil> spoils);

/// <summary>
/// Port-only (Redux HD): the things a CoopSpoils message tells; none when malformed (a seat past the most a campaign
/// has, none of a component).
/// </summary>
std::optional<std::vector<MCCoopSpoil>> MCReadCoopSpoils(std::span<const uint8_t> message);

/// <summary>
/// Port-only (Redux HD): how the host answered a guest's order, in the seat state it sends after it
/// (MCMPCoopImageMessage::Answer). Sent as its number: never reused or renumbered (MCCoopOp).
/// </summary>
enum class MCCoopAnswer : uint8_t
{
    /// <summary>The seat state answers no order (a change of the host's own, or a seat sent again).</summary>
    None = 0,
    /// <summary>Done, as single player's logistics does it.</summary>
    Done = 1,
    /// <summary>No such thing, or not the one the order names (the guest's view was behind): nothing done.</summary>
    NotThere = 2,
    /// <summary>Single player's rules refuse it (the points don't pay, sold out, the force full...): nothing done.</summary>
    Refused = 3,
};

/// <summary>Port-only (Redux HD): what a co-op image's pieces say of it besides its bytes.</summary>
struct MCCoopImageHead
{
    /// <summary>The campaign's id and the serial of its save (a seat state's: the save it changes).</summary>
    std::string CampaignId;
    uint32_t Serial = 0;
    /// <summary>A seat state's: the host's count of seat states sent, this one's.</summary>
    uint32_t Revision = 0;
    /// <summary>A seat state's: the guest's order it answers (0: none), and how.</summary>
    uint16_t Order = 0;
    /// <summary>A seat state's seat; a save's, the seat of the player it's sent (0 with none, and Next 0).</summary>
    uint8_t Seat = 0;
    MCCoopAnswer Answer = MCCoopAnswer::None;
    /// <summary>
    /// The number that seat gives next (MCLogistics::NextSeatNumber), past those a refused purchase used up, which the
    /// image (the last save's) may not count yet.
    /// </summary>
    uint32_t Next = 0;

    bool operator==(const MCCoopImageHead&) const = default;
};

/// <summary>Port-only (Redux HD): a piece of a co-op image, as a CoopSave, CoopSeatState or CoopSeatChange message carries it.</summary>
struct MCCoopImagePiece
{
    MCCoopImageHead Head;
    /// <summary>Where the piece goes in the image, and the image's length.</summary>
    uint32_t Offset = 0;
    uint32_t Total = 0;
    std::vector<uint8_t> Bytes;

    bool operator==(const MCCoopImagePiece&) const = default;
};

/// <summary>
/// Port-only (Redux HD): <paramref name="image"/> (one byte at least, at most MCCoopMostImage) as messages of
/// <paramref name="type"/> (CoopSave, CoopSeatState, CoopSeatChange), each under MCMultiPlayer::MaxWireMessage, in order.
/// </summary>
std::vector<std::vector<uint8_t>> MCCoopImageMessages(MCMPMessageType type, const MCCoopImageHead& head,
                                                      std::span<const uint8_t> image);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a seat's state, as a CoopSeatState's image
/// carries it: its save's bytes (MCCoopCompany::Image) and what they leave out.
/// </summary>
struct MCCoopSeatState
{
    MCCoopUnsaved Unsaved;
    std::vector<uint8_t> Image;
};

/// <summary>Port-only (Redux HD): the image of a CoopSeatState: <paramref name="unsaved"/>, then the save <paramref name="image"/>.</summary>
std::vector<uint8_t> MCCoopStateImage(const MCCoopUnsaved& unsaved, std::span<const uint8_t> image);

/// <summary>Port-only (Redux HD): the state a CoopSeatState's image holds, put back together; none when cut short or with no save.</summary>
std::optional<MCCoopSeatState> MCReadCoopState(std::span<const uint8_t> bytes);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): what changed in a seat's state, as a
/// CoopSeatChange's image carries it (MCMPCoopSeatChange).
/// </summary>
struct MCCoopSeatChange
{
    /// <summary>The digests of the state it changes and of the one it makes, each laid out (MCCoopLaidOut).</summary>
    uint64_t Base = 0;
    uint64_t Made = 0;
    /// <summary>The bytes the state it makes is laid out in.</summary>
    uint32_t Size = 0;
    /// <summary>The tons of the seat's lightest unit that could drop (MCCoopLightestDrop); none with none.</summary>
    std::optional<float> Lightest;
    /// <summary>The change (MCZstd::PackChange).</summary>
    std::vector<uint8_t> Packed;

    bool operator==(const MCCoopSeatChange&) const = default;
};

/// <summary>Port-only (Redux HD): the most bytes a seat's state is laid out in for a change: a save's packets unpacked.</summary>
inline constexpr uint32_t MCCoopMostLaidOut = 4 * MCCoopMostImage;

/// <summary>Port-only (Redux HD): the image of a CoopSeatChange, <paramref name="change"/>.</summary>
std::vector<uint8_t> MCCoopChangeImage(const MCCoopSeatChange& change);

/// <summary>
/// Port-only (Redux HD): the change a CoopSeatChange's image holds; none when cut short, with no change in it, or of more
/// bytes than MCCoopMostLaidOut (or none).
/// </summary>
std::optional<MCCoopSeatChange> MCReadCoopChange(std::span<const uint8_t> bytes);

/// <summary>Port-only (Redux HD): the piece a CoopSave, CoopSeatState or CoopSeatChange message carries; none when malformed.</summary>
std::optional<MCCoopImagePiece> MCReadCoopImage(std::span<const uint8_t> message);

/// <summary>
/// Port-only (Redux HD): one sender's image of one kind put back together from its pieces, which come in order
/// (guaranteed messages): the first starts it, each next must follow on where the last ended, of the same image.
/// </summary>
class MCCoopAssembly
{
public:
    /// <summary>What a piece did.</summary>
    enum class MCTaken : uint8_t
    {
        /// <summary>Kept: more to come.</summary>
        More,
        /// <summary>The image's last: it's whole (<see cref="Take"/>'s out).</summary>
        Whole,
        /// <summary>Not the next of the image being put together (a piece lost, or another image's): it's dropped.</summary>
        OutOfOrder,
    };

    /// <summary>Takes <paramref name="piece"/>; once it makes the image whole, the image and its head go to <paramref name="whole"/>.</summary>
    MCTaken Take(MCCoopImagePiece piece, std::vector<uint8_t>& whole, MCCoopImageHead& head);

private:
    /// <summary>The image being put together, its head and length; none open.</summary>
    std::optional<MCCoopImageHead> _Head;
    uint32_t _Total = 0;
    std::vector<uint8_t> _Bytes;
};

/// <summary>
/// Port-only (Redux HD): a co-op guest's logistics operation, as single player's screens make them. Sent as its number,
/// which another build reads: a number is never reused or renumbered. A new operation takes the next number, last in the
/// list, with MCCoopOps past it; one no longer used keeps its number (MCCoopSeatMessages.cpp checks them).
/// </summary>
enum class MCCoopOp : uint8_t
{
    /// <summary>Buys Count of the store's mech Index, its variant Other.</summary>
    BuyMechs = 0,
    /// <summary>Buys Count of the store's vehicle Index.</summary>
    BuyVehicles = 1,
    /// <summary>Buys Count of the store's part of master component Index.</summary>
    BuyParts = 2,
    /// <summary>Hires the store's pilot Index.</summary>
    HirePilot = 3,
    /// <summary>Sells the spare mech Index.</summary>
    SellMech = 4,
    /// <summary>Sells the spare vehicle Index.</summary>
    SellVehicle = 5,
    /// <summary>Sells Count of the spare part of master component Index.</summary>
    SellParts = 6,
    /// <summary>Dismisses the spare pilot Index.</summary>
    FirePilot = 7,
    /// <summary>Puts the spare unit Index (a mech or vehicle, its Kind) in the force.</summary>
    JoinForce = 8,
    /// <summary>Takes the force's unit Index (its Kind) out of the force.</summary>
    LeaveForce = 9,
    /// <summary>Puts the spare pilot Index aboard the force's mech Other (its pilot, if any, out first).</summary>
    BoardPilot = 10,
    /// <summary>Takes the force's mech Index's pilot out.</summary>
    PilotOut = 11,
    /// <summary>REPAIR ALL on the mech Index of Place: its engine, then structure, then armor, as far as the points go.</summary>
    RepairMech = 12,
    /// <summary>REPAIR FORCE: REPAIR ALL on each damaged force mech in turn, until the points run short.</summary>
    RepairForce = 13,
    /// <summary>Moves repair knob Other (MCMechBay::MCKnob) of the mech Index of Place to the track's place Value.</summary>
    MoveKnob = 14,
    /// <summary>REFIT ALL on the mech Index of Place; Value 1: the player's OK to the refit's question, else 0.</summary>
    RefitMech = 15,
    /// <summary>REFIT FORCE; Value 1: the player's OK to the refit's question, else 0.</summary>
    RefitForce = 16,
    /// <summary>Fits a spare part of master component Other into the mech Index of Place.</summary>
    FitPart = 17,
    /// <summary>Takes copy Value (its item number) of the part of master component Other out of the mech Index of Place.</summary>
    TakeOutPart = 18,
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Between missions"): the pilot of the force's mech Index moved aboard the
    /// force's mech Other (its pilot, if any, out first), in one step: the 'MECH BAY's drag of a FORCE card's photo onto
    /// another (MCLogisticsTabs::MovePilot), whose spare place between the two only the host knows.
    /// </summary>
    MovePilot = 19,
    /// <summary>1998's REFIT ALL on the mech Index of Place: its damaged parts swapped for spares alone (MCMechBay::Refit).</summary>
    RefitSpares = 20,
    /// <summary>1998's refit question's OK on the mech Index of Place: its damaged parts with no spare taken off.</summary>
    StripUnrepaired = 21,
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): no operation, a guest's word that it has taken the
    /// host's save whose serial is Name (in digits): the host starts the planning, and a mission, only once each guest
    /// has. Not answered; its Number counts for nothing. Its Value says what became of the guest's copy of the campaign
    /// (MCCoopCopyKept): 0, the save is its copy now, or is held back on purpose before the planning (the guest's own
    /// line of the campaign stays its copy); 1, taken but not kept, its disk not having taken it. The host waits for
    /// either alike. (A game from before the 1 says 0 whatever its disk did.)
    /// </summary>
    SaveTaken = 22,
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Planning orders"): no operation, a guest's word that it couldn't make seat
    /// Index's state of the change it was sent (CoopSeatChange): the host sends that seat whole. Not answered; its Number
    /// counts for nothing. Only to a host that sends changes.
    /// </summary>
    StateWanted = 23,
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Trades and ComStar"): ComStar (logistics/MCComStar.h) lends the seat Name's
    /// resource points (in digits). This and the three after it only where every game has MCMatchFeature::CoopTrades.
    /// </summary>
    Borrow = 24,
    /// <summary>Pays ComStar back Name's resource points (in digits).</summary>
    PayBack = 25,
    /// <summary>Leases ComStar's 'Mech, which takes the seat's next number (First).</summary>
    Lease = 26,
    /// <summary>
    /// Ends the lease begun with the 'Mech numbered Unit by giving back the one numbered OtherUnit, or, 0, the seat having
    /// none, by owing its price. Refused when it's another by then.
    /// </summary>
    ReturnLease = 27,
};

/// <summary>Port-only (Redux HD): how many operations there are (one past the last's value).</summary>
inline constexpr uint8_t MCCoopOps = static_cast<uint8_t>(MCCoopOp::ReturnLease) + 1;

/// <summary>Port-only (Redux HD): whether <paramref name="op"/> is one with ComStar.</summary>
constexpr bool MCIsComStarOp(MCCoopOp op)
{
    return op >= MCCoopOp::Borrow && op <= MCCoopOp::ReturnLease;
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): what became of a guest's copy of the campaign
/// when it took the host's save (MCCoopOp::SaveTaken's Value). Sent as its number (MCCoopOp).
/// </summary>
enum class MCCoopCopyKept : int16_t
{
    /// <summary>The save is its copy, or is held back on purpose: the guest's own line stays its copy until the planning.</summary>
    KeptOrHeldBack = 0,
    /// <summary>Taken but not kept: its disk didn't take it. The next save is tried as any.</summary>
    NotKept = 1,
};

/// <summary>Port-only (Redux HD): the kind of unit an order names. Sent as its number (MCCoopOp).</summary>
enum class MCCoopUnitKind : uint8_t
{
    Mech = 0,
    Vehicle = 1,
};

/// <summary>Port-only (Redux HD): the list the mech a 'Mech bay order names is in. Sent as its number (MCCoopOp).</summary>
enum class MCCoopBayList : uint8_t
{
    Force = 0,
    Spare = 1,
};

/// <summary>Port-only (Redux HD): a co-op guest's logistics operation (MCMPMessageType::CoopOrder).</summary>
struct MCCoopOrder
{
    /// <summary>The guest's count of its orders, this one's (from 1): the seat state answering it names it.</summary>
    uint16_t Number = 0;
    MCCoopOp Op = MCCoopOp::BuyMechs;
    MCCoopUnitKind Kind = MCCoopUnitKind::Mech;
    /// <summary>
    /// What a purchase or a part's order names in its list (the store's row, a master component), and another thing (a
    /// variant, a knob). A seat's own thing is named by <see cref="Unit"/>: its row here is where the guest saw it.
    /// </summary>
    int16_t Index = 0;
    int16_t Other = 0;
    int16_t Count = 1;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Planning orders"): the seat it's made on (its sender's then: refused
    /// once the sender sits in another), the number there of the 'Mech, vehicle or MechWarrior it works on (Index's) and
    /// of the 'Mech boarded (Other's) or given back (ReturnLease's), and the first number a purchase's things take, the
    /// seat's next; each 0 for none. MCCoopOrders::Numbered fills them in.
    /// </summary>
    uint8_t Seat = 0;
    uint32_t Unit = 0;
    uint32_t OtherUnit = 0;
    uint32_t First = 0;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Planning orders"): the number of the MechWarrior moved or taken out
    /// (MovePilot's, PilotOut's), aboard the 'Mech as the guest sees it: the order is for them alone, whoever an order
    /// refused before it left there. 0 for none; MCCoopOrders::Numbered fills it in.
    /// </summary>
    uint32_t Pilot = 0;
    /// <summary>The name of the thing as the guest sees it (a unit's or variant's file, a pilot's callsign), checked.</summary>
    std::string Name;
    /// <summary>
    /// The name of the other thing (Other) as the guest sees it, checked: a MechWarrior's 'Mech's file (BoardPilot,
    /// MovePilot). A refit's: what its question said (MCMechBay::RefitQuote), the OK good for that alone.
    /// </summary>
    std::string OtherName;
    /// <summary>A 'Mech bay order's: the list its mech (Index) is in.</summary>
    MCCoopBayList Place = MCCoopBayList::Force;
    /// <summary>
    /// A 'Mech bay order's setting: a knob's place, a fitted copy's item number, the refit question's answer.
    /// </summary>
    int16_t Value = 0;

    bool operator==(const MCCoopOrder&) const = default;
};

/// <summary>Port-only (Redux HD): the CoopOrder message for <paramref name="order"/>.</summary>
std::vector<uint8_t> MCCoopOrderMessage(const MCCoopOrder& order);

/// <summary>Port-only (Redux HD): the order a CoopOrder message makes; none when malformed.</summary>
std::optional<MCCoopOrder> MCReadCoopOrder(std::span<const uint8_t> message);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Trades and ComStar"): the kinds of thing a co-op trade moves. Sent as
/// its number (MCCoopOp).
/// </summary>
enum class MCCoopThing : uint8_t
{
    Mech = 0,
    Vehicle = 1,
    MechWarrior = 2,
    Part = 3,
};

/// <summary>Port-only (Redux HD): one line of a co-op trade: a unit or a MechWarrior of a seat's, or copies of a part.</summary>
struct MCCoopTraded
{
    MCCoopThing Kind = MCCoopThing::Mech;
    /// <summary>Its number in the seat that has it (MCLogPart::SeatNumber, MCLogWarrior::SeatNumber); a part's master component.</summary>
    uint32_t Thing = 0;
    /// <summary>How many: one, but for parts.</summary>
    uint16_t Count = 1;

    bool operator==(const MCCoopTraded&) const = default;
};

/// <summary>Port-only (Redux HD): what one side of a co-op trade hands over.</summary>
struct MCCoopTradeSide
{
    std::vector<MCCoopTraded> Things;
    int32_t Points = 0;

    bool Empty() const { return Things.empty() && Points == 0; }
    bool operator==(const MCCoopTradeSide&) const = default;
};

/// <summary>Port-only (Redux HD): a co-op trade: what seat <see cref="From"/>'s player gives <see cref="To"/>'s, and asks for it.</summary>
struct MCCoopTrade
{
    /// <summary>Its maker's count of its trades, this one's (from 1): what's said of it names it.</summary>
    uint32_t Number = 0;
    uint8_t From = 0;
    uint8_t To = 0;
    MCCoopTradeSide Gives;
    MCCoopTradeSide Asks;

    bool operator==(const MCCoopTrade&) const = default;
};

/// <summary>
/// Port-only (Redux HD): what is said of a co-op trade: a player's word to the host first, then the host's to everyone. Sent
/// as its number (MCCoopOp).
/// </summary>
enum class MCCoopTradeAct : uint8_t
{
    /// <summary>Its maker makes it: done at once when it asks for nothing, else out as an offer.</summary>
    Make = 0,
    /// <summary>The player it's to accepts the offer, or declines it; its maker takes it back.</summary>
    Accept = 1,
    Decline = 2,
    TakeBack = 3,
    /// <summary>The host's: the offer is out, in place of any other of its maker's.</summary>
    Out = 4,
    /// <summary>The trade is done: both seats' states went before it.</summary>
    Done = 5,
    /// <summary>The offer was declined, or taken back.</summary>
    Declined = 6,
    TakenBack = 7,
    /// <summary>The offer is off: something in it changed hands or place, or a player left.</summary>
    Off = 8,
    /// <summary>The trade was never made: one of the seats hasn't what it names, or no room for it.</summary>
    Refused = 9,
};

/// <summary>Port-only (Redux HD): whether <paramref name="act"/> is a player's word to the host, else the host's to everyone.</summary>
constexpr bool MCCoopTradeAsked(MCCoopTradeAct act)
{
    return act <= MCCoopTradeAct::TakeBack;
}

/// <summary>Port-only (Redux HD): the most things a co-op trade names, both its sides' together: a message holds them.</summary>
inline constexpr size_t MCCoopMostTraded = 60;

/// <summary>
/// Port-only (Redux HD): the message saying <paramref name="act"/> of <paramref name="trade"/> (at most MCCoopMostTraded
/// things): a guest's (CoopTradeAsk) or the host's (CoopTradeTold), as the act is one's or the other's.
/// </summary>
std::vector<uint8_t> MCCoopTradeMessage(MCCoopTradeAct act, const MCCoopTrade& trade);

/// <summary>Port-only (Redux HD): what a CoopTradeAsk or CoopTradeTold message says; none when malformed.</summary>
std::optional<std::pair<MCCoopTradeAct, MCCoopTrade>> MCReadCoopTrade(std::span<const uint8_t> message);
