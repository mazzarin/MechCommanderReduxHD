#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the co-op campaign a game plays in its
// session, the host's or the copy a guest holds, and its seats on the wire. The host's game holds the campaign (a new one
// dealt from a start file, or a kept copy); its room plays the campaign's mission (MCRoomModel::ChooseCoopMission). Each
// guest is told the seat table (CoopSeats) and asks for its seat by its key (CoopSeat); the host seats it by key, never
// by order or name, and sends its save (CoopSave) to every guest that lacks it or holds an older one; a guest whose kept
// copy is newer sends that instead, and the room plays it. A new campaign is dealt again among the seats as each player
// comes, until its first planning begins. For the planning each game puts its own seat's company into GlobalLog() (the
// campaign's shop with it); a guest's logistics operations go to the host (CoopOrder, MCCoopOrders), which runs them on
// that seat and sends the seat's state (CoopSeatState), which every game takes whole.

#include "lib/MCOptionalRef.h"
#include "logistics/MCCoopCampaign.h"
#include "network/MCCoopSeatMessages.h"

#include <map>
#include <memory>
#include <set>

/// <summary>
/// Port-only (Redux HD): the key this copy of the game is seated by in a co-op campaign: made from its
/// MCInternetCopyId() (the first 128 bits of the SHA-256 of a label and the id, as MCRandomId's digits), so the internet
/// games' service's id for this copy never goes to the other players, whose saves hold the key.
/// </summary>
std::string MCCoopSeatKey();

/// <summary>Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the co-op campaign of a game's session.</summary>
class MCCoopSession
{
public:
    /// <summary>The session's co-op campaign (MultiPlayer()'s), once the host has one or a guest has been told of one.</summary>
    static MCOptionalRef<MCCoopSession> Current();

    /// <summary>Whether this game plays a co-op campaign now: a co-op room's (MCCoopIds::Played) whose campaign it holds.</summary>
    static bool Playing();

    // ---- The host's ----

    /// <summary>
    /// Hosts a new co-op campaign in this game's room: start file <paramref name="startFile"/> (NEW CAMPAIGN's,
    /// "start0") dealt to this game's seat (dealt again among the seats as players come, until the first planning), and
    /// the room's mission its first. Whether it could be.
    /// </summary>
    static bool HostNew(std::string_view startFile);

    /// <summary>Hosts the copy this game keeps of co-op campaign <paramref name="id"/> in its room, at its mission. Whether it could be.</summary>
    static bool HostKept(std::string_view id);

    // ---- Every game's ----

    /// <summary>The room's tick (MCRoomModel::Tend): the host tells the newcomers the seats, and frees a gone player's seat.</summary>
    static void TendRoom();

    /// <summary>
    /// The host's START waits for this: every player of the room <paramref name="players"/> seated and sent the
    /// campaign's save. True when this game hosts no co-op campaign.
    /// </summary>
    static bool EveryoneSeated(std::span<const uint32_t> players);

    /// <summary>
    /// The planning begins (MCLogistics::LoadMatchMission, its match's file read): this game's seat's company put into
    /// GlobalLog() for it, the campaign's shop with it, from the seat's image. False (logged) when there's no seat to.
    /// </summary>
    static bool PutOwnSeatIn();

    /// <summary>The logistics goes (a mission's start): this game's seat's company taken back out of it, into the campaign.</summary>
    static void TakeOwnSeatOut();

    // ---- The messages (MCMultiPlayerHandlers), each checked as it was read ----

    /// <summary>The host takes guest <paramref name="from"/>'s ask for its seat (MCMPMessageType::CoopSeat).</summary>
    static void TakeSeatAsk(uint32_t from, const MCCoopSeatAsk& ask);
    /// <summary>A guest takes the host's seat table (CoopSeats).</summary>
    static void TakeSeatTable(const MCCoopSeatTable& table);
    /// <summary>A piece of a save from <paramref name="from"/> (CoopSave): the host's to a guest, a guest's newer copy to the host.</summary>
    static void TakeSavePiece(uint32_t from, MCCoopImagePiece piece);
    /// <summary>The host takes guest <paramref name="from"/>'s logistics operation (CoopOrder).</summary>
    static void TakeOrder(uint32_t from, const MCCoopOrder& order);
    /// <summary>A guest takes a piece of a seat's state from the host (CoopSeatState).</summary>
    static void TakeSeatStatePiece(MCCoopImagePiece piece);

    // ---- The orders (MCCoopOrders) ----

    /// <summary>The host's own seat changed here (an operation of its own): its state to every guest.</summary>
    void OwnSeatChanged();

    /// <summary>A guest's operation sent to the host, numbered (<see cref="OrdersSent"/>).</summary>
    void SendOrder(MCCoopOrder order);

    // ---- What it holds ----

    /// <summary>This game's seat in the campaign (its player's, while there); none before it's seated.</summary>
    std::optional<size_t> OwnSeat() const;

    /// <summary>A guest's: the host's seat table as last told (its campaign and serial, each seat's player).</summary>
    const MCCoopSeatTable& Table() const { return _Table; }

    /// <summary>
    /// The campaign's save as this game holds it now (MCCoopCampaign::Image, its own seat taken out of GlobalLog() while
    /// it's made): the same on every game of the session.
    /// </summary>
    std::expected<std::vector<uint8_t>, std::string> MakeSave();

    /// <summary>Whether this game hosts the campaign (else it's a guest's copy).</summary>
    bool Hosting = false;
    /// <summary>The campaign (a guest's: its copy of the host's; none dealt or taken yet: no Id).</summary>
    MCCoopCampaign Campaign;
    /// <summary>Each seat's image (MCCoopCompany::Image), as last made or taken: what a seat is loaded from.</summary>
    std::vector<std::vector<uint8_t>> SeatImages;
    /// <summary>The seat put into GlobalLog() for the planning, while it is (<see cref="PutOwnSeatIn"/>).</summary>
    std::optional<size_t> OwnSeatIn;
    /// <summary>A guest's: the orders it has sent and those the host has answered (its seat states naming them), and the last answer.</summary>
    uint16_t OrdersSent = 0;
    uint16_t OrdersAnswered = 0;
    MCCoopAnswer LastAnswer = MCCoopAnswer::None;
    /// <summary>The host's count of seat states sent; a guest's, the last it took.</summary>
    uint32_t Revision = 0;

private:
    /// <summary>The host's: what it knows of a guest seated or asking.</summary>
    struct MCGuest
    {
        std::string Key;
        std::string Name;
        /// <summary>The serial of the campaign's save it holds (its kept copy's, or the last sent it); none: none.</summary>
        std::optional<uint32_t> Serial;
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

    /// <summary>The session's (MultiPlayer()'s), made for a host or a guest when there is none.</summary>
    static MCOptionalRef<MCCoopSession> Make(bool hosting);
    /// <summary>The host: chooses the campaign's mission in its room (its mission file's scenario), every player told the seats again.</summary>
    bool ChooseMission();
    /// <summary>
    /// The host: the campaign saved again (its serial a step on when the save changed), kept, and each seat's image
    /// taken from it. Whether it was made (logged when not).
    /// </summary>
    bool Commit();
    /// <summary>The host: the seat table to everyone, the save to every guest seated that holds another, the room's start checked.</summary>
    void Share();
    /// <summary>The host: a new campaign dealt again among its seats, its id and serial kept. Whether it read.</summary>
    bool Deal();
    /// <summary>The host: the seat table to everyone.</summary>
    void SendTable();
    /// <summary>The host: the save to guest <paramref name="player"/>, which then holds it.</summary>
    void SendSave(uint32_t player);
    /// <summary>The host: seat <paramref name="seat"/>'s state to everyone, answering order <paramref name="order"/> (0: none).</summary>
    void SendSeatState(size_t seat, uint16_t order, MCCoopAnswer answer);
    /// <summary>
    /// The campaign replaced by <paramref name="campaign"/> read from save <paramref name="save"/> (its seats' images
    /// taken from it), this game's seat put back into GlobalLog() if it was in.
    /// </summary>
    bool TakeCampaign(MCCoopCampaign campaign, std::span<const uint8_t> save);
    /// <summary>The host: a guest's newer copy <paramref name="save"/> adopted, the players there seated again by key.</summary>
    void Adopt(std::span<const uint8_t> save, uint32_t from);
    /// <summary>A guest: the save the host sent taken.</summary>
    void TakeHostSave(std::span<const uint8_t> save);
    /// <summary>A guest: the seats' players as the host's table last told them.</summary>
    void SeatAsTold();
    /// <summary>A guest: the seat <paramref name="head"/> names replaced by <paramref name="image"/>, the host's.</summary>
    void TakeSeatState(const MCCoopImageHead& head, std::span<const uint8_t> image);
    /// <summary>
    /// A guest: this game's seat, in GlobalLog() for the planning, replaced by <paramref name="company"/>; its drop
    /// (this game's own, never in a save) kept by unit and put back (MCDeploy::Keep, PutBackKept).
    /// </summary>
    void ReplaceOwnSeat(MCCoopCompany company);
    /// <summary>
    /// The host: seat <paramref name="seat"/> (a guest's) held as its image reads (MCCoopCompany::FromImage), as every
    /// guest holds it.
    /// </summary>
    void ReadSeatBack(size_t seat);
    /// <summary>A guest: the save at the host's serial <paramref name="serial"/> made from the seats it holds, and kept.</summary>
    void FollowSerial(uint32_t serial);

    /// <summary>A new campaign's start file (the host's), dealt again as players come while <see cref="_Fresh"/>.</summary>
    std::string _StartFile;
    /// <summary>The host's: a new campaign whose first planning hasn't begun.</summary>
    bool _Fresh = false;
    /// <summary>The host's: the campaign's save as last made, and the guests it knows (by session id).</summary>
    std::vector<uint8_t> _Save;
    std::map<uint32_t, MCGuest> _Guests;
    /// <summary>The host's: the players in the room told the seat table.</summary>
    std::set<uint32_t> _Told;
    /// <summary>A guest's: the host's last table, and the campaign it asked its seat in.</summary>
    MCCoopSeatTable _Table;
    std::string _AskedIn;
    /// <summary>The logistics this game's seat is in for the planning (<see cref="OwnSeatIn"/>).</summary>
    std::weak_ptr<MCLogistics> _SeatLogistics;
    /// <summary>The saves being put together, by sender, and the seat states (the host's).</summary>
    std::map<uint32_t, MCCoopAssembly> _SavePieces;
    MCCoopAssembly _SeatPieces;
};
