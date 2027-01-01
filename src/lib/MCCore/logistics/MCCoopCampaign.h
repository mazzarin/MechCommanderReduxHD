#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's seats. Each seat holds
// one player's own campaign holdings (a company: pilots, mechs, vehicles, spare components and resource points); the
// host's game seats the players by the key each game keeps (never by order or typed name), and a new campaign deals its
// start file's units, pilots and spares in turn among the seats. Single player's logistics works on a seat as on its own
// campaign: the seat is put into GlobalLog() while it does (MCCoopSeatInUse).

#include "lib/MCOptionalRef.h"
#include "main/MCLogistics.h"

#include <SDL3/SDL_time.h>

#include <atomic>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a drop as a co-op seat holds it, per lance
/// and place the unit of its force there (MCLogistics::DeploySlots).
/// </summary>
using MCCoopDrop = decltype(MCLogistics::DeploySlots);

/// <summary>Port-only (Redux HD): empties every place of drop <paramref name="drop"/> (no unit: -1).</summary>
void MCCoopEmptyDrop(MCCoopDrop& drop);

/// <summary>
/// Port-only (Redux HD): the name file <paramref name="name"/> has in this game's temp folder in the save folder
/// (temp\<i>process</i>\, where the game keeps SaveTempPath), as MCLogistics::LoadCampaign opens a save by its name in
/// SavePath.
/// </summary>
std::string MCCoopTempName(std::string_view name);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): the tons of the lightest unit a player with
/// 'Mechs <paramref name="mechs"/> and <paramref name="storedMechs"/> and vehicles <paramref name="vehicles"/> and
/// <paramref name="storedVehicles"/> (a force's and its store's) could drop: a vehicle, or a 'Mech whose damage doesn't
/// keep it out (MCDeploy::DamageRefusal); none when there's none.
/// </summary>
std::optional<float> MCCoopLightestDrop(const MCLogMechList& mechs, const MCLogMechList& storedMechs,
                                        const MCLogVehicleList& vehicles, const MCLogVehicleList& storedVehicles);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): the drop's limit of a co-op mission whose
/// weight is <paramref name="missionTons"/>, for players whose lightest units that could drop weigh
/// <paramref name="lightest"/> (MCCoopLightestDrop; none for one with none): the mission's own, or where it can't give
/// each one unit (4-1's 15 tons, X3-2's 70), just enough to: their sum, in whole tons.
/// </summary>
int32_t MCCoopDropWeight(int32_t missionTons, std::span<const std::optional<float>> lightest);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a company's save's parts as they're written,
/// none packed, in order: its campaign file, each thing's profile, and last the campaign's shop, which every seat's holds
/// alike.
/// </summary>
using MCCoopParts = std::vector<std::vector<uint8_t>>;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): one co-op player's own campaign holdings,
/// the parts of <see cref="MCLogistics"/> single player keeps of its one player (its lists, drop and resource points).
/// The campaign's shop, mission and planet stay the logistics'.
/// </summary>
struct MCCoopCompany
{
    /// <summary>An empty company, its lists made as MCLogistics's constructor makes them and its drop empty.</summary>
    MCCoopCompany();
    ~MCCoopCompany();
    MCCoopCompany(MCCoopCompany&&) noexcept;
    MCCoopCompany& operator=(MCCoopCompany&&) noexcept;
    MCCoopCompany(const MCCoopCompany&) = delete;
    MCCoopCompany& operator=(const MCCoopCompany&) = delete;

    /// <summary>
    /// Trades the company's holdings with <paramref name="logistics"/>'s (and the global ResourcePoints): done twice,
    /// both are as they were.
    /// </summary>
    void SwapWith(MCLogistics& logistics);

    /// <summary>
    /// Start file <paramref name="startFile"/> (a new campaign's, in the save folder: "start0") read into a new company
    /// by single player's load (MCLogistics::LoadCampaign), the company put in while it reads. The campaign's own parts
    /// (its master, mission, shop and planet) are read into GlobalLog() as single player's start reads them. None when
    /// the load refuses the file.
    /// </summary>
    static std::optional<MCCoopCompany> ReadStart(std::string_view startFile);

    /// <summary>
    /// Deals <paramref name="start"/> among <paramref name="seats"/> new companies (one at least) in one running turn,
    /// from the first seat: each force mech with its pilot, then the spare mechs, the spare vehicles, the force
    /// vehicles, the spare pilots (an assigned one flying no mech among them, unassigned), then each spare component's
    /// copies one at a time; each the start's resource points whole. Everything moves through the lists' own functions, each kind in the start's order, and each share is numbered as a load
    /// numbers its lists (MCLogistics::ReadCampaignBlocks), put in GlobalLog() while it is, its things given numbers of
    /// its own from 1 (MCLogistics::GiveSeatNumbers). The start is left empty.
    /// </summary>
    static std::vector<MCCoopCompany> Deal(MCCoopCompany& start, size_t seats);

    /// <summary>Reads a campaign's start, the same each time it's called (<see cref="ReadStart"/>); none when it's refused.</summary>
    using MCStartReader = std::function<std::optional<MCCoopCompany>()>;

    /// <summary>
    /// The start <paramref name="read"/> gives, dealt among <paramref name="seats"/> players (<see cref="Deal"/>). A
    /// start of fewer 'Mechs and vehicles than players (Prometheus' and Repulse's two vehicles) has its vehicles dealt
    /// round again, from the first, until everyone has something to field. Its 'Mechs aren't: each has its own
    /// MechWarrior, and there is one of each. None when the start is refused.
    /// </summary>
    static std::optional<std::vector<MCCoopCompany>> DealFor(size_t seats, const MCStartReader& read);

    /// <summary>
    /// The company's image: single player's save of it (MCMissionLogisticsBridge::PackSaveGame, packed as a save file
    /// is), made in memory with the company put in GlobalLog(): its holdings, and the campaign's parts as GlobalLog()
    /// holds them (its mission, planet and shop). The same holdings and campaign give the same bytes: what a save writes
    /// that is neither is written as none, the clocks of time played (TotalScenarioTime, TotalLogisticsTime: 0) and the
    /// drop (no vehicle Deployed: the drop isn't saved, and the load takes a force vehicle out of it). Each thing's
    /// profile holds its number in the seat, and the campaign file the seat's next (MCLogistics::GiveSeatNumbers, which
    /// numbers here what isn't yet): entries single player's saves have none of, and its load passes over.
    /// </summary>
    /// <returns>The bytes, or why they weren't made (logged).</returns>
    std::expected<std::vector<uint8_t>, std::string> Image();

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the parts <see cref="Image"/> packs, which is
    /// most of its work: what a planning's change is found in, and told from.
    /// </summary>
    /// <returns>The parts, or why they weren't made (logged).</returns>
    std::expected<MCCoopParts, std::string> Parts();

    /// <summary>
    /// A company read from its image (<see cref="Image"/>) by single player's load of a save (MCLogistics::LoadCampaign,
    /// as LOAD GAME loads one) into a new company put in GlobalLog(), from its bytes: nothing is written to the disk, so
    /// an order a full disk refuses is undone all the same. The campaign's parts (its mission, planet, master file and
    /// shop) are read into GlobalLog() as the load reads them: every seat's image holds the same, so seats read one after
    /// another leave the campaign's. An image that isn't a save (damaged, cut short) is refused before the load begins;
    /// one the load refuses leaves GlobalLog() with no campaign, as a refused save does. Its things are numbered
    /// (MCLogistics::GiveSeatNumbers; an image from before the numbers in its lists' order), its next at least
    /// <paramref name="next"/>: what the seat has given since the image, used up by a purchase refused or not saved.
    /// </summary>
    /// <remarks>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): with <paramref name="results"/> (a co-op
    /// seat's results file in the save folder: MCMissionLogisticsBridge::CoopSeatResultsWriter) the image comes back
    /// from its mission with them, as single player's company after a won mission: the pilots healing, the results
    /// applied (MCLogistics::ReadCampaignMission), at the next mission with its shop.
    /// </remarks>
    /// <returns>The company, or why it wasn't read (logged).</returns>
    static std::expected<MCCoopCompany, std::string> FromImage(std::span<const uint8_t> image,
                                                               std::string_view results = {}, uint32_t next = 0);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Between missions"): how many images <see cref="FromImage"/> has read,
    /// each making the shop's lists in GlobalLog() again and a company's new: a planning screen's picks are found again
    /// by what they were once it changes (MCPlanningActions::Replaced).
    /// </summary>
    static uint64_t ImagesRead();

    /// <summary>The pilots not in the force.</summary>
    std::unique_ptr<MCLogWarriorList> WarriorList;
    /// <summary>The pilots in the force, each flying the force mech whose MCLogMech::PilotIndex is its place here.</summary>
    std::unique_ptr<MCLogWarriorList> AssignedWarriorList;
    /// <summary>The mechs not in the force.</summary>
    std::unique_ptr<MCLogMechList> MechList;
    /// <summary>The vehicles not in the force.</summary>
    std::unique_ptr<MCLogVehicleList> VehicleList;
    /// <summary>The mechs in the force.</summary>
    std::unique_ptr<MCLogMechList> ForceMechList;
    /// <summary>The vehicles in the force.</summary>
    std::unique_ptr<MCLogVehicleList> ForceVehicleList;
    /// <summary>The spare components.</summary>
    std::unique_ptr<MCInventoryList> ComponentInventory;
    /// <summary>The drop: per lance and slot, the force unit placed there (none: -1).</summary>
    MCCoopDrop DeploySlots{};
    /// <summary>The resource points (single player's are the global ResourcePoints).</summary>
    int32_t ResourcePoints = 0;
    /// <summary>
    /// The number it gives next (the workspace's SPEC-coop.md, "Planning orders"; MCLogistics::NextSeatNumber), on past a
    /// purchase refused or not saved; 0 for a company not yet numbered.
    /// </summary>
    uint32_t NextSeatNumber = 0;
    /// <summary>Its account with ComStar (the workspace's SPEC-coop.md, "Trades and ComStar"; MCLogistics::ComStar).</summary>
    MCComStarAccount ComStar;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the parts company image
/// <paramref name="image"/> (MCCoopCompany::Image) packs (MCCoopCompany::Parts). Or why it doesn't read.
/// </summary>
std::expected<MCCoopParts, std::string> MCCoopImageParts(std::span<const uint8_t> image);

/// <summary>Port-only (Redux HD): the image <paramref name="parts"/> (<see cref="MCCoopImageParts"/>) pack into: the same parts, the same bytes.</summary>
std::expected<std::vector<uint8_t>, std::string> MCCoopImageOf(std::span<const std::vector<uint8_t>> parts);

/// <summary>Port-only (Redux HD): how many images this thread has packed (<see cref="MCCoopImageOf"/>), for the tests.</summary>
uint64_t MCCoopImagesPacked();

/// <summary>
/// Port-only (Redux HD): why company image <paramref name="image"/>, from another game, isn't one this game would read
/// (<see cref="MCCoopCompany::FromImage"/>'s checks before it's loaded); none when it is.
/// </summary>
std::optional<std::string> MCCoopImageRefusal(std::span<const uint8_t> image);

/// <summary>The copies of <paramref name="mech"/>, just read from a co-op company's image, in the image's order.</summary>
void MCCoopCopiesInFileOrder(const MCLogMech& mech);

/// <summary>Port-only (Redux HD): the shop company image <paramref name="image"/> holds, its last part; or why it doesn't read.</summary>
std::expected<std::vector<uint8_t>, std::string> MCCoopShopOf(std::span<const uint8_t> image);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): company image <paramref name="image"/> with
/// <paramref name="shop"/> (<see cref="MCCoopShopOf"/>'s of another seat's, newer) as its shop: as that company would be
/// packed now, itself unchanged since. Or why it wasn't made.
/// </summary>
std::expected<std::vector<uint8_t>, std::string> MCCoopWithShop(std::span<const uint8_t> image,
                                                                std::span<const uint8_t> shop);

/// <summary>
/// Port-only (Redux HD): <paramref name="shop"/> (<see cref="MCCoopShopOf"/>'s) as <paramref name="company"/>'s image
/// holds it: the MechWarriors that company has marked as it has them (<see cref="OwnPilotStatus"/>). An opening's are
/// copies of the seats': alive there while a seat's is dead or sold.
/// </summary>
std::vector<uint8_t> MCCoopShopFor(const MCCoopCompany& company, std::span<const uint8_t> shop);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): while it lives, a co-op seat's company is
/// GlobalLog()'s (or the logistics given), so every logistics function (the store, the mech bay, the drop, the save)
/// works on that seat unchanged; the logistics' own holdings are back once it goes. Scopes nest: an inner one gives back
/// the outer one's seat.
/// </summary>
class MCCoopSeatInUse
{
public:
    /// <summary>Puts <paramref name="company"/> into <paramref name="logistics"/> (GlobalLog() when none is given).</summary>
    explicit MCCoopSeatInUse(MCCoopCompany& company, MCOptionalRef<MCLogistics> logistics = std::nullopt);
    ~MCCoopSeatInUse();
    MCCoopSeatInUse(const MCCoopSeatInUse&) = delete;
    MCCoopSeatInUse& operator=(const MCCoopSeatInUse&) = delete;

private:
    /// <summary>The company put in.</summary>
    MCCoopCompany& _Company;
    /// <summary>GlobalLog() when it was taken from there, kept until the company is taken back out.</summary>
    std::shared_ptr<MCLogistics> _Held;
    /// <summary>The logistics the company is in (none when there was none to put it in).</summary>
    MCOptionalRef<MCLogistics> _Logistics;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the resource points given to
/// <paramref name="company"/> when it can't field a 'Mech and a MechWarrior in the next mission: none fit that it owns,
/// and its points pay for neither the least repair that makes one so nor the cheapest from the store of
/// <paramref name="logistics"/>. They bring its points up to the store's cheapest 'Mech and MechWarrior. Vehicles
/// don't count. 0 when it can, or when no points would help. With <paramref name="buyers"/> companies short at once the
/// prices are the last one's, the others having bought the cheaper: the store is everyone's.
/// </summary>
int32_t MCCoopTopUp(const MCCoopCompany& company, const MCLogistics& logistics, size_t buyers = 1);

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): one player's place in a co-op campaign.</summary>
struct MCCoopSeat
{
    /// <summary>
    /// The public key of the player the seat is kept for (each game's own in the campaign: MCCoopSeatKey in
    /// logistics/MCCoopSession.h). Every player of the campaign holds it in the saves; it seats only the game that signs
    /// with its private half (MCCoopAskSigned).
    /// </summary>
    std::string Key;
    /// <summary>The player's name, as last seated.</summary>
    std::string Name;
    /// <summary>The seat's holdings.</summary>
    MCCoopCompany Company;
    /// <summary>Whether its player is in the session now.</summary>
    bool Present = false;
    /// <summary>The session's id of the player sitting there, while <see cref="Present"/> (not saved).</summary>
    uint32_t Player = 0;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): what a co-op save says of its campaign
/// (<see cref="MCCoopCampaign::Facts"/>): which it is, how far it has got and who plays it.
/// </summary>
struct MCCoopCopy
{
    /// <summary>The campaign's id (<see cref="MCCoopCampaign::Id"/>).</summary>
    std::string Id;
    /// <summary>Its save's serial (<see cref="MCCoopCampaign::Serial"/>): the higher, the newer.</summary>
    uint32_t Serial = 0;
    /// <summary>Its planet (<see cref="MCCoopCampaign::Planet"/>).</summary>
    int32_t Planet = 0;
    /// <summary>Its current mission (<see cref="MCCoopCampaign::Mission"/>).</summary>
    int32_t Mission = 0;
    /// <summary>Whether it's finished: its last mission won (<see cref="MCCoopCampaign::Won"/>).</summary>
    bool Won = false;
    /// <summary>Port-only (Redux HD; SPEC-campaigns.md, "ALL"): its tech base is ALL (<see cref="MCCoopCampaign::AllTech"/>).</summary>
    bool AllTech = false;
    /// <summary>Its seats' players' names, in seat order.</summary>
    std::vector<std::string> Names;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): when its kept copy's file was last written, as SDL tells time
    /// (<see cref="MCCoopCampaign::Copies"/>'s; 0 when it can't be told, and for a save not kept).
    /// </summary>
    SDL_Time Saved = 0;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a fan campaign's package, and its current mission's
    /// scenario ("mis0203"), which a later version of the package may have at another place; none and empty for 1998's
    /// campaigns, whose saves say neither.
    /// </summary>
    std::optional<std::string> Package;
    std::string Scenario;
};

/// <summary>Port-only (Redux HD): what became of a co-op save offered to be kept (<see cref="MCCoopCampaign::KeepCopy"/>).</summary>
enum class MCCoopKept : uint8_t
{
    /// <summary>Written: newer than the copy kept of its campaign, the first, or the host's (KeepHostsCopy).</summary>
    Kept,
    /// <summary>Not newer than the copy kept (its serial the same or lower): that one stays.</summary>
    NotNewer,
    /// <summary>Not a co-op save this game reads (damaged, cut short, another kind of file, a newer game's).</summary>
    Refused,
    /// <summary>The disk didn't take it: the copy kept, if any, stays.</summary>
    NotWritten,
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a guest's copy against its room's host's
/// saves, shared with the thread that writes them (<see cref="MCCoopCampaign::KeepLater"/>).
/// </summary>
struct MCCoopLine
{
    /// <summary>The copy kept is this game's own line of the campaign, not yet backed up: false once a host's is kept.</summary>
    std::atomic<bool> Own = false;
    /// <summary>The last save of a host's kept. The writer's alone till <see cref="MCCoopCampaign::FinishKeeping"/>.</summary>
    std::vector<uint8_t> Kept;
    /// <summary>That host's key; as <see cref="Kept"/>, the writer's.</summary>
    std::string From;
};

/// <summary>Port-only (Redux HD): how <see cref="MCCoopCampaign::KeepLater"/> keeps a save.</summary>
struct MCCoopKeepAs
{
    /// <summary>The host's: whatever the serial of the copy kept (KeepHostsCopy); else only one newer (KeepCopy).</summary>
    bool Hosts = false;
    /// <summary>With one: a copy kept that differs is backed up first, while it's this game's own line.</summary>
    std::shared_ptr<MCCoopLine> Line;
    /// <summary>The key of the host whose save it is; none: this game's.</summary>
    std::string From;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's companies packed for its
/// save (<see cref="MCCoopCampaign::Pack"/>), each with its digest: the seats' first, then the openings'.
/// </summary>
struct MCCoopPacked
{
    std::vector<std::vector<uint8_t>> Images;
    std::vector<std::string> Digests;
};

/// <summary>Port-only (Redux HD): the companies' images a co-op save holds (<see cref="MCCoopCampaign::Images"/>).</summary>
struct MCCoopImages
{
    std::vector<std::vector<uint8_t>> Seats;
    std::vector<std::vector<uint8_t>> Openings;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): what a planning's orders changed since a
/// campaign's images (<see cref="MCCoopImages"/>) were packed.
/// </summary>
struct MCCoopNewer
{
    /// <summary>The seats changed, by their places, as their saves' parts.</summary>
    std::map<size_t, MCCoopParts> Seats;
    /// <summary>The shop, the newest of them all; empty: each image holds it already.</summary>
    std::vector<uint8_t> Shop;
    /// <summary>With it, each opening's (<see cref="MCCoopShopFor"/>).</summary>
    std::vector<std::vector<uint8_t>> OpeningShops;

    /// <summary>
    /// <paramref name="images"/> as they'd be packed now. False when one doesn't take it: it stays as it is (logged). Any
    /// thread's: it reads nothing of the game's.
    /// </summary>
    bool PutIn(MCCoopImages& images) const;
};

/// <summary>Port-only (Redux HD): what a co-op save's header says of its campaign (MCCoopCampaign's remarks), but its images' digests.</summary>
struct MCCoopHeader
{
    struct MCSeat
    {
        std::string Key;
        std::string Name;
    };

    std::string Id;
    uint32_t Serial = 0;
    int32_t Planet = 0;
    int32_t Mission = 0;
    bool Won = false;
    bool AllTech = false;
    uint32_t DealTurn = 0;
    std::vector<MCSeat> Seats;
    size_t Openings = 0;
    /// <summary>A fan campaign's package and its mission's scenario (MCCoopCopy's).</summary>
    std::optional<std::string> Package;
    std::string Scenario;

    /// <summary>
    /// The campaign's save with this header, made of its companies' <paramref name="images"/>, none packed again; or why
    /// it wasn't made (logged). Any thread's.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> SaveOf(const MCCoopImages& images) const;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a campaign's save as it stands, still to be
/// packed: copies of all it takes, so the thread that writes it packs it (<see cref="MCCoopCampaign::KeepLater"/>).
/// </summary>
struct MCCoopUnpacked
{
    MCCoopHeader Header;
    MCCoopImages Images;
    MCCoopNewer Newer;

    /// <summary>The save's bytes, or why they weren't made (logged). Any thread's.</summary>
    std::expected<std::vector<uint8_t>, std::string> Pack() const;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign, as the host's game keeps
/// it: its seats and how far it has got.
/// </summary>
/// <remarks>
/// Its save (<see cref="Image"/>) is one packet file (lib/MCPacketFile.h, checksummed): packet 0 a FIT file, [Coop]
/// Version, Id, Serial, Planet, Mission, Won, DealTurn, Seats, Openings, then for each seat [Seat<i>n</i>] Key, Name and the
/// SHA-256 of its image (Digest), and for each opening [Opening<i>n</i>] Digest; then each seat's image
/// (MCCoopCompany::Image), then each opening's, raw. A game keeps the newest copy of each campaign in its save folder,
/// as <i>Id</i>.coop (LOAD GAME lists .sav files only; the co-op HOST GAME lists the copies).
/// </remarks>
struct MCCoopCampaign
{
    /// <summary>The most players a co-op campaign seats.</summary>
    static constexpr size_t MostSeats = 3;

    /// <summary>A kept copy's extension in the save folder (<i>Id</i>.coop; the saves' is .sav).</summary>
    static constexpr std::string_view CopyExtension = ".coop";
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a kept copy's backup's, beside it
    /// (<i>Id</i>-<i>serial</i>-<i>time</i>.coopbackup, <see cref="KeepHostsCopy"/>); CO-OP lists none.
    /// </summary>
    static constexpr std::string_view BackupExtension = ".coopbackup";

    /// <summary>
    /// Seats the player with key <paramref name="key"/>, named <paramref name="name"/>, the session's player
    /// <paramref name="player"/>: in the seat kept for that key (unless another player sits there now); else (a host's own
    /// copy with no seat for its key; a guest is given one by MCCoopSession::TakeSeatAsk) in the first seat whose player is
    /// away (its key and name become theirs); else, while there are fewer
    /// than <see cref="MostSeats"/>, in a new seat holding the next of <see cref="Openings"/> (an empty company when
    /// there is none). Never by order or name; an empty key is never a seat's. None when every seat is taken, or the key's
    /// is another player's now.
    /// </summary>
    std::optional<size_t> Seat(std::string_view key, std::string_view name, uint32_t player);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining"): whether a seat is kept for key <paramref name="key"/> that
    /// the session's player <paramref name="player"/> would sit in (<see cref="Seat"/>'s first choice): its key that,
    /// no other player sitting there now.
    /// </summary>
    bool KeptFor(std::string_view key, uint32_t player) const;

    /// <summary>
    /// Port fix (Redux HD): whether a seat other than <paramref name="seat"/> is key <paramref name="key"/>'s, its player
    /// there or away: a key has one seat, so its player sits in no other.
    /// </summary>
    bool HasOtherSeat(std::string_view key, size_t seat) const;

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Joining": the host's seat button for a player not in a seat): seats the
    /// player with key <paramref name="key"/>, named <paramref name="name"/>, the session's player
    /// <paramref name="player"/>, in seat <paramref name="seat"/>: an absent player's (its key and name become theirs,
    /// its company stays), or the next new one (<paramref name="seat"/> the seats' count, while fewer than
    /// <see cref="MostSeats"/>: it holds the next of <see cref="Openings"/>). Whether they were seated (not in a seat
    /// taken, nor past the next new one, nor while another seat is the key's: <see cref="HasOtherSeat"/>).
    /// </summary>
    bool SeatAt(std::string_view key, std::string_view name, uint32_t player, size_t seat);

    /// <summary>The seat of the session's player <paramref name="player"/>, while they sit there; none otherwise.</summary>
    std::optional<size_t> SeatOf(uint32_t player) const;

    /// <summary>The session's player <paramref name="player"/> left: their seat is kept for them, away; whether they had one.</summary>
    bool Leave(uint32_t player);

    /// <summary>
    /// The host moves the session's player <paramref name="player"/> to seat <paramref name="seat"/>: whoever had it
    /// (away or not) takes the player's old seat. The players move (keys, names, who sits there), the companies stay.
    /// Whether it was done (the player seated and the seat there).
    /// </summary>
    bool MoveSeat(uint32_t player, size_t seat);

    /// <summary>
    /// Starts the campaign from start file <paramref name="startFile"/> (<see cref="MCCoopCompany::ReadStart"/>): a new
    /// <see cref="Id"/> unless it has one (its seats' keys are the campaign's), its planet and first mission; the seats taken (one at least) dealt the file among them
    /// (<see cref="MCCoopCompany::Deal"/>), and each seat that may open later, index n, the share it would have had in an
    /// n+1 seat deal (<see cref="Openings"/>). The file is read once a deal. Whether it read; refused, nothing changes.
    /// </summary>
    bool DealStart(std::string_view startFile);

    /// <summary>
    /// The campaign's save (the layout in the remarks above): each seat's and opening's company's image
    /// (MCCoopCompany::Image), GlobalLog() holding the campaign's mission and planet. The same campaign gives the same
    /// bytes on any game: what isn't the campaign (who sits where now, the time played, the drop) isn't written, and a
    /// name is written as a FIT text holds it (no quote or control character, at most 63 bytes).
    /// </summary>
    /// <returns>The bytes, or why they weren't made (logged): no <see cref="Id"/> (never dealt), no company, more than
    /// <see cref="MostSeats"/>, a seat's key not a key, GlobalLog() at another mission or planet.</returns>
    std::expected<std::vector<uint8_t>, std::string> Image();

    /// <summary>
    /// Port-only (Redux HD): <see cref="Image"/>'s two halves: each company packed, the work; then the save's bytes made
    /// of them with the header as the campaign stands now (its <see cref="Serial"/>), which costs next to nothing.
    /// </summary>
    /// <returns>As <see cref="Image"/>'s.</returns>
    std::expected<MCCoopPacked, std::string> Pack();
    std::expected<std::vector<uint8_t>, std::string> SaveOf(const MCCoopPacked& packed) const;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the campaign's save made of its companies'
    /// images, as last packed or as its host sent them, none packed again: <see cref="SaveOf"/> of them.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> SaveOf(const MCCoopImages& images) const;

    /// <summary>Port-only (Redux HD): what the campaign's save's header says of it as it stands.</summary>
    MCCoopHeader Header() const;

    /// <summary>Why the campaign's companies can't be packed now (<see cref="Image"/>'s returns); none when they can.</summary>
    std::optional<std::string> NotPacked() const;

    /// <summary>
    /// The campaign a save made by <see cref="Image"/> holds, every part checked first (<see cref="Facts"/>): its seats
    /// (each away, its company read by MCCoopCompany::FromImage) and openings, read one after another into GlobalLog(),
    /// which is left at the campaign's mission, planet and shop, its master file read; Solo off.
    /// </summary>
    /// <returns>The campaign, or why it wasn't read (logged).</returns>
    static std::expected<MCCoopCampaign, std::string> FromImage(std::span<const uint8_t> image);

    /// <summary>
    /// What co-op save <paramref name="image"/> says of its campaign, once every part of it is checked: the file and its
    /// checksum, its header's version, id, planet, counts, keys and names, each image's digest, and that each is a save
    /// of the header's mission and planet. Nothing is loaded.
    /// </summary>
    /// <returns>The facts, or why it isn't a co-op save this game reads.</returns>
    static std::expected<MCCoopCopy, std::string> Facts(std::span<const uint8_t> image);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): whether co-op save <paramref name="image"/>, every
    /// part of it checked (<see cref="Facts"/>), keeps a seat for key <paramref name="key"/> (not empty). Nothing is
    /// loaded: a copy a host refuses never reaches its logistics (<see cref="FromImage"/> leaves the copy's shop there).
    /// </summary>
    static bool Keeps(std::span<const uint8_t> image, std::string_view key);

    /// <summary>
    /// Each seat's and opening's image (MCCoopCompany::Image) co-op save <paramref name="image"/> holds, in order, once
    /// every part of it is checked (<see cref="Facts"/>). Nothing is loaded.
    /// </summary>
    /// <returns>The images, or why it isn't a co-op save this game reads.</returns>
    static std::expected<MCCoopImages, std::string> Images(std::span<const uint8_t> image);

    /// <summary>
    /// Keeps co-op save <paramref name="image"/> (checked, <see cref="Facts"/>) as its campaign's copy in the save folder
    /// (<i>Id</i>.coop) when its serial is newer than the copy kept's (or none is, or that one doesn't read: backed up
    /// first, <see cref="BackupExtension"/>, its serial 0; one that can't be read at all stays): written durably, beside
    /// it and renamed over it, as a save is (MCMissionLogisticsBridge::CommitSave).
    /// </summary>
    /// <returns>What became of it (logged unless kept or not newer).</returns>
    static MCCoopKept KeepCopy(std::span<const uint8_t> image);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): keeps the host's save
    /// <paramref name="image"/> as its campaign's copy (as <see cref="KeepCopy"/> does) whatever the serial of the copy
    /// kept: a guest's copy follows the host's, which the room plays. With <paramref name="backUp"/>, a copy kept that
    /// differs is first written beside it as a backup (<see cref="BackupExtension"/>); if that isn't written, the copy
    /// kept stays.
    /// </summary>
    /// <returns>What became of it (logged unless kept or not newer: the same bytes as the copy kept).</returns>
    static MCCoopKept KeepHostsCopy(std::span<const uint8_t> image, bool backUp);

    /// <summary>
    /// Port-only (Redux HD): <see cref="KeepCopy"/> or <see cref="KeepHostsCopy"/> (<paramref name="as"/>) of a save of
    /// campaign <paramref name="id"/> this game made or has checked, off the game's thread, so no frame waits on the disk: after the one being written, in
    /// place of one still waiting. A copy kept that this game neither wrote nor read last is backed up first, whatever it
    /// holds. Everything here that reads the copies kept waits for it (<see cref="FinishKeeping"/>).
    /// </summary>
    /// <returns>Its number, for <see cref="KeptLater"/>.</returns>
    static uint64_t KeepLater(std::string_view id, std::vector<uint8_t> image, MCCoopKeepAs as);
    /// <summary>The same of a save not made yet: the thread that writes it packs it first.</summary>
    static uint64_t KeepLater(MCCoopUnpacked save, MCCoopKeepAs as);
    /// <summary>What became of <see cref="KeepLater"/>'s <paramref name="number"/> (or of a later one written in its place); none till it has ended.</summary>
    static std::optional<MCCoopKept> KeptLater(uint64_t number);
    /// <summary>Waits until every copy asked for has been written, or refused.</summary>
    static void FinishKeeping();

    /// <summary>
    /// The copy kept of campaign <paramref name="id"/>'s save (<see cref="KeepCopy"/>), checked (<see cref="Facts"/>)
    /// and its campaign <paramref name="id"/>'s.
    /// </summary>
    /// <returns>The bytes, or why there are none (logged, naming the file, unless none is kept).</returns>
    static std::expected<std::vector<uint8_t>, std::string> ReadCopy(std::string_view id);

    /// <summary>
    /// The copies kept in the save folder that read (<see cref="ReadCopy"/>), by their files' names, each with its file's
    /// time; each that doesn't, logged.
    /// </summary>
    static std::vector<MCCoopCopy> Copies();
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting"): the copies kept of package <paramref name="package"/>'s
    /// campaigns (none: 1998's), in its own saves' folder, whichever data plays; those of data not in play are listed
    /// without their 'Mechs' chassis looked up, which hosting one does.
    /// </summary>
    static std::vector<MCCoopCopy> Copies(const std::optional<std::string>& package);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting" and "Joining"): when the copy kept of campaign
    /// <paramref name="id"/> was last written, as SDL tells time; 0 when it can't be told (logged).
    /// </summary>
    static SDL_Time CopySaved(std::string_view id);

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Hosting": the co-op HOST GAME's DELETE): this game's kept copy of campaign
    /// <paramref name="id"/> deleted (MCFileSystem::RemoveSave), the other players' copies untouched. Whether none is left
    /// (logged when one is).
    /// </summary>
    static bool DeleteCopy(std::string_view id);
    /// <summary>The same of package <paramref name="package"/>'s campaign (<see cref="Copies"/>'s), whichever data plays.</summary>
    static bool DeleteCopy(std::string_view id, const std::optional<std::string>& package);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the order a deal after a mission goes
    /// round <paramref name="finishers"/> (seat indexes, the players who finished it): from the first of them at or
    /// after seat <paramref name="dealTurn"/>, on in seat order and round. Each finisher once; none when none finished.
    /// </summary>
    static std::vector<size_t> DealRound(std::span<const size_t> finishers, uint32_t dealTurn);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): a mission's earnings
    /// <paramref name="points"/> paid to <paramref name="finishers"/> alike: all of it to one, half each to two, 40% each
    /// to three. The points over go one each to the first of them in the deal's order (<see cref="DealRound"/> from <paramref name="dealTurn"/>): each of the
    /// <paramref name="seats"/> seats' share, a seat whose player didn't finish none. All of it to nobody when none did.
    /// </summary>
    static std::vector<int32_t> SplitEarnings(int32_t points, std::span<const size_t> finishers, size_t seats,
                                              uint32_t dealTurn);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the seat each of <paramref name="things"/>
    /// things dealt in turn goes to, one each round <paramref name="finishers"/> in the deal's order
    /// (<see cref="DealRound"/> from <paramref name="dealTurn"/>). Empty when none finished.
    /// </summary>
    static std::vector<size_t> DealInTurn(std::span<const size_t> finishers, uint32_t dealTurn, size_t things);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "After the mission"): the deal's turn moves on a seat (round
    /// the seats), as it does after each mission whether or not anything was dealt.
    /// </summary>
    void RotateDeal();

    /// <summary>The campaign's id (MCRandomId), kept from its start.</summary>
    std::string Id;
    /// <summary>How many times the campaign has been saved (a game keeps the copy of the highest).</summary>
    uint32_t Serial = 0;
    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the fan campaign's package it's of, as it was made
    /// or read (MCCoopCopy's); its saves are kept in that one's save folder alone.
    /// </summary>
    std::optional<std::string> Package;
    /// <summary>The campaign's planet (CurPlanet: 0 1998's campaign, 1 the expansion's).</summary>
    int32_t Planet = 0;
    /// <summary>The campaign's current mission (MCLogistics::CurrentMission).</summary>
    int32_t Mission = 0;
    /// <summary>Whether it's finished: its last mission won, at which it stays (hosted again, that mission plays again).</summary>
    bool Won = false;
    /// <summary>
    /// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): its tech base is ALL, the host's choice at its start: each deal of
    /// its start file reads it so (MCLogistics::StartAllTech). In its save's header only when set.
    /// </summary>
    bool AllTech = false;
    /// <summary>The seats, in the order they were opened.</summary>
    std::vector<MCCoopSeat> Seats;
    /// <summary>The seat the next deal after a mission starts at (it moves on a seat each deal).</summary>
    uint32_t DealTurn = 0;
    /// <summary>
    /// The companies of the seats not opened yet, in seat order: the next seat opened takes the first. Each is what its
    /// seat would have been dealt at the campaign's start (<see cref="DealStart"/>).
    /// </summary>
    std::vector<MCCoopCompany> Openings;
};

/// <summary>Port-only (Redux HD): the callsigns of the MechWarriors the seats of <paramref name="campaign"/> have.</summary>
std::set<std::string> MCCoopCallsignsHeld(const MCCoopCampaign& campaign);

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Nobody is left out"): with fewer MechWarriors for hire in the store
/// of <paramref name="logistics"/> than seats of <paramref name="campaign"/> without one, puts up as many more as are
/// short: the campaign's next, whom its later missions' stores put up (MCLogistics::NextPilotsForHire), at their own
/// price. Returns them; none when there are enough, or when the campaign has no more.
/// </summary>
std::vector<std::shared_ptr<MCPurPilotData>> MCCoopHireEarly(const MCCoopCampaign& campaign,
                                                             const MCLogistics& logistics);
