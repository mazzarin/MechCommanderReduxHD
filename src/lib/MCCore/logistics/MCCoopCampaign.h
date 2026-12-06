#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign's seats. Each seat holds
// one player's own campaign holdings (a company: pilots, mechs, vehicles, spare components and resource points); the
// host's game seats the players by the key each game keeps (never by order or typed name), and a new campaign deals its
// start file's units, pilots and spares in turn among the seats. Single player's logistics works on a seat as on its own
// campaign: the seat is put into GlobalLog() while it does (MCCoopSeatInUse).

#include "lib/MCOptionalRef.h"
#include "main/MCLogistics.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
    /// copies one at a time; the resource points split evenly, the rest a point each to the first seats. Everything
    /// moves through the lists' own functions, each kind in the start's order, and each share is numbered as a load
    /// numbers its lists (MCLogistics::ReadCampaignBlocks), put in GlobalLog() while it is. The start is left empty.
    /// </summary>
    static std::vector<MCCoopCompany> Deal(MCCoopCompany& start, size_t seats);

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
    decltype(MCLogistics::DeploySlots) DeploySlots{};
    /// <summary>The resource points (single player's are the global ResourcePoints).</summary>
    int32_t ResourcePoints = 0;
};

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

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): one player's place in a co-op campaign.</summary>
struct MCCoopSeat
{
    /// <summary>The key of the player the seat is kept for (each game's own MCInternetCopyId()).</summary>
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
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): a co-op campaign, as the host's game keeps
/// it: its seats and how far it has got.
/// </summary>
struct MCCoopCampaign
{
    /// <summary>The most players a co-op campaign seats.</summary>
    static constexpr size_t MostSeats = 3;

    /// <summary>
    /// Seats the player with key <paramref name="key"/>, named <paramref name="name"/>, the session's player
    /// <paramref name="player"/>: in the seat kept for that key (unless another player sits there now); else, as a
    /// newcomer, in the first seat whose player is away (its key and name become theirs); else, while there are fewer
    /// than <see cref="MostSeats"/>, in a new seat holding the next of <see cref="Openings"/> (an empty company when
    /// there is none). Never by order or name; an empty key is never a seat's. None when every seat is taken.
    /// </summary>
    std::optional<size_t> Seat(std::string_view key, std::string_view name, uint32_t player);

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
    /// <see cref="Id"/>, its planet and first mission; the seats taken (one at least) dealt the file among them
    /// (<see cref="MCCoopCompany::Deal"/>), and each seat that may open later, index n, the share it would have had in an
    /// n+1 seat deal (<see cref="Openings"/>). The file is read once a deal. Whether it read; refused, nothing changes.
    /// </summary>
    bool DealStart(std::string_view startFile);

    /// <summary>The campaign's id (MCRandomId), kept from its start.</summary>
    std::string Id;
    /// <summary>How many times the campaign has been saved (a game keeps the copy of the highest).</summary>
    uint32_t Serial = 0;
    /// <summary>The campaign's planet (CurPlanet: 0 1998's campaign, 1 the expansion's).</summary>
    int32_t Planet = 0;
    /// <summary>The campaign's current mission (MCLogistics::CurrentMission).</summary>
    int32_t Mission = 0;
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
