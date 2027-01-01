#include "stdafx.h"
#include "logistics/MCCoopSession.h"
#include "gui/MCScreenChange.h"
#include "logistics/MCComStar.h"
#include "logistics/MCPlanningActions.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
#include "lib/MCRandomId.h"
#include "lib/MCSha256.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCChatView.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopPackages.h"
#include "logistics/MCCoopRoom.h"
#include "logistics/MCCoopRows.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogWarriorList.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "logistics/MCReadAtResults.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "mission/MCMissionResults.h"
#include "mission/MCScenario.h"
#include "network/MCInternetCopy.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCTeam.h"
#include "platform/MCFileSystem.h"
#include "ui/MCRmlDialog.h"

#ifndef SODIUM_STATIC
#define SODIUM_STATIC 1
#endif
#include <sodium/core.h>
#include <sodium/crypto_sign_ed25519.h>
#include <sodium/utils.h>

static_assert(MCCoopCampaign::MostSeats == MCCoopMostSeats);
static_assert(sizeof(MCMPCoopKey) == crypto_sign_ed25519_PUBLICKEYBYTES);
static_assert(sizeof(MCCoopSignature) == crypto_sign_ed25519_BYTES);
static_assert(sizeof(MCSha256::MCDigest) == crypto_sign_ed25519_SEEDBYTES);

namespace
{
    /// <summary>What a copy's seat key pair is made from, before its seat secret (MCCoopSeatSecret) and the campaign's id.</summary>
    constexpr std::string_view SeatKeyLabel = "Redux HD co-op seat ";
    /// <summary>
    /// What a room's host signs before the campaign's id and the room's nonce, and a guest's ask before those and the
    /// host's key: each its own, so neither signature passes for the other.
    /// </summary>
    constexpr std::string_view RoomLabel = "Redux HD co-op room ";
    constexpr std::string_view AskLabel = "Redux HD co-op seat ask ";
    /// <summary>How much of a seat's key the log says: enough to tell two apart.</summary>
    constexpr size_t LoggedKey = 8;
    /// <summary>Port-only (Redux HD): how often the host takes another name of a player in its seat (TakeSeatAsk).</summary>
    constexpr std::chrono::seconds SeatNameEvery{5};

    /// <summary>libsodium set up, once, as it asks before its first use.</summary>
    void SodiumReady()
    {
        static const bool ready = sodium_init() >= 0;
        Assert(ready, 0, " MCCoopSession: libsodium couldn't start ");
    }

    /// <summary>
    /// A copy's seat key pair in a campaign (MCCoopSeatKey's), made from the SHA-256 of the label, the copy's seat secret
    /// and the campaign's id; what it's made from and its private half wiped as they go.
    /// </summary>
    class MCSeatPair
    {
    public:
        MCSeatPair(std::string_view campaignId, std::string_view secret)
        {
            SodiumReady();
            std::string made = std::format("{}{} {}", SeatKeyLabel, secret, campaignId);
            MCSha256::MCDigest seed = MCSha256::Of(made);
            crypto_sign_ed25519_seed_keypair(_Public.data(), _Secret.data(), seed.data());
            sodium_memzero(made.data(), made.size());
            sodium_memzero(seed.data(), seed.size());
        }

        ~MCSeatPair() { sodium_memzero(_Secret.data(), _Secret.size()); }

        MCSeatPair(const MCSeatPair&) = delete;
        MCSeatPair& operator=(const MCSeatPair&) = delete;

        /// <summary>The public half, spelled as MCCoopIsKey's.</summary>
        std::string Key() const { return MCSha256::Hex(_Public); }

        /// <summary><paramref name="text"/>'s signature by the private half.</summary>
        MCCoopSignature Sign(std::string_view text) const
        {
            MCCoopSignature signature{};
            crypto_sign_ed25519_detached(signature.data(), nullptr, reinterpret_cast<const unsigned char*>(text.data()),
                                         text.size(), _Secret.data());
            return signature;
        }

    private:
        MCMPCoopKey _Public{};
        std::array<unsigned char, crypto_sign_ed25519_SECRETKEYBYTES> _Secret{};
    };

    /// <summary>Whether <paramref name="signature"/> is key <paramref name="key"/>'s (MCCoopIsKey's) of <paramref name="text"/>.</summary>
    bool SignedBy(std::string_view key, std::string_view text, const MCCoopSignature& signature)
    {
        SodiumReady();
        const std::optional<MCSha256::MCDigest> wire = MCCoopIsKey(key) ? MCSha256::FromHex(key) : std::nullopt;
        return wire.has_value() && crypto_sign_ed25519_verify_detached(
                                       signature.data(), reinterpret_cast<const unsigned char*>(text.data()),
                                       text.size(), wire->data()) == 0;
    }

    /// <summary>What a room's host signs: its campaign and nonce.</summary>
    std::string RoomText(std::string_view campaignId, std::string_view nonce)
    {
        return std::format("{}{} {}", RoomLabel, campaignId, nonce);
    }

    /// <summary>What a guest's ask signs: the room's campaign and nonce, its host's key, and the guest's player there.</summary>
    std::string AskText(std::string_view campaignId, std::string_view nonce, std::string_view hostKey, uint32_t player)
    {
        return std::format("{}{} {} {} {}", AskLabel, campaignId, nonce, hostKey, player);
    }

    /// <summary>The host's place on the co-op room's team, as CAMPAIGNS' co-op HOST GAME puts it there: the first.</summary>
    constexpr int8_t HostPlace = 0;

    /// <summary>This game's player's id in the session.</summary>
    uint32_t OwnId()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return game != nullptr && game->SessionManager != nullptr ? game->SessionManager->MyPlayerID : 0;
    }

    /// <summary>Whether player <paramref name="player"/> is in the session, not on its way out of it (its number gone).</summary>
    bool InTheSession(uint32_t player)
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        const std::shared_ptr<MCFidpPlayer> other =
            game != nullptr && game->SessionManager != nullptr ? game->SessionManager->GetPlayer(player) : nullptr;
        return other != nullptr && other->HasPlayerNumber;
    }

    /// <summary>This game's player's name in the session (what the others see), else the one it asked to play under.</summary>
    std::string OwnName()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

        if (game == nullptr)
        {
            return {};
        }

        const std::shared_ptr<MCFidpPlayer> player =
            game->SessionManager != nullptr ? game->SessionManager->MyPlayer() : nullptr;
        return player != nullptr ? player->Name : game->PlayerName;
    }

    /// <summary>The words a log line says <paramref name="answer"/> in.</summary>
    std::string_view AnswerWords(MCCoopAnswer answer)
    {
        switch (answer)
        {
            case MCCoopAnswer::Done:
                return "done";
            case MCCoopAnswer::NotThere:
                return "not there (its view behind)";
            case MCCoopAnswer::Refused:
                return "refused";
            case MCCoopAnswer::None:
                break;
        }

        return "no order";
    }

    /// <summary>A drop place holding no unit.</summary>
    constexpr MCLogistics::DeploySlot NoUnit = {.Unit = -1, .Vehicle = -1};

    /// <summary>Whether drop place <paramref name="place"/> holds a unit.</summary>
    bool Filled(const MCLogistics::DeploySlot& place)
    {
        return place.Unit >= 0 || place.Vehicle >= 0;
    }

    /// <summary>
    /// The places <paramref name="before"/> filled that <paramref name="logistics"/>'s drop no longer does, told to the
    /// other games as emptied (each held this game's unit there).
    /// </summary>
    void TellEmptied(const MCLogistics& logistics, const MCCoopDrop& before)
    {
        for (size_t lance = 0; lance < MCLogistics::NumLances; lance++)
        {
            for (size_t place = 0; place < MCLogistics::LanceSlots; place++)
            {
                if (Filled(before[lance][place]) && !Filled(logistics.DeploySlots[lance][place]))
                {
                    logistics.SendRemoveForceMessage(static_cast<int>(lance), static_cast<int>(place));
                }
            }
        }
    }

    /// <summary>Port-only (the workspace's SPEC-coop.md, "Joining"): <paramref name="company"/> as the room shows it.</summary>
    MCCoopStock StockOf(const MCCoopCompany& company)
    {
        const auto mechs = [](const std::unique_ptr<MCLogMechList>& list)
        { return list != nullptr ? list->GetMechCount() : 0; };
        const auto pilots = [](const std::unique_ptr<MCLogWarriorList>& list)
        { return list != nullptr ? list->GetWarriorCount() : 0; };
        return {.Mechs = static_cast<uint16_t>(mechs(company.ForceMechList) + mechs(company.MechList)),
                .Pilots = static_cast<uint16_t>(pilots(company.AssignedWarriorList) + pilots(company.WarriorList)),
                .Points = company.ResourcePoints};
    }

    /// <summary>
    /// Port-only (the workspace's SPEC-coop.md, "The room and the door"): this game's Preferences' difficulty as a co-op
    /// table carries it: a PREFS value past them plays as the default (MCSettingsModel's DIFFICULTY).
    /// </summary>
    uint8_t OwnDifficulty()
    {
        return static_cast<uint8_t>(
            GameDifficulty >= 0 && GameDifficulty < MCCoopDifficulties ? GameDifficulty : MCPrefsDefaults::Difficulty);
    }

    /// <summary>The room's start checked again (a player seated, or sent the save), when the room is up.</summary>
    void CheckRoom()
    {
        if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr && logistics->Room.Made())
        {
            logistics->Room.CheckGoodToGo();
        }
    }
}

std::string MCCoopSeatKey(std::string_view campaignId, std::string_view secret)
{
    return MCSeatPair(campaignId, secret).Key();
}

std::string MCCoopSeatKey(std::string_view campaignId)
{
    return MCCoopSeatKey(campaignId, MCCoopSeatSecret());
}

void MCCoopSignTable(MCCoopSeatTable& table, std::string_view nonce, std::string_view secret)
{
    const MCSeatPair pair(table.CampaignId, secret);
    table.Nonce = nonce;
    table.HostKey = pair.Key();
    table.HostSignature = pair.Sign(RoomText(table.CampaignId, table.Nonce));
}

bool MCCoopTableSigned(const MCCoopSeatTable& table)
{
    return SignedBy(table.HostKey, RoomText(table.CampaignId, table.Nonce), table.HostSignature);
}

bool MCCoopAsksIn(const MCCoopSeatTable& table, std::span<const uint8_t> kept)
{
    if (!MCCoopTableSigned(table))
    {
        return false;
    }

    // A copy older than the room's may predate the host's seat.
    const std::expected<MCCoopCopy, std::string> facts =
        kept.empty() ? std::unexpected(std::string()) : MCCoopCampaign::Facts(kept);
    return !facts.has_value() || facts->Id != table.CampaignId || facts->Serial < table.Serial ||
           MCCoopCampaign::Keeps(kept, table.HostKey);
}

MCCoopSeatAsk MCCoopSignedAsk(const MCCoopSeatTable& table, std::string_view secret, std::string_view name,
                              uint32_t player)
{
    const MCSeatPair pair(table.CampaignId, secret);
    return {.Key = pair.Key(),
            .Signature = pair.Sign(AskText(table.CampaignId, table.Nonce, table.HostKey, player)),
            .Name = std::string(name)};
}

bool MCCoopAskSigned(const MCCoopSeatAsk& ask, std::string_view campaignId, std::string_view nonce,
                     std::string_view hostKey, uint32_t player)
{
    return SignedBy(ask.Key, AskText(campaignId, nonce, hostKey, player), ask.Signature);
}

MCOptionalRef<MCCoopSession> MCCoopSession::Current()
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return game != nullptr ? MCOptionalOf(game->CoopSession) : std::nullopt;
}

bool MCCoopSession::Playing()
{
    const MCOptionalRef<MCCoopSession> session = Current();
    return session.has_value() && !session->get().Campaign.Id.empty() && MCCoopIds::Played();
}

bool MCCoopSession::Unheld()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!MCCoopIds::Played() || !current.has_value() || current->get().Hosting)
    {
        return false;
    }

    const MCCoopSession& session = *current;

    if (session._Table.CampaignId.empty())
    {
        return false;
    }

    // (An older serial with a seat's state still waiting, or asked for whole, is the host's, not yet taken.)
    const bool behind = session.Campaign.Serial != session._Table.Serial && session._HeldSeatStates.empty() &&
                        session._StatesAsked.empty();
    return session.Campaign.Id != session._Table.CampaignId || session._SeatImages.empty() || behind;
}

MCOptionalRef<MCCoopSession> MCCoopSession::Make(bool hosting)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr)
    {
        return std::nullopt;
    }

    if (game->CoopSession == nullptr)
    {
        game->CoopSession = std::make_shared<MCCoopSession>();
        game->CoopSession->Hosting = hosting;
    }

    return MCOptionalOf(game->CoopSession);
}

bool MCCoopSession::HostMade(const std::shared_ptr<MCCoopSession>& made)
{
    MCMultiPlayer& game = *MultiPlayer();
    const std::shared_ptr<MCCoopSession> before = std::exchange(game.CoopSession, made);
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::optional<std::string> scenario = made->PlayedScenario();

    // Port fix (Redux HD): its room packet first, so a campaign whose packet the disk doesn't take isn't saved: each try
    // at a new one left one more in CAMPAIGNS.
    if (logistics != nullptr && scenario.has_value() && logistics->Room.ReadyCoopMission(*scenario) && made->Commit() &&
        made->ChooseMission())
    {
        return true;
    }

    // Port fix (Redux HD): the campaign the room plays (or none) stays. A CHANGE that failed left the new campaign over
    // the old one's mission, which the room could then begin.
    game.CoopSession = before;
    SDL_Log("Co-op: campaign %s not hosted in the room, which stays as it was", made->Campaign.Id.c_str());
    return false;
}

bool MCCoopSession::HostNew(std::string_view startFile, std::optional<bool> allTech)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || !game->IsHost || GlobalLog() == nullptr)
    {
        SDL_Log("Co-op: a new campaign (%.*s) is hosted by a room's host alone", static_cast<int>(startFile.size()),
                startFile.data());
        return false;
    }

    // Its id first: this game's seat is kept by its key in it.
    MCCoopCampaign campaign;
    campaign.Id = MCRandomId();
    campaign.AllTech = allTech.value_or(GCampaignAllTech != 0);

    if (!campaign.Seat(MCCoopSeatKey(campaign.Id), OwnName(), OwnId()).has_value() || !campaign.DealStart(startFile))
    {
        SDL_Log("Co-op: a new campaign's start file %.*s wasn't dealt", static_cast<int>(startFile.size()),
                startFile.data());
        return false;
    }

    // A new campaign: whatever the room hosted before goes.
    const auto made = std::make_shared<MCCoopSession>();
    MCCoopSession& session = *made;
    session.Hosting = true;
    session._StartFile = startFile;
    session._Fresh = true;
    session.Campaign = std::move(campaign);
    SDL_Log("Co-op: new campaign %s hosted from %.*s", session.Campaign.Id.c_str(), static_cast<int>(startFile.size()),
            startFile.data());
    return HostMade(made);
}

bool MCCoopSession::HostKept(std::string_view id)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || !game->IsHost || GlobalLog() == nullptr)
    {
        SDL_Log("Co-op: a kept campaign (%.*s) is hosted by a room's host alone", static_cast<int>(id.size()),
                id.data());
        return false;
    }

    const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);

    if (!kept.has_value())
    {
        SDL_Log("Co-op: campaign %.*s isn't hosted: %s", static_cast<int>(id.size()), id.data(), kept.error().c_str());
        return false;
    }

    std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::FromImage(*kept);

    if (!campaign.has_value())
    {
        return false;
    }

    const auto made = std::make_shared<MCCoopSession>();
    MCCoopSession& session = *made;
    session.Hosting = true;
    session._Save = *kept;
    session.Campaign = std::move(*campaign);
    session._CopySaved = MCCoopCampaign::CopySaved(id);

    if (!session.Campaign.Seat(MCCoopSeatKey(session.Campaign.Id), OwnName(), OwnId()).has_value())
    {
        SDL_Log("Co-op: campaign %s has no seat for this game", session.Campaign.Id.c_str());
        return false;
    }

    SDL_Log("Co-op: kept campaign %s hosted at serial %u", session.Campaign.Id.c_str(), session.Campaign.Serial);
    return HostMade(made);
}

bool MCCoopSession::HostInRoom(std::string_view startFile, const std::optional<std::string>& kept,
                               std::optional<bool> allTech, const std::optional<std::string>& package)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (game == nullptr || !game->IsHost || logistics == nullptr || !logistics->Room.Made())
    {
        const std::string_view hosted = kept.has_value() ? std::string_view(*kept) : startFile;
        SDL_Log("Co-op: HOST GAME's co-op campaign (%.*s) waits for a room this game hosts",
                static_cast<int>(hosted.size()), hosted.data());
        return false;
    }

    // A launcher's room for more takes no more than the campaign has seats from here on, so nobody comes in past them; one
    // with more in stays as it is.
    constexpr auto Seats = static_cast<int32_t>(MCCoopCampaign::MostSeats);
    const int32_t most = logistics->Room.Most();

    if (most > Seats && !game->SessionManager->LimitPlayers(Seats))
    {
        return false;
    }

    // Port-only (the workspace's SPEC-coop.md, "Hosting"): the campaign's data, a fan campaign's package laid over the
    // game's own or taken off; what the room's last campaign still has to save goes to that one's folder first.
    const std::optional<std::string> laidBefore = MCFanCampaign::InPlayId();

    if (const MCOptionalRef<MCCoopSession> current = Current(); current.has_value() && laidBefore != package)
    {
        current->get().SaveIfDue(true);
    }

    const bool laid = MCCoopPackages::Lay(package);
    // The co-op room's players on one side, this game's in the first place.
    logistics->Room.Assign(OwnId(), MCRoomModel::Team1, HostPlace);

    if (laid && (kept.has_value() ? HostKept(*kept) : HostNew(startFile, allTech)))
    {
        return true;
    }

    // Not co-op's after all: the data as they were (one that can't be laid again is logged there).
    MCCoopPackages::Lay(laidBefore);

    // The room's size again (a refusal is logged there).
    if (most > Seats)
    {
        game->SessionManager->LimitPlayers(most);
    }

    // Port fix (Redux HD): the campaign the room goes on with read again, its players in their seats: the other one's
    // load, or its deal, left the game at its own mission and shop, so the host's next change to the seats wasn't saved.
    if (const MCOptionalRef<MCCoopSession> current = Current(); current.has_value() && current->get().Hosting)
    {
        current->get().UndoSeating(current->get().SeatedNow());
    }

    return false;
}

std::optional<std::string> MCCoopSession::PlayedScenario() const
{
    const std::shared_ptr<MCMission> mission = Mission();

    if (mission == nullptr || Campaign.Mission < 0 ||
        static_cast<size_t>(Campaign.Mission) >= mission->Scenarios.size())
    {
        SDL_Log("Co-op: campaign %s's mission %d isn't one its campaign plays", Campaign.Id.c_str(), Campaign.Mission);
        return std::nullopt;
    }

    return mission->Scenarios[static_cast<size_t>(Campaign.Mission)];
}

bool MCCoopSession::ChooseMission()
{
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::optional<std::string> name = PlayedScenario();

    if (logistics == nullptr || !name.has_value())
    {
        return false;
    }

    if (!logistics->Room.ChooseCoopMission(*name))
    {
        SDL_Log("Co-op: campaign %s's mission %s couldn't be chosen in the room", Campaign.Id.c_str(), name->c_str());
        return false;
    }

    // Every player in the room told the seats again.
    _Told.clear();
    return true;
}

std::optional<MCCoopSession::MCMadeSave> MCCoopSession::MakeNextSave()
{
    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): what the host's screen holds in hand is
    // saved in its place (another player's order saves the campaign while it's carried).
    const MCPlanningActions::MCHandEmptied emptied;
    const MCOwnSeatOut out(*this);
    // Each company packed once: the save's header alone says its serial.
    std::expected<MCCoopPacked, std::string> packed = Campaign.Pack();
    const auto saveNow = [this](const MCCoopPacked& companies) { return Campaign.SaveOf(companies); };
    std::expected<std::vector<uint8_t>, std::string> save = packed.and_then(saveNow);
    MCMadeSave made{.Serial = Campaign.Serial};

    // A save that changed (a seat's player, a new deal) is a newer one: the campaign's own only once it's kept.
    if (save.has_value() && !_Save.empty() && !std::ranges::equal(*save, Save()))
    {
        made.Serial = ++Campaign.Serial;
        save = packed.and_then(saveNow);
        --Campaign.Serial;
    }

    if (!save.has_value())
    {
        SDL_Log("Co-op: campaign %s's save wasn't made: %s", Campaign.Id.c_str(), save.error().c_str());
        return std::nullopt;
    }

    made.Save = std::move(*save);
    // The seats' images as the save holds them, the openings' after them.
    const auto openings = packed->Images.begin() + static_cast<ptrdiff_t>(Campaign.Seats.size());
    std::move(openings, packed->Images.end(), std::back_inserter(made.Images.Openings));
    packed->Images.erase(openings, packed->Images.end());
    made.Images.Seats = std::move(packed->Images);
    std::ranges::transform(Campaign.Seats, std::back_inserter(made.Unsaved),
                           [](const MCCoopSeat& seat) { return MCCoopUnsaved::Of(seat.Company); });
    return made;
}

void MCCoopSession::HoldSave(MCMadeSave made)
{
    Campaign.Serial = made.Serial;
    _Save = std::move(made.Save);
    _SaveBehind.reset();
    _SeatImages = std::move(made.Images.Seats);
    _OpeningImages = std::move(made.Images.Openings);
    _Newer = {};
    _SeatUnsaved = std::move(made.Unsaved);
}

bool MCCoopSession::Commit()
{
    std::optional<MCMadeSave> made = MakeNextSave();

    // Port-only (the r16 review): kept on this game's disk before it's the campaign's, so a save the disk didn't take
    // (logged) is never shared: the campaign stays at the save before it on every game, as the host's restart would
    // find it, and the player is told. (The save held may be a planning's, not on the disk yet: SaveIfDue.)
    if (!made.has_value() || ((!std::ranges::equal(made->Save, Save()) || !Written()) && !KeepSave(made->Save)))
    {
        return false;
    }

    HoldSave(std::move(*made));
    return true;
}

bool MCCoopSession::HoldChange(size_t seat)
{
    return HoldChanges(std::array{seat});
}

bool MCCoopSession::HoldChanges(std::span<const size_t> seats)
{
    std::expected<std::vector<MCCoopParts>, std::string> changed;
    {
        // What the host's screen holds in hand in its place, and its own seat with its campaign, as for any save.
        const MCPlanningActions::MCHandEmptied emptied;
        const MCOwnSeatOut out(*this);

        if (const std::optional<std::string> refused = Campaign.NotPacked(); refused.has_value())
        {
            changed = std::unexpected(*refused);
        }

        for (const size_t seat : seats)
        {
            if (std::expected<MCCoopParts, std::string> parts =
                    changed.has_value() ? Campaign.Seats[seat].Company.Parts() : std::unexpected(changed.error());
                parts.has_value())
            {
                changed->push_back(std::move(*parts));
            }
            else
            {
                changed = std::unexpected(std::move(parts.error()));
            }
        }

        _SeatUnsaved.resize(Campaign.Seats.size());

        for (const size_t seat : changed.has_value() ? seats : std::span<const size_t>{})
        {
            _SeatUnsaved[seat] = MCCoopUnsaved::Of(Campaign.Seats[seat].Company);
        }
    }

    if (!changed.has_value())
    {
        for (const size_t seat : seats)
        {
            SDL_Log("Co-op: seat %zu's change isn't campaign %s's: it's undone: %s", seat, Campaign.Id.c_str(),
                    changed.error().c_str());
            ReadSeatBack(seat);
        }

        return false;
    }

    // One that changed it is a newer save.
    bool newer = false;

    for (size_t at = 0; at < seats.size(); at++)
    {
        if (const auto held = HeldParts(seats[at]); !held.has_value() || held->get() != (*changed)[at])
        {
            newer = true;
        }
    }

    if (!newer)
    {
        return true;
    }

    NoteUnwritten();
    Campaign.Serial++;
    _SaveBehind = Campaign.Header();
    HoldShop(changed->back().back());

    for (size_t at = 0; at < seats.size(); at++)
    {
        _Newer.Seats.insert_or_assign(seats[at], std::move((*changed)[at]));
    }

    return true;
}

std::expected<std::reference_wrapper<const MCCoopParts>, std::string> MCCoopSession::HeldParts(size_t seat)
{
    auto held = _Newer.Seats.find(seat);

    if (held == _Newer.Seats.end())
    {
        std::expected<MCCoopParts, std::string> parts = MCCoopImageParts(_SeatImages[seat]);

        if (!parts.has_value())
        {
            return std::unexpected(std::move(parts.error()));
        }

        held = _Newer.Seats.emplace(seat, std::move(*parts)).first;
    }

    // (Another seat's order changed it since.)
    if (!_Newer.Shop.empty() && held->second.back() != _Newer.Shop)
    {
        held->second.back() = _Newer.Shop;
    }

    return std::cref(held->second);
}

void MCCoopSession::HoldShop(std::vector<uint8_t> shop)
{
    _Newer.OpeningShops = OpeningShops(shop);
    _Newer.Shop = std::move(shop);
}

std::vector<std::vector<uint8_t>> MCCoopSession::OpeningShops(std::span<const uint8_t> shop) const
{
    std::vector<std::vector<uint8_t>> shops;
    std::ranges::transform(Campaign.Openings, std::back_inserter(shops),
                           [shop](const MCCoopCompany& opening) { return MCCoopShopFor(opening, shop); });
    return shops;
}

const std::vector<std::vector<uint8_t>>& MCCoopSession::SeatImages()
{
    if (!_Newer.Seats.empty())
    {
        // (One that didn't take its change, logged, is as it was.)
        static_cast<void>(EvenShops());
    }

    return _SeatImages;
}

std::span<const uint8_t> MCCoopSession::Save()
{
    if (_SaveBehind.has_value())
    {
        std::expected<std::vector<uint8_t>, std::string> save =
            std::unexpected("its last changes aren't in its images");

        if (EvenShops())
        {
            save = _SaveBehind->SaveOf({.Seats = _SeatImages, .Openings = _OpeningImages});
        }

        if (!save.has_value())
        {
            SDL_Log("Co-op: campaign %s's save at serial %u wasn't made: %s", _SaveBehind->Id.c_str(),
                    _SaveBehind->Serial, save.error().c_str());
            return {};
        }

        _Save = std::move(*save);
        _SaveBehind.reset();
    }

    return _Save;
}

void MCCoopSession::NoteUnwritten()
{
    if (!_UnwrittenSince.has_value())
    {
        _UnwrittenSince = SDL_GetTicks();
    }
}

bool MCCoopSession::Written() const
{
    return !_UnwrittenSince.has_value() && !_Keeping.has_value();
}

bool MCCoopSession::SaveDue() const
{
    return _UnwrittenSince.has_value() && SDL_GetTicks() - *_UnwrittenSince >= WriteAfter;
}

void MCCoopSession::SaveIfDue(bool now)
{
    TendKeeping();

    if (_UnwrittenSince.has_value() && HoldsEverySeat() && (now || SaveDue()))
    {
        _UnwrittenSince.reset();

        if (Hosting)
        {
            KeepOwn();
        }
        else
        {
            KeepHeld();
        }
    }

    TellNotSaved();
}

void MCCoopSession::KeepOwn()
{
    MCCoopKeepAs as;

    // A room taken over: over this game's own line, backed up as the host's first save there takes its place.
    if (_SaveUnkept)
    {
        _Line->Own = OwnLineKept();
        _LineJudged = true;
        as = {.Hosts = true, .Line = _Line};
    }

    // (Packed by the thread that writes it.)
    _Keeping = MCKeeping{
        .Write = _SaveBehind.has_value()
                     ? MCCoopCampaign::KeepLater({.Header = *_SaveBehind,
                                                  .Images = {.Seats = _SeatImages, .Openings = _OpeningImages},
                                                  .Newer = _Newer},
                                                 std::move(as))
                     : MCCoopCampaign::KeepLater(Campaign.Id, _Save, std::move(as))};
}

void MCCoopSession::KeepHeld()
{
    std::expected<std::vector<uint8_t>, std::string> save = HeldSave();

    if (!save.has_value())
    {
        SDL_Log("Co-op: campaign %s's save at the host's serial %u wasn't made: %s", Campaign.Id.c_str(),
                Campaign.Serial, save.error().c_str());
        NoteNotKept();
        return;
    }

    KeepHosts(Campaign.Id, *save);
    _HostsSave = std::move(*save);
}

void MCCoopSession::HoldImages(MCCoopImages images)
{
    _SeatImages = std::move(images.Seats);
    _OpeningImages = std::move(images.Openings);
    _SeatUnsaved.clear();
    _Newer = {};
    _Unread.clear();
    _States.Begin(_SeatImages);
    ++_SavesHeld;
}

bool MCCoopSession::KeepSave(std::span<const uint8_t> save)
{
    // (One still on its way first: what became of it is this one's to say.)
    MCCoopCampaign::FinishKeeping();
    TendKeeping();

    if (const MCCoopKept kept =
            _SaveUnkept ? MCCoopCampaign::KeepHostsCopy(save, OwnLineKept()) : MCCoopCampaign::KeepCopy(save);
        kept == MCCoopKept::NotWritten || kept == MCCoopKept::Refused)
    {
        _NotSavedUntold = true;
        return false;
    }

    _SaveUnkept = false;
    _UnwrittenSince.reset();
    _NotSavedUntold = false;
    _CopyNotKept = false;
    return true;
}

bool MCCoopSession::OwnLineKept() const
{
    return !_LineJudged || _Line->Own;
}

void MCCoopSession::TellNotSaved()
{
    if (const MCOptionalRef<MCLogChat> chat = MenusChat(); _NotSavedUntold && chat.has_value())
    {
        chat->get().AddLine(Hosting ? NotSavedText : CopyNotSavedText);
        _NotSavedUntold = false;
    }
}

void MCCoopSession::TellTopUps()
{
    const std::vector<MCTopUp> given = std::exchange(_TopUps, {});

    if (given.empty() || _TopUpsOf != Campaign.Id || MultiPlayer() == nullptr)
    {
        return;
    }

    for (const MCTopUp& topUp : given)
    {
        // An absent player's is in their seat when they're back: nobody here to tell of it.
        if (topUp.Seat < Campaign.Seats.size() && Campaign.Seats[topUp.Seat].Present)
        {
            const std::string line = std::format(TopUpFormat, MCChatView::AsNameBytes(Campaign.Seats[topUp.Seat].Name),
                                                 MCGroupedPoints(topUp.Points));
            // The guests', then this game's own: what it sends doesn't come back to it.
            MultiPlayer()->SendChat(0, line, MCChatKind::Notice);
            MultiPlayer()->ShowChat(line, MCChatKind::Notice);
        }
    }
}

void MCCoopSession::Share()
{
    SendTable();

    for (const auto& [player, guest] : _Guests)
    {
        if (Campaign.SeatOf(player).has_value() && guest.Serial != Campaign.Serial)
        {
            SendSave(player);
        }
    }

    CheckRoom();
}

void MCCoopSession::SendTable()
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr)
    {
        return;
    }

    _Table = TableNow();
    game->SendCoopSeats(_Table);
    Reweigh();
}

MCCoopSeatTable MCCoopSession::TableNow()
{
    // Each seat's company as the campaign holds it (this game's out of GlobalLog() while it's in).
    const MCOwnSeatOut out(*this);
    MCCoopSeatTable table{.CampaignId = Campaign.Id,
                          .Serial = Campaign.Serial,
                          .CopyPlayer = _Fresh ? 0 : OwnId(),
                          .CopySaved = _Fresh ? 0 : _CopySaved,
                          .Planet = static_cast<uint8_t>(std::clamp<int32_t>(Campaign.Planet, 0, MCCoopPlanets - 1)),
                          .Mission = static_cast<uint16_t>(
                              std::clamp<int32_t>(Campaign.Mission, 0, std::numeric_limits<uint16_t>::max())),
                          .Difficulty = OwnDifficulty()};
    const MCCoopSeatTable& signedBy = Signed();
    table.Nonce = signedBy.Nonce;
    table.HostKey = signedBy.HostKey;
    table.HostSignature = signedBy.HostSignature;

    for (const MCCoopSeat& seat : Campaign.Seats)
    {
        table.Rows.push_back(
            {.Name = seat.Name, .Player = seat.Player, .Present = seat.Present, .Stock = StockOf(seat.Company)});
    }

    if (Campaign.Seats.size() < MCCoopCampaign::MostSeats)
    {
        table.Opening = Campaign.Openings.empty() ? MCCoopStock{} : StockOf(Campaign.Openings.front());
    }

    table.Package = MCCoopPackages::InPlay();
    return table;
}

const MCCoopSeatTable& MCCoopSession::Signed()
{
    // Signed again only when the campaign or the room changes: the room's screen asks for the table every frame.
    if (_Signed.CampaignId != Campaign.Id || _Signed.Nonce != _Nonce)
    {
        _Signed = {.CampaignId = Campaign.Id};
        MCCoopSignTable(_Signed, _Nonce, MCCoopSeatSecret());
    }

    return _Signed;
}

MCCoopSeatTable MCCoopSession::TableShown()
{
    return Hosting && !Campaign.Id.empty() ? TableNow() : _Table;
}

std::optional<int32_t> MCCoopSession::PlayedDifficulty()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get()._Table.CampaignId.empty())
    {
        return std::nullopt;
    }

    return current->get()._Table.Difficulty;
}

bool MCCoopSession::CanSetDifficulty()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    // The campaign's own id: the seat table told carries one only once a guest has joined.
    return current.has_value() && current->get().Hosting && !current->get().Campaign.Id.empty() &&
           logistics != nullptr && logistics->Room.Made() && logistics->Room.CanChangeTeams();
}

bool MCCoopSession::SetDifficulty(int32_t difficulty)
{
    if (!CanSetDifficulty() || difficulty < 0 || difficulty >= MCCoopDifficulties || difficulty == OwnDifficulty())
    {
        return false;
    }

    // Preferences' own: the room's setting is no second one. Its save failing says so, as Preferences' ACCEPT's does.
    GameDifficulty = difficulty;
    MCSettingsModel::TellIfNotSaved(SavePrefs(), false);
    SDL_Log("Co-op: the host set the campaign's difficulty to %d in the room", difficulty);
    Current()->get().SendTable();
    return true;
}

bool MCCoopSession::StepDifficulty(int32_t steps)
{
    return SetDifficulty(((OwnDifficulty() + steps) % MCCoopDifficulties + MCCoopDifficulties) % MCCoopDifficulties);
}

bool MCCoopSession::CanSeat(uint32_t player, size_t seat) const
{
    const auto guest = _Guests.find(player);
    return guest != _Guests.end() && !Campaign.HasOtherSeat(guest->second.Key, seat);
}

bool MCCoopSession::SeatPlayer(uint32_t player, size_t seat, std::optional<std::string_view> replacing)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty())
    {
        SDL_Log("Co-op: player %u isn't seated in seat %zu: this game hosts no co-op campaign", player, seat);
        return false;
    }

    MCCoopSession& session = *current;
    const size_t seats = session.Campaign.Seats.size();
    const auto guest = session._Guests.find(player);
    const bool sitting = session.Campaign.SeatOf(player).has_value();

    // Port-only (the workspace's SPEC-coop.md, "Joining"): the player the host agreed to replace may have come back
    // since the question was asked, or the seat be another's: nothing then is as the host was asked.
    if (replacing.has_value() && (sitting || seat >= seats || session.Campaign.Seats[seat].Present ||
                                  session.Campaign.Seats[seat].Key != *replacing))
    {
        SDL_Log(
            "Co-op: player %u isn't seated in seat %zu of campaign %s: it isn't the absent player's the host agreed "
            "to replace any more (key %.*s...)",
            player, seat, session.Campaign.Id.c_str(), static_cast<int>(std::min(replacing->size(), LoggedKey)),
            replacing->data());
        return false;
    }

    const std::vector<MCSeated> before = session.SeatedNow();

    // One seated moves (whoever had the seat taking theirs); one waiting sits by the key it asked with.
    const bool seated = sitting ? session.Campaign.MoveSeat(player, seat)
                        : guest != session._Guests.end()
                            ? session.Campaign.SeatAt(guest->second.Key, guest->second.Name, player, seat)
                            : false;

    if (!seated)
    {
        SDL_Log("Co-op: player %u isn't seated in seat %zu of campaign %s (%zu seats): %s", player, seat,
                session.Campaign.Id.c_str(), seats,
                sitting || guest != session._Guests.end() ? "that seat isn't one it can take"
                                                          : "it hasn't asked for a seat");
        return false;
    }

    SDL_Log("Co-op: the host seated player %u in seat %zu of campaign %s", player, seat, session.Campaign.Id.c_str());

    // A new campaign before its first planning: dealt again among its seats.
    if ((session._Fresh && session.Campaign.Seats.size() > seats && !session.Deal()) || !session.Commit())
    {
        session.UndoSeating(before);
        return false;
    }

    session.Share();
    return true;
}

void MCCoopSession::SendSave(uint32_t player)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    const std::span<const uint8_t> save = Save();

    if (game == nullptr || game->SessionManager == nullptr || save.empty())
    {
        return;
    }

    SDL_Log("Co-op: campaign %s's save (serial %u, %zu bytes) sent to player %u", Campaign.Id.c_str(), Campaign.Serial,
            save.size(), player);
    // Its player's seat's next number with it: a purchase refused since the save used some up.
    const std::optional<size_t> seat = Campaign.SeatOf(player);
    game->SendCoopSave(player,
                       {.CampaignId = Campaign.Id,
                        .Serial = Campaign.Serial,
                        .Seat = static_cast<uint8_t>(seat.value_or(0)),
                        .Next = seat.has_value() ? NextNumber(*seat) : 0},
                       save);
    _Guests[player].Serial = Campaign.Serial;
    // What each seat's next state is told as a change of (MCCoopStates). Once the planning has begun the others hold
    // states told since: each seat's next goes whole, to every guest.
    _States.Begin(OwnSeatIn.has_value() ? std::span<const std::vector<uint8_t>>{} : SeatImages());
}

void MCCoopSession::SendSeatState(size_t seat, uint16_t order, MCCoopAnswer answer, MCSentAs as, bool more)
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (game == nullptr || game->SessionManager == nullptr || seat >= _SeatImages.size())
    {
        return;
    }

    // With what its save leaves out; none for a seat as its save reads (no order yet in this planning).
    const MCCoopUnsaved unsaved = seat < _SeatUnsaved.size() ? _SeatUnsaved[seat] : MCCoopUnsaved{};
    const auto parts = HeldParts(seat);
    std::vector<uint8_t> changed;

    if (as != MCSentAs::Whole && game->CoopChangesTaken())
    {
        std::optional<MCCoopSeatChange> change = parts.has_value() ? _States.Tell(seat, unsaved, *parts) : std::nullopt;

        if (change.has_value())
        {
            change->Lightest = LightestOf(seat);
            changed = MCCoopChangeImage(*change);
        }
    }

    // Whole, its save packed, only for a game that needs it so.
    std::vector<uint8_t> state;

    if (changed.empty() || game->CoopChangesTaken(false))
    {
        const auto image = parts.and_then([](const MCCoopParts& held) { return MCCoopImageOf(held); });
        state = MCCoopStateImage(unsaved, image.value_or(_SeatImages[seat]));
    }

    if (as == MCSentAs::Whole)
    {
        _States.Hold(seat, state);
    }

    Revision++;
    game->SendCoopSeatState({.CampaignId = Campaign.Id,
                             .Serial = more ? Campaign.Serial - 1 : Campaign.Serial,
                             .Revision = Revision,
                             .Order = order,
                             .Seat = static_cast<uint8_t>(seat),
                             .Answer = answer,
                             .Next = NextNumber(seat)},
                            state, changed);
    Reweigh();
}

uint32_t MCCoopSession::NextNumber(size_t seat) const
{
    if (OwnSeatIn == seat)
    {
        if (const std::shared_ptr<MCLogistics> logistics = _SeatLogistics.lock(); logistics != nullptr)
        {
            return logistics->NextSeatNumber;
        }
    }

    return seat < Campaign.Seats.size() ? Campaign.Seats[seat].Company.NextSeatNumber : 0;
}

void MCCoopSession::RaiseNextNumber(size_t seat, uint32_t next)
{
    const std::shared_ptr<MCLogistics> logistics = OwnSeatIn == seat ? _SeatLogistics.lock() : nullptr;

    if (seat >= Campaign.Seats.size() || next > MCLogistics::MostSeatNumber)
    {
        SDL_Log("Co-op: seat %zu's next number %u isn't one of campaign %s's", seat, next, Campaign.Id.c_str());
        return;
    }

    uint32_t& held = logistics != nullptr ? logistics->NextSeatNumber : Campaign.Seats[seat].Company.NextSeatNumber;
    held = std::max(held, next);
}

void MCCoopSession::Weigh(int32_t tons)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value())
    {
        return;
    }

    current->get().MissionTons = tons;
    current->get().Reweigh();
}

std::optional<float> MCCoopSession::LightestOf(size_t seat) const
{
    // Another player's, as the host told it with a state not read (TakeStateUnread).
    if (const auto unread = _Unread.find(seat); unread != _Unread.end())
    {
        return unread->second;
    }

    // This game's own seat is in the planning's logistics while it's in (PutOwnSeatIn).
    if (const std::shared_ptr<MCLogistics> logistics = OwnSeatIn == seat ? _SeatLogistics.lock() : nullptr;
        logistics != nullptr)
    {
        return MCCoopLightestDrop(*logistics->ForceMechList, *logistics->MechList, *logistics->ForceVehicleList,
                                  *logistics->VehicleList);
    }

    const MCCoopCompany& company = Campaign.Seats[seat].Company;
    return MCCoopLightestDrop(*company.ForceMechList, *company.MechList, *company.ForceVehicleList,
                              *company.VehicleList);
}

void MCCoopSession::Reweigh()
{
    if (MissionTons <= 0 || GlobalLog() == nullptr)
    {
        return;
    }

    std::vector<std::optional<float>> lightest;

    for (size_t seat = 0; seat < Campaign.Seats.size(); seat++)
    {
        if (Campaign.Seats[seat].Present)
        {
            lightest.push_back(LightestOf(seat));
        }
    }

    const int32_t limit = MCCoopDropWeight(MissionTons, lightest);

    if (limit == MaxDeployTonnage)
    {
        return;
    }

    SDL_Log("Co-op drop: the mission's %d tons with %zu players present: the drop's limit %d (was %d)", MissionTons,
            lightest.size(), limit, MaxDeployTonnage);
    MaxDeployTonnage = limit;
    MCDeploy::TeamChanged();
}

void MCCoopSession::ForgetRoomLeft()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (!current.has_value() || !current->get().Hosting || game == nullptr || game->IsHost != 0)
    {
        return;
    }

    SDL_Log("Co-op: campaign %s, which this game hosted, went with its room: another game hosts this one",
            current->get().Campaign.Id.c_str());
    LetGo();
}

namespace
{
    /// <summary>The last write of a campaign let go of, still to be heard of (MCCoopSession::TendLastWrite), and whether it was the host's.</summary>
    struct MCLastWrite
    {
        uint64_t Write = 0;
        bool Hosts = false;
    };

    std::optional<MCLastWrite> TheLastWrite;
}

void MCCoopSession::LetGo()
{
    if (const MCOptionalRef<MCCoopSession> current = Current(); current.has_value())
    {
        SDL_Log("Co-op: campaign %s let go of", current->get().Campaign.Id.c_str());
        TakeOwnSeatOut();
        // (One refused before, in the room or the planning, is tried once more.)
        current->get().SaveIfDue(true);
        MultiPlayer()->CoopSession.reset();
    }

    // Port-only (the workspace's SPEC-coop.md, "Hosting"): and its fan campaign's package, whose saves are written to its
    // own folder; with no campaign held too (its match done with, or a room whose host's campaign never came).
    MCCoopPackages::TakeOff();
}

MCCoopSession::~MCCoopSession()
{
    // Port-only (Redux HD): gone with a room left, or with a match done with (DONE at its results): what becomes of its
    // last write is said once it's known, its chat gone with it.
    if (_Keeping.has_value())
    {
        TheLastWrite = MCLastWrite{.Write = _Keeping->Write, .Hosts = Hosting};
    }
}

void MCCoopSession::TendLastWrite()
{
    // (After the change of screen, whose end would take the dialog with it; never over another's question.)
    if (!TheLastWrite.has_value() || MCScreenChange::Running() || MCRmlDialogs::Shown())
    {
        return;
    }

    const std::optional<MCCoopKept> kept = MCCoopCampaign::KeptLater(TheLastWrite->Write);

    if (!kept.has_value())
    {
        return;
    }

    const bool hosts = std::exchange(TheLastWrite, std::nullopt)->Hosts;

    if (*kept == MCCoopKept::NotWritten || *kept == MCCoopKept::Refused)
    {
        SDL_Log("Co-op: the last write of a campaign let go of wasn't kept");
        MCRmlDialogs::Show(MCRmlDialog::MCSay{.Text = std::string(hosts ? NotSavedText : CopyNotSavedText)});
    }
}

void MCCoopSession::TendRoom()
{
    ForgetRoomLeft();
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (!current.has_value() || logistics == nullptr)
    {
        return;
    }

    MCCoopSession& session = *current;
    // Port-only (the r16 review): a save the disk didn't take (at a mission's results, before the menus are back to say
    // it) said in the room's chat: the host's, or a guest's copy.
    session.SaveIfDue(false);

    if (!session.Hosting || session.Campaign.Id.empty())
    {
        return;
    }

    const uint32_t me = OwnId();
    std::set<uint32_t> there;

    for (const MCRoomModel::MCSeat& seat : logistics->Room.Seats)
    {
        if (seat.Id != MCRoomModel::NoPlayer && seat.Id != me)
        {
            there.insert(seat.Id);
        }
    }

    bool tell = false;
    std::vector<uint32_t> gone;

    for (const MCCoopSeat& seat : session.Campaign.Seats)
    {
        if (seat.Present && seat.Player != me && !InTheSession(seat.Player))
        {
            gone.push_back(seat.Player);
        }
    }

    // A player gone from the session: its seat kept for its key, away. (Not one the room doesn't list yet: a guest seated
    // as it joined, a moment before the room lists it, lost its seat for good, as it asks once a room.)
    for (const uint32_t player : gone)
    {
        SDL_Log("Co-op: player %u left the room; seat %zu of campaign %s is kept for its key", player,
                session.Campaign.SeatOf(player).value_or(0), session.Campaign.Id.c_str());
        session.LeaveSeat(player);
        tell = true;
    }

    std::erase_if(session._Guests, [](const auto& guest) { return !InTheSession(guest.first); });
    std::erase_if(session._Told, [&there](uint32_t player) { return !there.contains(player); });

    // A newcomer is told the seats; its game asks for its seat.
    for (const uint32_t player : there)
    {
        tell = session._Told.insert(player).second || tell;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): every player on the room's first team, as the co-op
    // room's start wants them (one side, no one on the second team): a seat's place there means nothing.
    for (const uint32_t player : there)
    {
        if (!std::ranges::contains(logistics->Room.Team1Players, player))
        {
            logistics->Room.JoinTeam(player, MCRoomModel::Team1);
        }
    }

    // The host's difficulty changed in Preferences: told again, every game's in the mission.
    tell = tell || (!session._Table.CampaignId.empty() && session._Table.Difficulty != OwnDifficulty());

    if (tell)
    {
        session.SendTable();
        CheckRoom();
    }
}

void MCCoopSession::LeaveSeat(uint32_t player)
{
    if (const std::optional<size_t> seat = Campaign.SeatOf(player); seat.has_value())
    {
        Drops.erase(*seat);
        Campaign.Leave(player);
    }
}

bool MCCoopSession::EveryoneSeated(std::span<const uint32_t> players)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting)
    {
        return true;
    }

    const MCCoopSession& session = *current;
    const uint32_t me = OwnId();
    return std::ranges::all_of(players,
                               [&](uint32_t player)
                               {
                                   if (player == MCRoomModel::NoPlayer || player == me)
                                   {
                                       return true;
                                   }

                                   const auto guest = session._Guests.find(player);
                                   return session.Campaign.SeatOf(player).has_value() &&
                                          guest != session._Guests.end() &&
                                          guest->second.Serial == session.Campaign.Serial &&
                                          guest->second.Taken == session.Campaign.Serial;
                               });
}

bool MCCoopSession::SavesTaken()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting)
    {
        return true;
    }

    const MCCoopSession& session = *current;
    // A guest gone takes none (TendRoom forgets it only in the room).
    return std::ranges::all_of(session._Guests,
                               [&session](const auto& guest)
                               {
                                   return guest.second.Taken == guest.second.Serial ||
                                          !session.Campaign.SeatOf(guest.first).has_value() ||
                                          !InTheSession(guest.first);
                               });
}

std::optional<size_t> MCCoopSession::OwnSeat() const
{
    return Campaign.SeatOf(OwnId());
}

MCCoopSession::MCOwnSeatOut::MCOwnSeatOut(MCCoopSession& session) : _Session(session)
{
    if (_Session.OwnSeatIn.has_value() && *_Session.OwnSeatIn < _Session.Campaign.Seats.size())
    {
        _Logistics = _Session._SeatLogistics.lock();
    }

    if (_Logistics != nullptr)
    {
        _Session.Campaign.Seats[*_Session.OwnSeatIn].Company.SwapWith(*_Logistics);
    }
}

MCCoopSession::MCOwnSeatOut::~MCOwnSeatOut()
{
    if (_Logistics != nullptr)
    {
        _Session.Campaign.Seats[*_Session.OwnSeatIn].Company.SwapWith(*_Logistics);
    }
}

std::expected<MCCoopPacked, std::string> MCCoopSession::PackSeats()
{
    ReadSeats();
    const MCOwnSeatOut out(*this);
    return Campaign.Pack();
}

std::expected<std::vector<uint8_t>, std::string> MCCoopSession::MakeSave()
{
    return PackSeats().and_then([this](const MCCoopPacked& packed) { return Campaign.SaveOf(packed); });
}

bool MCCoopSession::PutOwnSeatIn()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (!current.has_value() || logistics == nullptr)
    {
        return false;
    }

    MCCoopSession& session = *current;
    TakeOwnSeatOut();
    session._HostsSaveReadIn.reset();
    const std::optional<size_t> own = session.OwnSeat();

    if (!own.has_value() || *own >= session._SeatImages.size())
    {
        SDL_Log("Co-op: this game's player %u has no seat in campaign %s to plan with", OwnId(),
                session.Campaign.Id.c_str());
        return false;
    }

    static_cast<void>(session.EvenShops());

    // Each planning begins from the campaign's save on every game: the host's other seats, which it keeps from then on as
    // their orders leave them, are held as their own games read them.
    session._SeatUnsaved.clear();

    for (size_t seat = 0; session.Hosting && seat < session.Campaign.Seats.size(); seat++)
    {
        if (seat != *own)
        {
            session.ReadSeatBack(seat);
        }
    }

    // Its image read into a new company, which leaves the campaign's shop in the logistics (every seat's holds it).
    std::expected<MCCoopCompany, std::string> company =
        MCCoopCompany::FromImage(session._SeatImages[*own], {}, session.NextNumber(*own));

    if (!company.has_value())
    {
        SDL_Log("Co-op: seat %zu of campaign %s wasn't read to plan with: %s", *own, session.Campaign.Id.c_str(),
                company.error().c_str());
        return false;
    }

    session.Campaign.Seats[*own].Company = std::move(*company);
    session.Campaign.Seats[*own].Company.SwapWith(*logistics);
    session.OwnSeatIn = own;
    session._SeatLogistics = logistics;
    session._Played = true;
    // A planning's drops are its own: the other players' told again as they place their units.
    session.Drops.clear();

    // Port-only (the workspace's SPEC-coop.md, "Leaving"): a room taken over plays on from here as this game's campaign:
    // its save is this game's copy now.
    if (session.Hosting && session._SaveUnkept)
    {
        session.NoteUnwritten();
        session.SaveIfDue(true);
    }

    // Its first planning begun, a new campaign is dealt no more.
    session._Fresh = false;
    MCDeploy::CountTons();
    MCDeploy::Changed();
    SDL_Log("Co-op: seat %zu of campaign %s (serial %u) is this game's to plan with", *own, session.Campaign.Id.c_str(),
            session.Campaign.Serial);
    return true;
}

void MCCoopSession::TakeOwnSeatOut()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().OwnSeatIn.has_value())
    {
        return;
    }

    MCCoopSession& session = *current;

    // Port-only (the workspace's SPEC-coop.md, "Planning orders"): the planning is over, by the launch or any way out:
    // what it changed goes to this game's copy, a change of the host's own made just before with it.
    if (!session._SeatLogistics.expired())
    {
        MCPlanningActions::SendOwnSeat(true);
    }

    session.SaveIfDue(true);

    // Taken out of the logistics it was put in (one gone took the seat's lists with it: the seat's image stays).
    if (const std::shared_ptr<MCLogistics> logistics = session._SeatLogistics.lock(); logistics != nullptr)
    {
        session.Campaign.Seats[*session.OwnSeatIn].Company.SwapWith(*logistics);
    }
    else
    {
        SDL_Log("Co-op: seat %zu of campaign %s went with its logistics; its image is kept", *session.OwnSeatIn,
                session.Campaign.Id.c_str());
    }

    // Its trades go with a planning; the count of this game's goes on, so no word on an old one is taken for a new one's.
    session._Trades = {.Made = session._Trades.Made, .Changes = session._Trades.Changes + 1};
    session.OwnSeatIn.reset();
    session._SeatLogistics.reset();
    session.MissionTons = 0;
}

void MCCoopSession::TakeSeatAsk(uint32_t from, const MCCoopSeatAsk& ask)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty() || from == OwnId())
    {
        SDL_Log("Co-op: player %u's ask for a seat dropped: this game hosts no co-op campaign", from);
        return;
    }

    MCCoopSession& session = *current;

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the key seats its player only when it
    // signed this room's campaign, nonce and host and the player that sent it: a key another player knows (every seat's
    // is in the saves) seats no one, nor an ask made for another room or sent again by another player.
    if (!MCCoopAskSigned(ask, session.Campaign.Id, session._Nonce, session.Signed().HostKey, from))
    {
        SDL_Log("Co-op: player %u (%s)'s ask for a seat in campaign %s dropped: its key (%.*s...) didn't sign it for "
                "this room",
                from, ask.Name.c_str(), session.Campaign.Id.c_str(), static_cast<int>(LoggedKey), ask.Key.c_str());
        return;
    }

    MCGuest& guest = session._Guests[from];

    // Port fix (Redux HD): asked with its own key by a player who sits in its seat, it can only change their name: the
    // same one changes nothing, and another is taken once in a while. Each ask saved the campaign and sent it to every
    // guest. (Not logged: a game asks once a room, so more than a few are a changed game's, as fast as it likes.)
    if (const std::optional<size_t> sits = session.Campaign.SeatOf(from);
        sits.has_value() && session.Campaign.Seats[*sits].Key == ask.Key)
    {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

        if (session.Campaign.Seats[*sits].Name == ask.Name || now < guest.NameFrom)
        {
            return;
        }

        guest.NameFrom = now + SeatNameEvery;
    }

    guest.Key = ask.Key;
    guest.Name = ask.Name;
    const std::vector<MCSeated> before = session.SeatedNow();

    // Port fix (Redux HD): its player back before the room knew their last connection was gone (up to half a minute): the
    // old one leaves the key's seat at once. Another seat was dealt them, or none was left, and a game asks once. (This
    // game's own seat is never given up: its key asked with is another game's of the same player's. Nor is any while the
    // key has a seat for this player: an earlier build could save two under one key, each a player's.)
    if (const auto lost = std::ranges::find_if(
            session.Campaign.Seats, [&](const MCCoopSeat& seat)
            { return seat.Present && seat.Key == ask.Key && seat.Player != from && seat.Player != OwnId(); });
        lost != session.Campaign.Seats.end() && !session.Campaign.KeptFor(ask.Key, from))
    {
        SDL_Log("Co-op: player %u is player %u back: their seat in campaign %s is theirs again", from, lost->Player,
                session.Campaign.Id.c_str());
        session.LeaveSeat(lost->Player);
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Joining"): a newcomer to a campaign begun (its key holds no
    // seat) waits, not in a seat, until the host seats them (SeatPlayer); a new campaign deals everyone in as they come,
    // until its first planning: in a seat of their own, an absent player's kept for them as ever (the host replaces one).
    // Port fix (Redux HD): with this game's own key (a copy of its user folder), it waits: a new campaign dealt it a
    // second seat under the key.
    const size_t seats = session.Campaign.Seats.size();
    const bool kept = session.Campaign.KeptFor(guest.Key, from);
    const bool taken = !kept && session.Campaign.HasOtherSeat(guest.Key, seats);

    if (!kept && (taken || !session._Fresh || seats >= MCCoopCampaign::MostSeats))
    {
        SDL_Log("Co-op: player %u (%s) waits, not in a seat: campaign %s's seat for its key (%.*s...) is %s", from,
                ask.Name.c_str(), session.Campaign.Id.c_str(), static_cast<int>(LoggedKey), guest.Key.c_str(),
                taken ? "another player's now" : "none: the host's to seat");
        session.SendTable();
        CheckRoom();
        return;
    }

    // (Neither is refused: the key's seat is free or theirs already, and there is room for a new one.)
    const size_t seat = kept ? session.Campaign.Seat(guest.Key, ask.Name, from).value_or(seats) : seats;

    if (!kept)
    {
        static_cast<void>(session.Campaign.SeatAt(guest.Key, ask.Name, from, seat));
    }

    SDL_Log("Co-op: player %u (%s) seated in seat %zu of campaign %s", from, ask.Name.c_str(), seat,
            session.Campaign.Id.c_str());

    // A new campaign before its first planning: dealt again among its seats.
    if ((session._Fresh && session.Campaign.Seats.size() > seats && !session.Deal()) || !session.Commit())
    {
        // It waits, not in a seat, as a newcomer: the host's to seat (SeatPlayer), the save tried again.
        session.UndoSeating(before);
        session.SendTable();
        CheckRoom();
        return;
    }

    session.Share();
}

std::vector<MCCoopSession::MCSeated> MCCoopSession::SeatedNow() const
{
    std::vector<MCSeated> seated;

    for (size_t seat = 0; seat < Campaign.Seats.size(); seat++)
    {
        if (Campaign.Seats[seat].Present)
        {
            seated.push_back({.Seat = seat, .Player = Campaign.Seats[seat].Player});
        }
    }

    return seated;
}

void MCCoopSession::UndoSeating(const std::vector<MCSeated>& seated)
{
    // Each seat's next number stays where it got to: a purchase refused since the save used some up.
    std::vector<uint32_t> next;

    for (size_t seat = 0; seat < Campaign.Seats.size(); seat++)
    {
        next.push_back(NextNumber(seat));
    }

    const std::span<const uint8_t> save = Save();
    std::expected<MCCoopCampaign, std::string> saved = MCCoopCampaign::FromImage(save);

    if (!saved.has_value() || !TakeCampaign(std::move(*saved), save))
    {
        SDL_Log("Co-op: campaign %s's seats weren't put back as last saved", Campaign.Id.c_str());
        return;
    }

    for (size_t seat = 0; seat < std::min(next.size(), Campaign.Seats.size()); seat++)
    {
        RaiseNextNumber(seat, next[seat]);
    }

    // Each seat as it was before the change: the save holds them in the same order.
    for (size_t seat = 0; seat < Campaign.Seats.size(); seat++)
    {
        const auto was = std::ranges::find(seated, seat, &MCSeated::Seat);
        Campaign.Seats[seat].Present = was != seated.end();
        Campaign.Seats[seat].Player = was != seated.end() ? was->Player : 0;
    }

    SDL_Log("Co-op: campaign %s's seats put back as last saved (serial %u)", Campaign.Id.c_str(), Campaign.Serial);
    TellNotSaved();
}

bool MCCoopSession::Deal()
{
    const std::string id = Campaign.Id;
    const uint32_t serial = Campaign.Serial;

    if (!Campaign.DealStart(_StartFile))
    {
        SDL_Log("Co-op: campaign %s's start file %s wasn't dealt again among %zu seats", id.c_str(), _StartFile.c_str(),
                Campaign.Seats.size());
        return false;
    }

    // The same campaign, dealt anew: its save newer (Commit).
    Campaign.Id = id;
    Campaign.Serial = serial;
    SDL_Log("Co-op: campaign %s dealt again among %zu seats", id.c_str(), Campaign.Seats.size());
    return true;
}

bool MCCoopSession::TakeSavePiece(uint32_t from, MCCoopImagePiece piece)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value())
    {
        SDL_Log("Co-op: player %u's save dropped: this game holds no co-op campaign", from);
        return true;
    }

    MCCoopSession& session = *current;
    std::vector<uint8_t> whole;
    MCCoopImageHead head;

    switch (session._SavePieces[from].Take(std::move(piece), whole, head))
    {
        case MCCoopAssembly::MCTaken::More:
            return true;
        case MCCoopAssembly::MCTaken::OutOfOrder:
        {
            SDL_Log("Co-op: a piece of player %u's save out of order; the save is dropped", from);
            return false;
        }
        case MCCoopAssembly::MCTaken::Whole:
            break;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): the host's save is the one played.
    if (session.Hosting)
    {
        SDL_Log("Co-op: player %u's save dropped: campaign %s's room plays this game's", from,
                session.Campaign.Id.c_str());
        return true;
    }

    const bool taken = session.TakeHostSave(whole);

    if (taken && head.Next != 0 && head.CampaignId == session.Campaign.Id)
    {
        session.RaiseNextNumber(head.Seat, head.Next);
    }

    return taken;
}

bool MCCoopSession::TakeCampaign(MCCoopCampaign campaign, std::span<const uint8_t> save)
{
    std::expected<MCCoopImages, std::string> images = MCCoopCampaign::Images(save);

    if (!images.has_value())
    {
        return false;
    }

    if (!OwnSeatIn.has_value())
    {
        Campaign = std::move(campaign);
        HoldImages(std::move(*images));
        return true;
    }

    // A save taken while this game plans (the host's after a mission reaching a guest whose planning began first): its
    // seat in the planning replaced by the save's, as a seat state's (ReplaceOwnSeat), if the save keeps it in its place.
    const size_t own = *OwnSeatIn;

    if (own >= campaign.Seats.size() || own >= images->Seats.size() ||
        campaign.Seats[own].Key != Campaign.Seats[own].Key)
    {
        SDL_Log("Co-op: campaign %s's save (serial %u) isn't taken while its planning goes on: seat %zu isn't this "
                "game's in it",
                campaign.Id.c_str(), campaign.Serial, own);
        return false;
    }

    std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(images->Seats[own]);

    if (!company.has_value())
    {
        SDL_Log(
            "Co-op: campaign %s's save (serial %u) isn't taken while its planning goes on: seat %zu wasn't read: %s",
            campaign.Id.c_str(), campaign.Serial, own, company.error().c_str());
        return false;
    }

    // While the seat is in, its place in the campaign holds the logistics' own holdings, which the new campaign keeps.
    MCCoopCompany held = std::move(Campaign.Seats[own].Company);
    Campaign = std::move(campaign);
    HoldImages(std::move(*images));
    Campaign.Seats[own].Company = std::move(held);
    ReplaceOwnSeat(std::move(*company));
    MCDeploy::Changed();
    SDL_Log("Co-op: campaign %s's save (serial %u) taken during the planning: seat %zu's put in again",
            Campaign.Id.c_str(), Campaign.Serial, own);
    return true;
}

bool MCCoopSession::TakeHostSave(std::span<const uint8_t> save)
{
    const auto dropped = [this]
    {
        SDL_Log("Co-op: the host's save dropped: it isn't the room's campaign %s's", _Table.CampaignId.c_str());
        return false;
    };

    // At the results (the host's win, sent as they came up) there is no logistics to read its seats with.
    if (GlobalLog() == nullptr)
    {
        const std::expected<MCCoopCopy, std::string> facts = MCCoopCampaign::Facts(save);

        // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): of the campaign's own data too, before it's
        // written over the copy kept.
        if (!facts.has_value() || facts->Id != _Table.CampaignId || facts->Package != MCFanCampaign::InPlayId())
        {
            return dropped();
        }

        // (One the disk didn't take is tried again on the way back, which says it and tells the host.)
        KeepHosts(facts->Id, save);
        _WinSave.assign(save.begin(), save.end());
        SDL_Log("Co-op: the host's save of campaign %s kept at the results, serial %u", facts->Id.c_str(),
                facts->Serial);
        return true;
    }

    // Port-only (Redux HD): the one held, read already: every seat and opening is as it says.
    if (Campaign.Id != _Table.CampaignId || _HostsSaveReadIn.lock() != GlobalLog() ||
        !std::ranges::equal(_HostsSave, save))
    {
        // (Checked whole as it's read, once: it came with each player who sat down.)
        std::expected<MCCoopCampaign, std::string> read = MCCoopCampaign::FromImage(save);

        if (!read.has_value() || read->Id != _Table.CampaignId)
        {
            return dropped();
        }

        if (!TakeCampaign(std::move(*read), save))
        {
            return false;
        }

        _HostsSave.assign(save.begin(), save.end());
        _HostsSaveReadIn = OwnSeatIn.has_value() ? nullptr : GlobalLog();
    }

    SeatAsTold();
    SDL_Log("Co-op: the host's save of campaign %s taken, serial %u", Campaign.Id.c_str(), Campaign.Serial);
    KeepHosts(Campaign.Id, save, Campaign.Serial);
    return true;
}

void MCCoopSession::KeepHosts(std::string_view id, std::span<const uint8_t> save, std::optional<uint32_t> taken)
{
    TendKeeping();

    // The room's first save from the host judges the copy kept: one that isn't it, nor the last this game took from this
    // host (or from the one before it, where this host's save is a later one; one held back already stays so, as this
    // host's saves pass its serial without it), may have been played on apart, whatever its serial (which counts saves:
    // a campaign further on may have had fewer than one replayed and shopped in), so it's taken as this game's own line
    // and backed up.
    if (!_LineJudged)
    {
        // (Read once the copies asked for are written: the line is this thread's then.)
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(id);
        const auto serial = [](std::span<const uint8_t> copy)
        {
            return MCCoopCampaign::Facts(copy)
                .transform([](const MCCoopCopy& facts) { return facts.Serial; })
                .value_or(0);
        };

        const auto isHosts = [this, &serial, save](std::span<const uint8_t> copy)
        {
            return std::ranges::equal(copy, _Line->Kept) &&
                   (_Line->From == _Table.HostKey || (!_Line->Own && MCSerialBefore(serial(copy), serial(save))));
        };

        _Line->Own = kept.has_value() && !std::ranges::equal(*kept, save) && !isHosts(*kept);
        _LineJudged = true;

        if (_Line->Own)
        {
            SDL_Log("Co-op: this game's copy of campaign %s (serial %u) isn't the host's (serial %u): the room plays "
                    "the host's, this copy backed up before the host's takes its place",
                    std::string(id).c_str(), serial(*kept), serial(save));
        }
    }

    // Before the planning, this game's own line stays as it is: a player who leaves the room keeps theirs. Held back on
    // purpose, so nothing to say.
    if (!_Played && _Line->Own)
    {
        if (taken.has_value())
        {
            SendSaveTaken(*taken, MCCoopCopyKept::KeptOrHeldBack);
        }

        return;
    }

    // A refusal or a disk that didn't take it (logged): the session goes on with the save it holds, and the next save is
    // tried as this one was, a backup not written with it. (Written in place of one still waiting, whose serial the host
    // may wait to hear of.)
    const uint64_t write = MCCoopCampaign::KeepLater(id, {save.begin(), save.end()},
                                                     {.Hosts = _Played, .Line = _Line, .From = _Table.HostKey});
    _Keeping = MCKeeping{.Write = write, .Taken = taken.has_value() || !_Keeping.has_value() ? taken : _Keeping->Taken};
}

void MCCoopSession::NoteNotKept()
{
    _NotSavedUntold = _NotSavedUntold || !_CopyNotKept;
    _CopyNotKept = true;
    NoteUnwritten();
}

void MCCoopSession::TendKeeping()
{
    const std::optional<MCCoopKept> kept =
        _Keeping.has_value() ? MCCoopCampaign::KeptLater(_Keeping->Write) : std::nullopt;

    if (!kept.has_value())
    {
        return;
    }

    const std::optional<uint32_t> taken = std::exchange(_Keeping, std::nullopt)->Taken;
    const bool written = *kept == MCCoopKept::Kept || *kept == MCCoopKept::NotNewer;

    if (written)
    {
        _NotSavedUntold = false;
        _CopyNotKept = false;
        _SaveUnkept = _SaveUnkept && !Hosting;
    }
    else
    {
        NoteNotKept();
    }

    if (taken.has_value())
    {
        SendSaveTaken(*taken, written ? MCCoopCopyKept::KeptOrHeldBack : MCCoopCopyKept::NotKept);
    }
}

void MCCoopSession::ForgetStatesAsked()
{
    _StatesAsked.clear();
    _AnswersAsked.clear();
}

void MCCoopSession::OweNoWord()
{
    if (_Keeping.has_value())
    {
        _Keeping->Taken.reset();
    }
}

void MCCoopSession::SendSaveTaken(uint32_t serial, MCCoopCopyKept copy)
{
    SendWord({.Op = MCCoopOp::SaveTaken, .Name = std::to_string(serial), .Value = static_cast<int16_t>(copy)});
}

void MCCoopSession::SendWord(MCCoopOrder word)
{
    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr && game->SessionManager != nullptr)
    {
        // Its Number counts for nothing, but none is 0 on the wire.
        word.Number = 1;
        game->SendCoopOrder(word);
    }
}

void MCCoopSession::SeatAsTold()
{
    if (Campaign.Id != _Table.CampaignId)
    {
        return;
    }

    for (size_t seat = 0; seat < std::min(Campaign.Seats.size(), _Table.Rows.size()); seat++)
    {
        Campaign.Seats[seat].Present = _Table.Rows[seat].Present;
        Campaign.Seats[seat].Player = _Table.Rows[seat].Player;
    }

    Reweigh();
}

void MCCoopSession::TakeSeatTable(const MCCoopSeatTable& table)
{
    ForgetRoomLeft();
    const MCOptionalRef<MCCoopSession> current = Make(false);

    if (!current.has_value() || current->get().Hosting)
    {
        SDL_Log("Co-op: a seat table dropped: this game hosts its own campaign");
        return;
    }

    MCCoopSession& session = *current;

    // Port-only (the workspace's SPEC-coop.md, "Hosting"): the campaign's data under it, a fan campaign's package laid or
    // taken off, before its saves are looked for (they're in the package's own folder). One this game can't play as the
    // host does isn't taken: the room's file check, which follows, says so to both players.
    if (table.Package != MCCoopPackages::InPlay())
    {
        if (session.OwnSeatIn.has_value() || (table.Package.has_value() && MCCoopPackages::Lacking(*table.Package)))
        {
            SDL_Log("Co-op: a seat table of campaign %s dropped: this game doesn't play its data (%s)",
                    table.CampaignId.c_str(), table.Package.has_value() ? table.Package->Id.c_str() : "the game's own");
            return;
        }

        session.SaveIfDue(true);

        if (!MCCoopPackages::Lay(table.Package.transform([](const MCCoopPackage& package) { return package.Id; })))
        {
            return;
        }
    }

    // Another campaign hosted: what was held of the last one goes.
    if (table.CampaignId != session._Table.CampaignId && !session.OwnSeatIn.has_value())
    {
        session.Campaign = {};
        session.HoldImages({});
        session.Drops.clear();
        session.Fielded.clear();
        session._AskedIn.clear();
        session._CopyNotKept = false;
        session._UnwrittenSince.reset();
        session.ForgetStatesAsked();
    }

    session._Table = table;
    session.SeatAsTold();
    const uint32_t me = OwnId();
    const bool seated =
        std::ranges::any_of(table.Rows, [me](const MCCoopSeatRow& row) { return row.Present && row.Player == me; });

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Seats and the save"): asked once a room (its campaign, nonce
    // and host: an ask answering the last room's table, which its host drops, is made again for the next); a room whose
    // host this game can't trust is asked nothing. A new room, outside a planning, keeps the host's saves only as
    // KeepHosts says, its copy kept judged anew.
    const std::string room = std::format("{} {} {}", table.CampaignId, table.Nonce, table.HostKey);

    if (room != session._KeepingIn && !session.OwnSeatIn.has_value())
    {
        session._KeepingIn = room;
        session._Played = false;
        session._LineJudged = false;

        session.OweNoWord();

        // Port fix (Redux HD): the save held is kept if it's this room's own: a next mission's room opens at the save the
        // last one ended with, and its host may leave before sending it again (TakeOverRoom).
        if (const std::expected<MCCoopCopy, std::string> held = MCCoopCampaign::Facts(session._HostsSave);
            !held.has_value() || held->Id != table.CampaignId || held->Serial != table.Serial)
        {
            session._HostsSave.clear();
        }

        // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): the campaign's save is the one before the win
        // still.
        if (const MCOptionalRef<MCLogChat> chat = MenusChat();
            std::exchange(session._WinUnheard, std::nullopt) == std::optional(table.Serial) &&
            table.CampaignId == session.Campaign.Id && chat.has_value())
        {
            chat->get().AddLine(HostNotSavedText);
        }
    }

    // Port-only (the workspace's SPEC-coop.md, "Leaving"): a host seated in the save the room's last host gave this game
    // is the room's, whatever line of the campaign this game's own copy is.
    const bool hostKnown = session.Campaign.Id == table.CampaignId && MCCoopTableSigned(table) &&
                           std::ranges::contains(session.Campaign.Seats, table.HostKey, &MCCoopSeat::Key);

    // (Its copy read only to judge a host it doesn't know: a table comes with each change of the room.)
    const auto asksIn = [&table]
    {
        const std::expected<std::vector<uint8_t>, std::string> kept = MCCoopCampaign::ReadCopy(table.CampaignId);
        return MCCoopAsksIn(table, kept.has_value() ? std::span<const uint8_t>(*kept) : std::span<const uint8_t>());
    };

    // (Port fix: and once more as each player it joins the room as: a guest back after its host's RESTART was called off
    // never asked again, and nobody could start.)
    const std::string asked = std::format("{} {}", room, me);

    if (!seated && session._AskedIn != asked && !hostKnown && !asksIn())
    {
        session._AskedIn = asked;
        SDL_Log("Co-op: no seat asked in campaign %s: %s", table.CampaignId.c_str(),
                MCCoopTableSigned(table) ? "its room's host holds no seat in this game's copy"
                                         : "its room's host didn't sign it");
    }

    if (!seated && session._AskedIn != asked)
    {
        session._AskedIn = asked;
        const MCCoopSeatAsk ask = MCCoopSignedAsk(table, MCCoopSeatSecret(), OwnName(), me);
        SDL_Log("Co-op: this game asks for a seat in campaign %s (its key %.*s...)", table.CampaignId.c_str(),
                static_cast<int>(LoggedKey), ask.Key.c_str());
        MultiPlayer()->SendCoopSeat(ask);
    }
}

void MCCoopSession::TakeSaveTaken(uint32_t from, std::string_view serial, int16_t copy)
{
    const auto guest = _Guests.find(from);

    // Only the save last sent it: one before it was overtaken on its way.
    if (guest == _Guests.end() || !guest->second.Serial.has_value() || serial != std::to_string(*guest->second.Serial))
    {
        SDL_Log("Co-op: player %u took a save of campaign %s that isn't the last sent it", from, Campaign.Id.c_str());
        return;
    }

    guest->second.Taken = guest->second.Serial;
    guest->second.NotKept = copy != static_cast<int16_t>(MCCoopCopyKept::KeptOrHeldBack);
    SDL_Log("Co-op: player %u has taken campaign %s's save, serial %u%s", from, Campaign.Id.c_str(),
            *guest->second.Serial, guest->second.NotKept ? ", but not kept: its disk didn't take its copy" : "");
    CheckRoom();
}

void MCCoopSession::TakeOrder(uint32_t from, const MCCoopOrder& order)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting)
    {
        SDL_Log("Co-op: player %u's order %u dropped: this game hosts no co-op campaign", from, order.Number);
        return;
    }

    MCCoopSession& session = *current;

    if (order.Op == MCCoopOp::SaveTaken)
    {
        session.TakeSaveTaken(from, order.Name, order.Value);
        return;
    }

    if (order.Op == MCCoopOp::StateWanted)
    {
        session.SendWhole(from, order.Index);
        return;
    }

    session.DoOrder(from, order);
}

void MCCoopSession::SendWhole(uint32_t from, int32_t seat)
{
    if (!Campaign.SeatOf(from).has_value() || seat < 0 || std::cmp_greater_equal(seat, _SeatImages.size()))
    {
        SDL_Log("Co-op: player %u's ask for seat %d's state dropped: it has no seat in campaign %s, or there's no such "
                "seat",
                from, seat, Campaign.Id.c_str());
        return;
    }

    SDL_Log("Co-op: player %u couldn't make seat %d's state of its change: sent whole", from, seat);
    SendSeatState(static_cast<size_t>(seat), 0, MCCoopAnswer::None, MCSentAs::Whole);
}

void MCCoopSession::DoOrder(uint32_t from, const MCCoopOrder& order)
{
    const std::optional<size_t> seat = Campaign.SeatOf(from);

    if (!seat.has_value() || *seat >= _SeatImages.size())
    {
        SDL_Log("Co-op: player %u's order %u dropped: it has no seat in campaign %s", from, order.Number,
                Campaign.Id.c_str());
        return;
    }

    // Between missions alone (the campaign's shop in the logistics): the seat put in, single player's logistics on it.
    if (!OwnSeatIn.has_value())
    {
        SDL_Log("Co-op: player %u's order %u (seat %zu) refused: the planning hasn't begun", from, order.Number, *seat);
        SendSeatState(*seat, order.Number, MCCoopAnswer::Refused);
        return;
    }

    // Made on a seat its player has since been moved from: its numbers are that seat's.
    if (order.Seat != *seat)
    {
        SDL_Log("Co-op: player %u's order %u refused: made on seat %u, and its player sits in seat %zu", from,
                order.Number, order.Seat, *seat);
        SendSeatState(*seat, order.Number, MCCoopAnswer::Refused);
        return;
    }

    if (MCIsComStarOp(order.Op) && !TradesHere())
    {
        SDL_Log("Co-op: player %u's order %u (seat %zu) refused: a game in the room has no trades", from, order.Number,
                *seat);
        SendSeatState(*seat, order.Number, MCCoopAnswer::Refused);
        return;
    }

    // Port-only: a change of the host's own not yet sent (MCPlanningActions::Tend sends it at most every quarter
    // second) goes first, in a save of its own. Saved with this order instead, the shop it changed reached the guests
    // in this seat's state, before the host's seat did. (Under the host's hand too: this order's save has it.)
    MCPlanningActions::SendOwnSeat(true);

    MCCoopAnswer answer = MCCoopAnswer::Refused;
    const uint32_t next = NextNumber(*seat);

    {
        const MCCoopSeatInUse inUse(Campaign.Seats[*seat].Company);
        answer = MCCoopOrders::Apply(order);
    }

    // The campaign's newest state from now on (a newer serial), written to the disk later (SaveIfDue): the seat stays as
    // the order left it, what its save leaves out sent with it. A refused purchase's too: the numbers it used up are in
    // the seat's save, which every guest's is to be byte for byte.
    if ((answer == MCCoopAnswer::Done || NextNumber(*seat) != next) && !HoldChange(*seat))
    {
        answer = MCCoopAnswer::Refused;
    }

    const std::string_view words = AnswerWords(answer);
    SDL_Log("Co-op: player %u's order %u (operation %u on %d, %d, x%d, place %u, setting %d) on seat %zu: %.*s", from,
            order.Number, static_cast<uint32_t>(order.Op), order.Index, order.Other, order.Count,
            static_cast<uint32_t>(order.Place), order.Value, *seat, static_cast<int>(words.size()), words.data());

    if (order.Unit != 0 || order.First != 0)
    {
        SDL_Log("Co-op: order %u's numbers: its thing %u, its other %u, from %u; the seat's next %u", order.Number,
                order.Unit, order.OtherUnit, order.First, NextNumber(*seat));
    }

    SendSeatState(*seat, order.Number, answer);
    DropOffersOf(*seat);
    // (The shop the host's screens show is the one the order bought from.)
    MCPlanningActions::ChangedElsewhere();
    MCDeploy::Changed();
}

namespace
{
    /// <summary>The most answers held behind a guest's held seat state (each an order this game sent).</summary>
    constexpr size_t MostHeldAnswers = 256;
}

MCOptionalRef<MCCoopSession> MCCoopSession::AsGuest()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Hosting)
    {
        SDL_Log("Co-op: a seat's state dropped: this game holds no copy of the host's campaign");
        return std::nullopt;
    }

    return current;
}

std::optional<MCCoopSession::MCToldState> MCCoopSession::PutTogether(MCCoopAssembly& pieces, MCCoopImagePiece piece)
{
    MCToldState told;

    switch (pieces.Take(std::move(piece), told.State, told.Head))
    {
        case MCCoopAssembly::MCTaken::More:
            return std::nullopt;
        case MCCoopAssembly::MCTaken::OutOfOrder:
        {
            SDL_Log("Co-op: a piece of a seat's state out of order; the state is dropped");
            return std::nullopt;
        }
        case MCCoopAssembly::MCTaken::Whole:
            break;
    }

    return told;
}

void MCCoopSession::TakeSeatStatePiece(MCCoopImagePiece piece)
{
    const MCOptionalRef<MCCoopSession> current = AsGuest();

    if (!current.has_value())
    {
        return;
    }

    MCCoopSession& session = *current;
    std::optional<MCToldState> told = PutTogether(session._SeatPieces, std::move(piece));

    if (!told.has_value() || !session.HoldsSeatOf(told->Head))
    {
        return;
    }

    session._States.Hold(told->Head.Seat, told->State);

    // The one asked for: with it, the answers of the changes dropped since.
    if (session._StatesAsked.erase(told->Head.Seat) != 0 && session.OwnSeat() == told->Head.Seat)
    {
        told->Answers = std::exchange(session._AnswersAsked, {});
    }

    session.TakeSeatState(std::move(*told));
}

void MCCoopSession::TakeSeatChangePiece(MCCoopImagePiece piece)
{
    const MCOptionalRef<MCCoopSession> current = AsGuest();

    if (!current.has_value())
    {
        return;
    }

    MCCoopSession& session = *current;
    std::optional<MCToldState> told = PutTogether(session._ChangePieces, std::move(piece));

    if (told.has_value() && session.HoldsSeatOf(told->Head))
    {
        session.TakeSeatChange(std::move(*told));
    }
}

void MCCoopSession::TakeSeatChange(MCToldState told)
{
    const size_t seat = told.Head.Seat;

    // (Its state asked for whole already: what came since is in it.)
    if (!_StatesAsked.contains(seat))
    {
        const std::optional<MCCoopSeatChange> change = MCReadCoopChange(told.State);
        std::expected<std::vector<uint8_t>, std::string> state =
            change.has_value() ? _States.Take(seat, *change) : std::unexpected(std::string("it's malformed"));

        if (state.has_value())
        {
            told.State = std::move(*state);
            told.Weighed = true;
            told.Lightest = change->Lightest;
            TakeSeatState(std::move(told));
            return;
        }

        SDL_Log("Co-op: seat %zu's change (serial %u) not taken: %s; its state asked for whole", seat, told.Head.Serial,
                state.error().c_str());
        // What this game holds is of one moment of the host's until then: written now, or a host gone before the seat
        // comes would take every change since the last write with it.
        SaveIfDue(true);
        _StatesAsked.insert(seat);
        SendWord({.Op = MCCoopOp::StateWanted, .Index = static_cast<int16_t>(seat)});
    }

    if (OwnSeat() == seat && told.Head.Order != 0 && _AnswersAsked.size() < MostHeldAnswers)
    {
        _AnswersAsked.emplace_back(told.Head.Order, told.Head.Answer);
    }
}

bool MCCoopSession::HoldsStateOf(size_t seat) const
{
    return std::ranges::any_of(_HeldSeatStates, [seat](const MCToldState& held) { return held.Head.Seat == seat; });
}

bool MCCoopSession::HoldsEverySeat() const
{
    return _StatesAsked.empty();
}

void MCCoopSession::TakeHeldSeatStates(bool launch)
{
    for (MCToldState& held : std::exchange(_HeldSeatStates, {}))
    {
        TakeSeatState(std::move(held), !launch);
    }

    // (Left once this game's seat is another by now: no own state took them.)
    if (!_HeldAnswers.empty())
    {
        MCPlanningActions::Reconcile(std::exchange(_HeldAnswers, {}), false);
    }
}

void MCCoopSession::TakeAnswers(const MCCoopImageHead& head, bool replaced)
{
    std::vector<std::pair<uint16_t, MCCoopAnswer>> answers = std::exchange(_HeldAnswers, {});

    if (head.Order != 0 && OwnSeat() == head.Seat)
    {
        answers.emplace_back(head.Order, head.Answer);
        const std::string_view words = AnswerWords(head.Answer);
        SDL_Log("Co-op: order %u answered: %.*s", head.Order, static_cast<int>(words.size()), words.data());
    }

    // (The last may be an earlier state's, dropped or replaced: one sent whole again answers no order of its own.)
    if (!answers.empty() && OwnSeat() == head.Seat)
    {
        LastAnswer = answers.back().second;

        // Port-only: one whose state couldn't be read is waited for still: this seat may hold what the host refused,
        // and READY may not take it for the host's. The next order's state puts it right.
        if (replaced || OwnSeatIn != head.Seat)
        {
            OrdersAnswered = answers.back().first;
        }
    }

    MCPlanningActions::Reconcile(answers, replaced);
}

bool MCCoopSession::HoldsSeatOf(const MCCoopImageHead& head) const
{
    if (head.CampaignId != Campaign.Id || head.Seat >= Campaign.Seats.size() || head.Seat >= _SeatImages.size())
    {
        SDL_Log("Co-op: seat %u's state dropped: not of campaign %s as this game holds it", head.Seat,
                Campaign.Id.c_str());
        return false;
    }

    return true;
}

void MCCoopSession::TakeSeatState(MCToldState told, bool mayWait)
{
    if (!HoldsSeatOf(told.Head))
    {
        return;
    }

    const MCCoopImageHead head = told.Head;
    const bool own = OwnSeatIn == head.Seat;
    const bool holding = mayWait && OwnSeatIn.has_value() && MCPlanningActions::Holding();
    const auto held =
        std::ranges::find(_HeldSeatStates, head.Seat, [](const MCToldState& state) { return state.Head.Seat; });

    // Port-only (the user's, 9 Dec): never under the player's hand; taken once the screen holds nothing. Every seat's
    // (the release 16 review): each image holds the shop, and another seat's taken while this game's own waited left
    // the own one, taken after it, to put an older shop and serial back.
    // Each seat's newest kept whole, at the back; one it replaces leaves only its answer (a host can't grow what's
    // held: a state a seat at most).
    if (holding && held != _HeldSeatStates.end())
    {
        if (own && held->Head.Order != 0 && _HeldAnswers.size() < MostHeldAnswers)
        {
            _HeldAnswers.emplace_back(held->Head.Order, held->Head.Answer);
        }

        _HeldSeatStates.erase(held);
    }

    std::ranges::move(std::exchange(told.Answers, {}), std::back_inserter(_HeldAnswers));

    if (holding)
    {
        // (The host's already, so this game's save's: HeldSave.)
        if (!own)
        {
            told.Read = MCReadCoopState(told.State);

            if (told.Read.has_value() && MCCoopImageRefusal(told.Read->Image).has_value())
            {
                told.Read.reset();
            }
        }

        _HeldSeatStates.push_back(std::move(told));
        NoteUnwritten();
        return;
    }

    const bool between = own && mayWait && TakeStateBetween(head, told.State);

    if (between || (own ? TakeStateAsHeld(head, told.State) : TakeStateUnread(told)))
    {
        Revision = head.Revision;

        if (own)
        {
            TakeAnswers(head, !between);
        }

        FollowSerial(head.Serial);
        MCDeploy::Changed();
        Reweigh();
        return;
    }

    std::expected<MCSeatRead, std::string> read = ReadSeatState(told.State, head.Next);

    if (!read.has_value())
    {
        SDL_Log("Co-op: seat %u's state from the host refused: %s", head.Seat, read.error().c_str());

        // Its order's answer said all the same (nothing replaced, so nothing done again): this game's view stays its own.
        if (own)
        {
            TakeAnswers(head, false);
        }

        return;
    }

    HoldState(head.Seat, std::move(read->State));
    _Unread.erase(head.Seat);
    Revision = head.Revision;

    if (own)
    {
        _ShopReadAnew = false;
        // Port-only (the user's, 9 Dec: "show it now"): this game's orders still out shown again on its seat as replaced,
        // before its drop goes back: a unit one of them put in the force was missing till then, and the drop was emptied.
        ReplaceOwnSeat(std::move(read->Company), [this, &head] { TakeAnswers(head, true); });
    }
    else
    {
        Campaign.Seats[head.Seat].Company = std::move(read->Company);

        // (Its seat's, not in the logistics: no planning to show it in.)
        if (OwnSeat() == head.Seat)
        {
            TakeAnswers(head, false);
        }
    }

    FollowSerial(head.Serial);
    MCDeploy::Changed();
    Reweigh();
}

void MCCoopSession::HoldState(size_t seat, MCCoopSeatState state)
{
    ++_Trades.Changes;

    if (state.Image != _SeatImages[seat])
    {
        NoteUnwritten();
        _HostsSaveReadIn.reset();
    }

    if (std::expected<std::vector<uint8_t>, std::string> shop = MCCoopShopOf(state.Image); shop.has_value())
    {
        HoldShop(std::move(*shop));
    }

    _SeatUnsaved.resize(Campaign.Seats.size());
    _SeatUnsaved[seat] = std::move(state.Unsaved);
    _SeatImages[seat] = std::move(state.Image);
    _Newer.Seats.erase(seat);
}

bool MCCoopSession::TakeStateUnread(const MCToldState& told)
{
    const size_t seat = told.Head.Seat;
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    std::optional<MCCoopSeatState> state = MCReadCoopState(told.State);

    if (!told.Weighed || OwnSeat() == seat || logistics == nullptr || !state.has_value() ||
        MCCoopImageRefusal(state->Image).has_value())
    {
        return false;
    }

    const std::expected<std::vector<uint8_t>, std::string> shop = MCCoopShopOf(state->Image);

    if (!shop.has_value())
    {
        return false;
    }

    // The shop its order bought from, or sold to: this game's screens show the same. (The last held: with none told
    // since the images held were even, any one's.)
    if (_Newer.Shop.empty() ? shop != MCCoopShopOf(_SeatImages[seat]) : *shop != _Newer.Shop)
    {
        if (logistics->ReadShopOf("a co-op seat", state->Image) != 0)
        {
            return false;
        }

        // (Without what this game's orders still out bought of it, which its next answer shows again: TakeStateBetween.)
        _ShopReadAnew = _ShopReadAnew || MCPlanningActions::Waiting();
        MCPlanningActions::ChangedElsewhere();
    }

    HoldState(seat, std::move(*state));
    RaiseNextNumber(seat, told.Head.Next);
    _Unread.insert_or_assign(seat, told.Lightest);
    return true;
}

bool MCCoopSession::EvenShops()
{
    if (_Newer.Shop.empty())
    {
        return true;
    }

    MCCoopImages images{.Seats = std::move(_SeatImages), .Openings = std::move(_OpeningImages)};
    const bool taken = _Newer.PutIn(images);
    _SeatImages = std::move(images.Seats);
    _OpeningImages = std::move(images.Openings);

    if (taken)
    {
        _Newer = {};
    }

    return taken;
}

void MCCoopSession::ReadSeats()
{
    if (_Unread.empty())
    {
        return;
    }

    // (Each read puts its image's shop in the logistics: the newest, in every one.)
    static_cast<void>(EvenShops());

    for (const size_t seat : std::views::keys(std::exchange(_Unread, {})))
    {
        if (std::optional<MCCoopCompany> company = SeatAsSaved(seat); company.has_value())
        {
            Campaign.Seats[seat].Company = std::move(*company);
        }
    }
}

std::expected<std::vector<uint8_t>, std::string> MCCoopSession::HeldSave()
{
    if (!EvenShops())
    {
        return std::unexpected("its last changes aren't in its images");
    }

    MCCoopImages images{.Seats = _SeatImages, .Openings = _OpeningImages};
    uint32_t serial = Campaign.Serial;
    MCCoopNewer newer;

    // Each state its busy screen holds back, in the order they came: the last's shop is the newest.
    for (const MCToldState& held : _HeldSeatStates)
    {
        std::optional<MCCoopSeatState> state = MCReadCoopState(held.State);

        if (!state.has_value() || held.Head.Seat >= images.Seats.size() || MCCoopImageRefusal(state->Image).has_value())
        {
            continue;
        }

        if (std::expected<std::vector<uint8_t>, std::string> its = MCCoopShopOf(state->Image); its.has_value())
        {
            newer.Shop = std::move(*its);
        }

        images.Seats[held.Head.Seat] = std::move(state->Image);
        serial = MCSerialBefore(serial, held.Head.Serial) ? held.Head.Serial : serial;
    }

    if (!newer.Shop.empty())
    {
        newer.OpeningShops = OpeningShops(newer.Shop);

        if (!newer.PutIn(images))
        {
            return std::unexpected("a state held back isn't in its images");
        }
    }

    MCCoopHeader header = Campaign.Header();
    header.Serial = serial;
    return header.SaveOf(images);
}

bool MCCoopSession::TakeStateAsHeld(const MCCoopImageHead& head, std::span<const uint8_t> state)
{
    if (_SeatLogistics.expired() || !MCPlanningActions::AnswersAll(head.Order))
    {
        return false;
    }

    std::optional<MCCoopSeatState> read = MCReadCoopState(state);

    if (!read.has_value())
    {
        return false;
    }

    {
        const MCOwnSeatOut out(*this);
        MCCoopCompany& company = Campaign.Seats[head.Seat].Company;

        if (const std::expected<std::vector<uint8_t>, std::string> held = company.Image();
            !held.has_value() || *held != read->Image)
        {
            return false;
        }

        read->Unsaved.GiveTo(company);
    }

    _ShopReadAnew = false;
    HoldState(head.Seat, std::move(*read));
    RaiseNextNumber(head.Seat, head.Next);
    return true;
}

bool MCCoopSession::TakeStateBetween(const MCCoopImageHead& head, std::span<const uint8_t> state)
{
    const auto done = [](const std::pair<uint16_t, MCCoopAnswer>& answer)
    { return answer.second == MCCoopAnswer::Done; };

    if (_SeatLogistics.expired() || _ShopReadAnew || head.Answer != MCCoopAnswer::Done ||
        !std::ranges::all_of(_HeldAnswers, done) || !MCPlanningActions::MoreAfter(head.Order))
    {
        return false;
    }

    std::optional<MCCoopSeatState> read = MCReadCoopState(state);

    if (!read.has_value() || MCCoopImageRefusal(read->Image).has_value())
    {
        return false;
    }

    HoldState(head.Seat, std::move(*read));
    RaiseNextNumber(head.Seat, head.Next);
    return true;
}

std::expected<MCCoopSession::MCSeatRead, std::string> MCCoopSession::ReadSeatState(std::span<const uint8_t> state,
                                                                                   uint32_t next)
{
    std::optional<MCCoopSeatState> read = MCReadCoopState(state);

    if (!read.has_value())
    {
        return std::unexpected(std::string("cut short, or no save in it"));
    }

    std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(read->Image, {}, next);

    if (!company.has_value())
    {
        return std::unexpected(std::move(company.error()));
    }

    read->Unsaved.GiveTo(*company);
    return MCSeatRead{.Company = std::move(*company), .State = std::move(*read)};
}

void MCCoopSession::ReplaceOwnSeat(MCCoopCompany company, const std::function<void()>& replaced)
{
    const std::shared_ptr<MCLogistics> logistics = _SeatLogistics.lock();
    const size_t seat = *OwnSeatIn;

    if (logistics == nullptr)
    {
        Campaign.Seats[seat].Company = std::move(company);
        OwnSeatIn.reset();

        if (replaced)
        {
            replaced();
        }

        return;
    }

    // The drop is this game's own (not the campaign's save): its units kept by name and pilot, and put back in their
    // slots once the seat is the host's (MCDeploy's RETRY's, which co-op has none of). Each unit put back is told to
    // the other games again at its place in the new force (MCLogistics::SendAddMechMessage), and each place left empty.
    const MCCoopDrop before = logistics->DeploySlots;
    MCDeploy::Keep(logistics->CurrentMission);
    Campaign.Seats[seat].Company.SwapWith(*logistics);
    Campaign.Seats[seat].Company = std::move(company);
    Campaign.Seats[seat].Company.SwapWith(*logistics);

    if (replaced)
    {
        replaced();
    }

    MCDeploy::PutBackKept();
    TellEmptied(*logistics, before);
}

std::optional<MCCoopCompany> MCCoopSession::SeatAsSaved(size_t seat)
{
    if (seat >= Campaign.Seats.size() || seat >= _SeatImages.size())
    {
        return std::nullopt;
    }

    // (Its next number the one it's at: what a purchase refused or not saved used up stays used up.)
    std::expected<MCCoopCompany, std::string> company =
        MCCoopCompany::FromImage(SeatImages()[seat], {}, NextNumber(seat));

    if (!company.has_value())
    {
        SDL_Log("Co-op: seat %zu of campaign %s wasn't read back from its image: %s", seat, Campaign.Id.c_str(),
                company.error().c_str());
        return std::nullopt;
    }

    if (seat < _SeatUnsaved.size())
    {
        _SeatUnsaved[seat].GiveTo(*company);
    }

    return std::move(*company);
}

void MCCoopSession::ReadSeatBack(size_t seat)
{
    std::optional<MCCoopCompany> company = SeatAsSaved(seat);

    if (company.has_value() && OwnSeatIn == seat)
    {
        ReplaceOwnSeat(std::move(*company));
    }
    else if (company.has_value())
    {
        Campaign.Seats[seat].Company = std::move(*company);
    }
}

void MCCoopSession::OwnSeatChanged()
{
    // (The seat in the planning: the session, and this game's number in it, may have been left already.)
    if (const std::optional<size_t> own = OwnSeatIn.has_value() ? OwnSeatIn : OwnSeat(); Hosting && own.has_value())
    {
        SeatChanged(*own);
    }
}

void MCCoopSession::SeatChanged(size_t seat)
{
    if (!Hosting || seat >= Campaign.Seats.size())
    {
        SDL_Log("Co-op: seat %zu of campaign %s changed on a game that doesn't host it (or no such seat)", seat,
                Campaign.Id.c_str());
        return;
    }

    // The campaign's newest state from now on (a newer serial), written to the disk later (SaveIfDue), and sent: the seat
    // stays as it is.
    if (HoldChange(seat))
    {
        SendSeatState(seat, 0, MCCoopAnswer::None);
    }

    if (OwnSeatIn != seat)
    {
        MCPlanningActions::ChangedElsewhere();
    }

    MCDeploy::Changed();
}

namespace
{
    /// <summary>The part of <paramref name="parts"/> with co-op seat number <paramref name="number"/>; null for none.</summary>
    template <typename T>
    std::shared_ptr<const T> NumberedIn(const std::vector<std::shared_ptr<T>>& parts, uint32_t number)
    {
        const auto found = std::ranges::find(parts, number, [](const auto& part) { return part->SeatNumber; });
        return found != parts.end() ? *found : nullptr;
    }
}

uint64_t MCCoopSession::SeatsToldAt() const
{
    const uint32_t revision = _HeldSeatStates.empty() ? Revision : _HeldSeatStates.back().Head.Revision;
    return uint64_t{_SavesHeld} << std::numeric_limits<uint32_t>::digits | revision;
}

std::optional<size_t> MCCoopSession::OtherSeatOf(uint32_t from) const
{
    const std::optional<size_t> seat = Campaign.SeatOf(from);
    // This game's own seat is in use by its screens, not in its company.
    return seat != OwnSeatIn ? seat : std::nullopt;
}

MCCoopSeatUnit MCCoopSession::SeatUnit(uint32_t from, bool mech, uint32_t number, uint8_t pilotNameIndex,
                                       std::span<const uint8_t> known)
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::optional<size_t> seat = current.has_value() ? current->get().OtherSeatOf(from) : std::nullopt;

    if (!seat.has_value())
    {
        return {};
    }

    const MCCoopSession& session = *current;
    MCCoopSeatUnit unit;
    // (A message says the low byte of its pilot's name index: another's is a pilot changed since.)
    const auto board = [&unit, pilotNameIndex](const std::shared_ptr<const MCLogWarrior>& pilot)
    {
        if (pilot != nullptr && static_cast<uint8_t>(pilot->NameIndex) == pilotNameIndex)
        {
            unit.Pilot = pilot;
        }
    };

    if (session.Hosting || *seat >= session._SeatImages.size() || session._SeatImages[*seat].empty())
    {
        // The host's seats are as its players' orders leave them.
        const MCCoopCompany& company = session.Campaign.Seats[*seat].Company;

        if (!mech)
        {
            unit.Vehicle =
                company.ForceVehicleList != nullptr ? NumberedIn(company.ForceVehicleList->Vehicles, number) : nullptr;
        }
        else if (company.ForceMechList != nullptr && company.AssignedWarriorList != nullptr)
        {
            unit.Mech = NumberedIn(company.ForceMechList->Mechs, number);
            std::shared_ptr<MCLogWarrior> pilot;

            if (unit.Mech != nullptr && unit.Mech->PilotIndex >= 0 &&
                company.AssignedWarriorList->GetWarriorInfo(unit.Mech->PilotIndex, pilot) == 0)
            {
                board(pilot);
            }
        }

        return unit;
    }

    // The newest told: one behind the player's busy screen (TakeSeatState), else the one held.
    const auto held =
        std::ranges::find(session._HeldSeatStates, *seat, [](const MCToldState& state) { return state.Head.Seat; });
    const bool waiting = held != session._HeldSeatStates.end() && held->Read.has_value();
    const auto giveUnsaved = [&](auto& part)
    {
        if (waiting || *seat < session._SeatUnsaved.size())
        {
            (waiting ? held->Read->Unsaved : session._SeatUnsaved[*seat]).GiveTo(part);
        }
    };

    std::optional<MCLogistics::MCSavedUnit> read = MCLogistics::ReadSavedUnit(
        "a co-op seat", waiting ? held->Read->Image : session._SeatImages[*seat], mech, number, known);

    // (None without an engine, as MCCoopCompany::FromImage takes none.)
    if (!read.has_value() || (read->Mech != nullptr && MCMechBay::EngineOf(*read->Mech) == nullptr))
    {
        return unit;
    }

    unit.Same = read->Mech == nullptr && read->Vehicle == nullptr;
    unit.Record = std::move(read->Record);

    if (read->Vehicle != nullptr)
    {
        giveUnsaved(*read->Vehicle);
        unit.Vehicle = read->Vehicle;
    }

    if (read->Mech != nullptr)
    {
        MCCoopCopiesInFileOrder(*read->Mech);
        giveUnsaved(*read->Mech);
        unit.Mech = read->Mech;
        board(read->Pilot);
    }

    return unit;
}

void MCCoopSession::TakeDropPlaced(uint32_t from, size_t lance, size_t place, bool mech, uint32_t number)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Campaign.Id.empty())
    {
        SDL_Log("Co-op: player %u's drop (lance %zu, place %zu) dropped: this game holds no co-op campaign", from,
                lance, place);
        return;
    }

    MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.Campaign.SeatOf(from);

    if (!seat.has_value() || seat == session.OwnSeatIn || lance >= MCLogistics::NumLances ||
        place >= MCLogistics::LanceSlots)
    {
        SDL_Log("Co-op: player %u's drop (lance %zu, place %zu) dropped: no seat of another player in campaign %s, or "
                "no such place",
                from, lance, place, session.Campaign.Id.c_str());
        return;
    }

    auto [drop, made] = session.Drops.try_emplace(*seat);

    if (made)
    {
        MCCoopEmptyDrop(drop->second);
    }

    const auto unit = static_cast<int32_t>(std::min(number, MCLogistics::MostSeatNumber));
    drop->second[lance][place] = mech ? MCLogistics::DeploySlot{.Unit = unit, .Vehicle = -1}
                                      : MCLogistics::DeploySlot{.Unit = -1, .Vehicle = unit};
    SDL_Log("Co-op: seat %zu's drop: lance %zu, place %zu holds its %s number %u", *seat, lance, place,
            mech ? "'Mech" : "vehicle", number);
}

void MCCoopSession::TakeDropEmptied(uint32_t from, int32_t slot)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || slot < 0 || std::cmp_greater_equal(slot, MCLogistics::NumDropSlots))
    {
        return;
    }

    MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.Campaign.SeatOf(from);

    if (!seat.has_value())
    {
        SDL_Log("Co-op: player %u's emptied drop place %d dropped: it has no seat in campaign %s", from, slot,
                session.Campaign.Id.c_str());
        return;
    }

    if (const auto drop = session.Drops.find(*seat); drop != session.Drops.end())
    {
        const auto place = static_cast<size_t>(slot);
        drop->second[place / MCLogistics::LanceSlots][place % MCLogistics::LanceSlots] = NoUnit;
    }
}

MCCoopDrop MCCoopSession::DropOf(size_t seat) const
{
    if (OwnSeatIn == seat)
    {
        if (const std::shared_ptr<MCLogistics> logistics = _SeatLogistics.lock(); logistics != nullptr)
        {
            return logistics->DeploySlots;
        }
    }

    MCCoopDrop placed;
    MCCoopEmptyDrop(placed);
    const auto drop = Drops.find(seat);

    if (OwnSeatIn == seat || drop == Drops.end() || seat >= Campaign.Seats.size())
    {
        return placed;
    }

    // Each unit at its row now in its seat's force; one no longer in it (a sale answered since) leaves its place empty.
    const MCCoopCompany& company = Campaign.Seats[seat].Company;
    const auto rowOf = [seat](const auto& units, int32_t number) -> int32_t
    {
        const auto found = std::ranges::find_if(units, [number](const auto& unit)
                                                { return std::cmp_equal(unit->SeatNumber, number); });

        if (found == units.end())
        {
            SDL_Log("Co-op: seat %zu's drop holds number %d, which its force hasn't: its place is empty", seat, number);
            return -1;
        }

        return static_cast<int32_t>(found - units.begin());
    };

    for (size_t lance = 0; lance < placed.size(); lance++)
    {
        for (size_t place = 0; place < placed[lance].size(); place++)
        {
            const MCLogistics::DeploySlot& held = drop->second[lance][place];

            if (held.Unit >= 0 && company.ForceMechList != nullptr)
            {
                placed[lance][place].Unit = rowOf(company.ForceMechList->Mechs, held.Unit);
            }
            else if (held.Vehicle >= 0 && company.ForceVehicleList != nullptr)
            {
                placed[lance][place].Vehicle = rowOf(company.ForceVehicleList->Vehicles, held.Vehicle);
            }
        }
    }

    return placed;
}

MCOptionalRef<const MCCoopFielded> MCCoopSession::FieldedPart(int32_t partId) const
{
    const auto found = std::ranges::find(Fielded, partId, &MCCoopFielded::PartId);
    return found != Fielded.end() ? MCOptionalRef<const MCCoopFielded>(*found) : std::nullopt;
}

void MCCoopSession::FollowSerial(uint32_t serial)
{
    // Port-only (the release 16 review): never back to an older save's serial (a state that waited, taken late).
    if (serial != Campaign.Serial && !MCSerialBefore(Campaign.Serial, serial))
    {
        return;
    }

    if (serial != Campaign.Serial)
    {
        NoteUnwritten();
    }

    Campaign.Serial = serial;
}

void MCCoopSession::SendOrder(MCCoopOrder order)
{
    // (Numbered from 1: a seat state answering none says 0.)
    if (++OrdersSent == 0)
    {
        ++OrdersSent;
    }

    order.Number = OrdersSent;
    MultiPlayer()->SendCoopOrder(order);
}

namespace
{
    /// <summary>A result below which a mission is lost (single player's: 4 and 5 won, 1 to 3 not).</summary>
    constexpr uint32_t WonFrom = 4;
    /// <summary>A seat's results file's name in this game's temp folder (MCCoopTempName), before its seat's number.</summary>
    constexpr std::string_view ResultsName = "coopresults";
    /// <summary>A results file's extension (as a mission's "&lt;mission&gt;.pkk").</summary>
    constexpr std::string_view ResultsExtension = ".pkk";

    /// <summary>A co-op 'Mech in the mission and its MechWarrior (its start file's).</summary>
    using MCFieldedMech = std::pair<std::shared_ptr<MCBattleMech>, std::shared_ptr<MCMechWarrior>>;

    /// <summary>
    /// Fielded 'Mech <paramref name="unit"/> in the mission <paramref name="when"/>; none when it or its MechWarrior isn't
    /// there (logged, with <paramref name="consequence"/>).
    /// </summary>
    std::optional<MCFieldedMech> FieldedMech(const MCCoopFielded& unit, std::string_view when,
                                             std::string_view consequence)
    {
        const std::shared_ptr<MCMover> mover = GetMoverFromPartId(unit.PartId);
        std::shared_ptr<MCMechWarrior> pilot =
            MCMissionLogisticsBridge::ScenarioWarrior(static_cast<uint32_t>(unit.Warrior));

        if (mover == nullptr || mover->ObjectClass != MCObjectClass::BattleMech || pilot == nullptr)
        {
            SDL_Log("Co-op: seat %zu's 'Mech %s (number %u, part id %d) isn't in the mission %.*s: %.*s", unit.Seat,
                    unit.Name.c_str(), unit.Number, unit.PartId, static_cast<int>(when.size()), when.data(),
                    static_cast<int>(consequence.size()), consequence.data());
            return std::nullopt;
        }

        return MCFieldedMech{std::static_pointer_cast<MCBattleMech>(mover), std::move(pilot)};
    }

    /// <summary>
    /// The unit whose hit disabled salvaged 'Mech <paramref name="mech"/> (its Disabler), else its MechWarrior's last
    /// attacker (MCMechWarrior::GetAttackers): its part id, MCMover::NoDisabler when neither is known.
    /// </summary>
    int32_t DisablerOf(MCBattleMech& mech)
    {
        if (mech.Disabler != MCMover::NoDisabler)
        {
            return mech.Disabler;
        }

        const std::shared_ptr<MCMechWarrior> pilot = mech.GetPilot();

        if (pilot == nullptr)
        {
            return MCMover::NoDisabler;
        }

        // Every attacker it remembers (since the mission began), the last to hit it.
        std::optional<MCAttackerRec> last;

        for (const uint32_t attacker : pilot->GetAttackers(ScenarioTime + 1.0f))
        {
            const std::optional<MCAttackerRec> record = pilot->GetAttackerInfo(attacker);

            if (record.has_value() && (!last.has_value() || record->LastTime >= last->LastTime))
            {
                last = record;
            }
        }

        return last.has_value() ? static_cast<int32_t>(last->AttackerId) : MCMover::NoDisabler;
    }

    /// <summary>A part's name as its log line and the dealt list say it: its component's.</summary>
    std::string PartName(uint8_t masterId)
    {
        return MasterComponentList[masterId].Name;
    }
}

std::vector<size_t> MCCoopSession::SeatsHere() const
{
    std::vector<size_t> here;
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const uint32_t me = OwnId();

    for (size_t seat = 0; seat < Campaign.Seats.size(); seat++)
    {
        const MCCoopSeat& held = Campaign.Seats[seat];

        if (held.Present && (held.Player == me || (game != nullptr && game->SessionManager != nullptr &&
                                                   game->SessionManager->GetPlayer(held.Player) != nullptr)))
        {
            here.push_back(seat);
        }
    }

    return here;
}

std::optional<int32_t> MCCoopSession::CommanderNow(size_t seat) const
{
    if (OwnSeatIn == seat)
    {
        return MultiPlayer()->CheckInId;
    }

    const MCCoopSeat& held = Campaign.Seats[seat];
    const std::shared_ptr<MCFidpPlayer> player =
        held.Present ? MultiPlayer()->SessionManager->GetPlayer(held.Player) : nullptr;
    return player != nullptr ? std::optional(player->PlayerNumber) : std::nullopt;
}

std::optional<MCCoopRoster> MCCoopSession::RosterNow()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (!current.has_value() || !Playing() || !game->PlayersLacking(MCMatchFeature::CoopRoster).empty())
    {
        return std::nullopt;
    }

    const MCCoopSession& session = *current;
    MCCoopRoster roster{.Host = static_cast<int8_t>(game->CheckInId)};

    for (const size_t seat : session.SeatsHere())
    {
        // One the host has taken out of the game is no player to wait for (AllPlayersCheckedIn), nor in its mission.
        const std::shared_ptr<MCFidpPlayer> player =
            game->SessionManager->GetPlayer(session.Campaign.Seats[seat].Player);
        const std::optional<int32_t> commander = session.CommanderNow(seat);

        if (!commander.has_value() || (player != nullptr && !player->HasPlayerNumber))
        {
            continue;
        }

        if (*commander < 0 || *commander >= MaxLinkupPlayers)
        {
            SDL_Log("Co-op: seat %zu's player is numbered %d: not in campaign %s's mission", seat, *commander,
                    session.Campaign.Id.c_str());
            continue;
        }

        roster.Seats[static_cast<size_t>(*commander)] = static_cast<int8_t>(seat);
    }

    return roster;
}

bool MCCoopSession::InRoster(uint32_t player)
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();

    if (!current.has_value() || game == nullptr || !game->CoopRoster.has_value())
    {
        return false;
    }

    // By the campaign's seats, not the roster's numbers: its table may have come again since they were checked.
    const std::vector<MCCoopSeat>& seats = current->get().Campaign.Seats;

    for (size_t seat = 0; seat < seats.size(); seat++)
    {
        if (seats[seat].Player == player && std::ranges::contains(game->CoopRoster->Seats, static_cast<int8_t>(seat)))
        {
            return true;
        }
    }

    return false;
}

bool MCCoopSession::HasRoster(const MCCoopRoster& roster)
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const int32_t me = MultiPlayer() != nullptr ? MultiPlayer()->CheckInId : -1;

    if (!current.has_value() || me < 0 || me >= MaxLinkupPlayers || roster.Host < 0 || roster.Host >= MaxLinkupPlayers)
    {
        return false;
    }

    const MCCoopSession& session = *current;
    std::set<int8_t> seats;

    for (const int8_t seat : roster.Seats)
    {
        if (seat != MCCoopRoster::NoSeat &&
            (seat < 0 || std::cmp_greater_equal(seat, session.Campaign.Seats.size()) || !seats.insert(seat).second))
        {
            return false;
        }
    }

    const int8_t own = roster.Seats[static_cast<size_t>(me)];
    return own != MCCoopRoster::NoSeat && session.OwnSeatIn == static_cast<size_t>(own) &&
           roster.Seats[static_cast<size_t>(roster.Host)] != MCCoopRoster::NoSeat;
}

void MCCoopSession::MissionEnded()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty())
    {
        return;
    }

    MCCoopSession& session = *current;
    session._Finishers = session.SeatsHere();
    session._TookResults = false;
    SDL_Log("Co-op: campaign %s's mission %d ended (result %u) with %zu of its %zu seats' players",
            session.Campaign.Id.c_str(), session.Campaign.Mission, ScenarioResult, session._Finishers->size(),
            session.Campaign.Seats.size());
}

namespace
{
    static_assert(MCMPCoopSkills == static_cast<size_t>(NumSkills));

    /// <summary>
    /// <paramref name="warrior"/>'s skills (MCMechWarrior::SkillRank) whole, as the results show them, a byte each (a
    /// skill is at most the game's SkillMax, MaxPilotSkill).
    /// </summary>
    std::array<uint8_t, MCMPCoopSkills> WholeSkills(const MCMechWarrior& warrior)
    {
        constexpr int32_t MostByte = 255;
        std::array<uint8_t, MCMPCoopSkills> skills{};

        for (size_t skill = 0; skill < skills.size(); skill++)
        {
            skills[skill] =
                static_cast<uint8_t>(std::clamp(static_cast<int32_t>(warrior.SkillRank[skill]), 0, MostByte));
        }

        return skills;
    }
}

std::optional<MCCoopResults> MCCoopSession::AwardExperience(uint32_t scenarioResult)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty() || !Playing() ||
        Scenario() == nullptr)
    {
        return std::nullopt;
    }

    MCCoopSession& session = *current;
    // The earnings with the tonnage bonus, as the results count them (set up once a mission: the results find it made).
    Scenario()->SetupBonus();
    MCCoopResults results{.Shares = MCCoopCampaign::SplitEarnings(
                              Scenario()->CalcResourcePointsEarned(), session._Finishers.value_or(session.SeatsHere()),
                              session.Campaign.Seats.size(), session.Campaign.DealTurn)};

    for (size_t at = 0; at < session.Fielded.size() && results.Pilots.size() < MCCoopMostGains; at++)
    {
        const MCCoopFielded& unit = session.Fielded[at];

        if (unit.Kind != MCCoopUnitKind::Mech)
        {
            continue;
        }

        const std::optional<MCFieldedMech> fielded = FieldedMech(unit, "at its end", "its MechWarrior gains nothing");

        // As single player's results: a 'Mech that never woke gives its pilot nothing.
        if (!fielded.has_value() || fielded->first->GetAwake() == 0)
        {
            continue;
        }

        MCMechWarrior& warrior = *fielded->second;
        MCCoopGains gains{
            .Fielded = static_cast<uint16_t>(at), .Before = WholeSkills(warrior), .OldRank = warrior.Rank};
        ApplyMissionExperience(warrior, *fielded->first, scenarioResult);
        gains.After = WholeSkills(warrior);
        gains.Rank = warrior.Rank;
        results.Pilots.push_back(gains);
    }

    SDL_Log("Co-op: campaign %s's mission %d: %zu MechWarriors given their experience at its end, its earnings shared "
            "among %zu seats",
            session.Campaign.Id.c_str(), session.Campaign.Mission, results.Pilots.size(), results.Shares.size());
    session.Awarded = results;
    return results;
}

void MCCoopSession::TakeResultsSent(const MCCoopResults& results)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Hosting || current->get().Campaign.Id.empty() || !Playing() ||
        !MCCoopIds::InForce())
    {
        SDL_Log("Co-op: a host's results of its mission outside a co-op guest's mission; dropped");
        return;
    }

    MCCoopSession& session = *current;

    if (results.Shares.size() != session.Campaign.Seats.size())
    {
        SDL_Log(
            "Co-op: the host's results of campaign %s's mission %d share its earnings among %zu seats, not its %zu; "
            "this game's own shown",
            session.Campaign.Id.c_str(), session.Campaign.Mission, results.Shares.size(),
            session.Campaign.Seats.size());
        return;
    }

    session.Awarded = results;
    SDL_Log("Co-op: campaign %s's mission %d: the host's results taken, %zu MechWarriors' gains",
            session.Campaign.Id.c_str(), session.Campaign.Mission, results.Pilots.size());
}

void MCCoopSession::TakeSpoils(std::vector<MCCoopSpoil> spoils)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || current->get().Hosting || current->get().Campaign.Id.empty())
    {
        SDL_Log("Co-op: a host's salvage with no co-op campaign of its room here; dropped");
        return;
    }

    // From another game: a component this one hasn't is none.
    const size_t unknown = std::erase_if(spoils, [](const MCCoopSpoil& spoil)
                                         { return spoil.Unit == 0 && spoil.MasterId >= MasterComponentList.size(); });
    SDL_Log("Co-op: campaign %s's mission gave its seats %zu kinds of things (%zu unknown here)",
            current->get().Campaign.Id.c_str(), spoils.size(), unknown);
    current->get().Given = std::move(spoils);
}

std::optional<std::vector<MCCoopSpoilsOf>> MCCoopSession::Spoils()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Given.has_value())
    {
        return std::nullopt;
    }

    const MCCoopSession& session = *current;
    const std::optional<size_t> own = session.OwnSeat();
    std::vector<MCCoopSpoilsOf> players;

    for (size_t seat = 0; seat < session.Campaign.Seats.size(); seat++)
    {
        MCCoopSpoilsOf player{.Name = session.Campaign.Seats[seat].Name};
        std::ranges::copy_if(*session.Given, std::back_inserter(player.Things),
                             [seat](const MCCoopSpoil& spoil) { return spoil.Seat == seat; });

        if (!player.Things.empty())
        {
            players.insert(seat == own ? players.begin() : players.end(), std::move(player));
        }
    }

    return players;
}

std::vector<MCMissionPilotGroup> MCCoopSession::GiveExperience(uint32_t scenarioResult)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !Playing() || Scenario() == nullptr)
    {
        return {};
    }

    const MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.OwnSeat();
    // A group for every seat, by its number; this game's own put first at the end.
    std::vector<MCMissionPilotGroup> seats(session.Campaign.Seats.size());

    for (size_t at = 0; at < seats.size(); at++)
    {
        seats[at].Name = session.Campaign.Seats[at].Name;
    }

    const auto groupOf = [&seats](size_t of) -> MCOptionalRef<MCMissionPilotGroup>
    { return of < seats.size() ? MCOptionalRef<MCMissionPilotGroup>(seats[of]) : std::nullopt; };

    // Port-only (the 0.8.6 trial's review): the host's results, given once at its end (AwardExperience): a guest's
    // MechWarriors shown as the host gave them, its own battle never counting what a guest's units hit.
    if (session.Awarded.has_value())
    {
        for (const MCCoopGains& gains : session.Awarded->Pilots)
        {
            if (gains.Fielded >= session.Fielded.size() || session.Fielded[gains.Fielded].Kind != MCCoopUnitKind::Mech)
            {
                SDL_Log("Co-op: the host's results name fielded unit %u, not a 'Mech of this mission's %zu units",
                        gains.Fielded, session.Fielded.size());
                continue;
            }

            const MCCoopFielded& unit = session.Fielded[gains.Fielded];
            const std::optional<MCFieldedMech> fielded =
                FieldedMech(unit, "at its results", "its MechWarrior's gains aren't shown");

            if (!fielded.has_value())
            {
                continue;
            }

            MCMechWarrior& warrior = *fielded->second;

            if (!session.Hosting)
            {
                std::ranges::copy(gains.After, std::begin(warrior.SkillRank));
                warrior.Rank = gains.Rank;
            }

            if (const MCOptionalRef<MCMissionPilotGroup> group = groupOf(unit.Seat); group.has_value())
            {
                MCMissionPilotResult line{.Warrior = fielded->second, .OldRank = static_cast<int8_t>(gains.OldRank)};
                std::ranges::copy(gains.Before, line.Skills.begin());
                line.SortKey = PilotSortKey(static_cast<int8_t>(gains.Rank), warrior.Callsign);
                group->get().Pilots.push_back(line);
            }
        }
    }
    else
    {
        for (const MCCoopFielded& unit : session.Fielded)
        {
            if (unit.Kind != MCCoopUnitKind::Mech)
            {
                continue;
            }

            const std::optional<MCFieldedMech> fielded =
                FieldedMech(unit, "at its results", "its MechWarrior gains nothing");

            // As single player's results: a 'Mech that never woke gives its pilot nothing.
            if (!fielded.has_value() || fielded->first->GetAwake() == 0)
            {
                continue;
            }

            // Every seat's as single player's (PilotResult gives it the mission's experience).
            const MCMissionPilotResult line = PilotResult(fielded->second, *fielded->first, scenarioResult);

            if (const MCOptionalRef<MCMissionPilotGroup> group = groupOf(unit.Seat); group.has_value())
            {
                group->get().Pilots.push_back(line);
            }
        }
    }

    // This game's own seat's first (its results' lines, even with none), then each other seat that fielded any.
    std::vector<MCMissionPilotGroup> groups;

    if (seat.has_value() && *seat < seats.size())
    {
        seats[*seat].Own = true;
        groups.push_back(std::move(seats[*seat]));
    }

    for (size_t at = 0; at < seats.size(); at++)
    {
        if (at != seat && !seats[at].Pilots.empty())
        {
            groups.push_back(std::move(seats[at]));
        }
    }

    for (MCMissionPilotGroup& group : groups)
    {
        SortPilotResults(group.Pilots);
    }

    return groups;
}

std::optional<int32_t> MCCoopSession::OwnEarnings()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !Playing() || Scenario() == nullptr)
    {
        return std::nullopt;
    }

    const MCCoopSession& session = *current;
    const std::optional<size_t> seat = session.OwnSeat();
    const std::vector<int32_t> shares =
        session.Awarded.has_value()
            ? session.Awarded->Shares
            : MCCoopCampaign::SplitEarnings(Scenario()->CalcResourcePointsEarned(),
                                            session._Finishers.value_or(session.SeatsHere()),
                                            session.Campaign.Seats.size(), session.Campaign.DealTurn);
    return seat.has_value() && *seat < shares.size() ? shares[*seat] : 0;
}

void MCCoopSession::GatherResults()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty() ||
        !MCCoopIds::InForce() || Scenario() == nullptr)
    {
        return;
    }

    MCCoopSession& session = *current;

    // Once a mission.
    if (session._TookResults)
    {
        return;
    }

    MCCoopAfterMission after{.Result = ScenarioResult,
                             .Won = ScenarioResult >= WonFrom,
                             .Mission = session.Campaign.Mission,
                             .DealTurn = session.Campaign.DealTurn,
                             .Finishers = session._Finishers.value_or(session.SeatsHere()),
                             .Last = CampaignWon()};

    // Single player's loss keeps nothing: its campaign goes back to the mission's start (MCMission::BackToLogistics).
    if (!after.Won)
    {
        SDL_Log("Co-op: campaign %s's mission %d lost (result %u): the campaign stays at its start",
                session.Campaign.Id.c_str(), after.Mission, after.Result);
        session.AfterMission = std::move(after);
        return;
    }

    session.Gather(after);
    session.AfterMission = std::move(after);
}

void MCCoopSession::Gather(MCCoopAfterMission& after)
{
    const size_t seats = Campaign.Seats.size();
    after.Earned = Scenario()->CalcResourcePointsEarned();
    after.Shares = MCCoopCampaign::SplitEarnings(after.Earned, after.Finishers, seats, after.DealTurn);
    after.ResultsFiles.assign(seats, {});
    after.FirstSpare.assign(seats, 0);
    after.Spares.assign(seats, 0);
    after.GoneVehicles.assign(seats, {});
    after.Results.assign(seats, {});
    std::vector<MCMissionLogisticsBridge::MCCoopSeatResults>& results = after.Results;

    for (size_t seat = 0; seat < seats; seat++)
    {
        results[seat].Points = static_cast<uint32_t>(std::max(after.Shares[seat], 0));
    }

    // Each seat's own units as they ended: its 'Mechs with their MechWarriors; its vehicles gone.
    for (const MCCoopFielded& unit : Fielded)
    {
        if (unit.Seat >= seats)
        {
            continue;
        }

        if (unit.Kind == MCCoopUnitKind::Vehicle)
        {
            after.GoneVehicles[unit.Seat].push_back(unit.Number);
            continue;
        }

        if (std::optional<MCFieldedMech> fielded = FieldedMech(unit, "at its end", "no results for it");
            fielded.has_value())
        {
            results[unit.Seat].Units.push_back({.Mech = std::move(fielded->first),
                                                .Warrior = std::move(fielded->second),
                                                .Number = unit.Number,
                                                .WarriorNumber = unit.WarriorNumber});
        }
    }

    // The salvage: each 'Mech to its disabler's seat; the rest dealt in turn after the parts.
    const MCMissionLogisticsBridge::MCMissionSalvage salvage = MCMissionLogisticsBridge::MissionSalvage();
    std::vector<std::pair<std::shared_ptr<MCBattleMech>, int32_t>> unowned;

    for (const std::shared_ptr<MCBattleMech>& mech : salvage.Mechs)
    {
        const int32_t disabler = DisablerOf(*mech);
        const MCOptionalRef<const MCCoopFielded> unit = FieldedPart(disabler);

        if (!unit.has_value() || unit->get().Seat >= seats)
        {
            unowned.emplace_back(mech, disabler);
            continue;
        }

        const size_t seat = unit->get().Seat;
        results[seat].Bay.push_back(mech);
        after.Dealt.push_back({.Kind = MCCoopDealt::MCKind::SalvagedMech,
                               .Seat = seat,
                               .What = mech->DebugStatus,
                               .Disabler = disabler,
                               .Unit = mech->PartId});
    }

    // What the mission hands over, as single player's results give it (its held player-side 'Mechs, NotMineYet, the
    // host's to fly): a won mission's, each with its MechWarrior unless a seat has them already (OB-275).
    const std::vector<MCMissionLogisticsBridge::MCMissionGift> handed = MCMissionLogisticsBridge::MissionGifts();

    // Dealt in turn among the finishers from the deal's turn: the parts a copy at a time, the 'Mechs no seat's unit
    // disabled, then what the mission hands over.
    size_t things = unowned.size() + handed.size();

    for (const auto& [id, count] : salvage.Parts)
    {
        things += static_cast<size_t>(std::max(count, 0));
    }

    const std::vector<size_t> turns = MCCoopCampaign::DealInTurn(after.Finishers, after.DealTurn, things);
    size_t turn = 0;
    const auto next = [&turns, &turn] -> std::optional<size_t>
    { return turn < turns.size() ? std::optional(turns[turn++]) : std::nullopt; };

    for (const auto& [id, count] : salvage.Parts)
    {
        for (int32_t copy = 0; copy < count; copy++)
        {
            if (const std::optional<size_t> seat = next(); seat.has_value())
            {
                results[*seat].Parts[id]++;
                after.Dealt.push_back(
                    {.Kind = MCCoopDealt::MCKind::Part, .Seat = *seat, .What = PartName(id), .MasterId = id});
            }
        }
    }

    for (const auto& [mech, disabler] : unowned)
    {
        if (const std::optional<size_t> seat = next(); seat.has_value())
        {
            results[*seat].Bay.push_back(mech);
            after.Dealt.push_back({.Kind = MCCoopDealt::MCKind::SalvagedInTurn,
                                   .Seat = *seat,
                                   .What = mech->DebugStatus,
                                   .Disabler = disabler,
                                   .Unit = mech->PartId});
        }
    }

    std::set<std::string> held = MCCoopCallsignsHeld(Campaign);

    for (const auto& [mech, pilot] : handed)
    {
        const std::optional<size_t> seat = next();

        if (!seat.has_value())
        {
            continue;
        }

        results[*seat].Bay.push_back(mech);
        MCCoopDealt dealt{
            .Kind = MCCoopDealt::MCKind::HandedOver, .Seat = *seat, .What = mech->DebugStatus, .Unit = mech->PartId};

        if (pilot != nullptr && held.insert(pilot->Callsign).second)
        {
            results[*seat].Spares.push_back(pilot);
            dealt.Callsign = pilot->Callsign;
        }

        after.Dealt.push_back(std::move(dealt));
    }

    // As every game's results list it: the 'Mechs one by one, a seat's components of a kind together.
    std::vector<MCCoopSpoil>& given = Given.emplace();

    for (const MCCoopDealt& dealt : after.Dealt)
    {
        const MCCoopSpoil spoil{
            .Seat = static_cast<uint8_t>(dealt.Seat), .Unit = dealt.Unit, .MasterId = dealt.MasterId};
        const auto same = std::ranges::find_if(given,
                                               [&spoil](const MCCoopSpoil& other)
                                               {
                                                   return spoil.Unit == 0 && other.Unit == 0 &&
                                                          other.Seat == spoil.Seat && other.MasterId == spoil.MasterId;
                                               });

        if (same != given.end())
        {
            same->Count++;
        }
        else
        {
            given.push_back(spoil);
        }
    }

    WriteResults(after);
    SDL_Log("Co-op: campaign %s's mission %d won (result %u): %d points among %zu finishers, %zu things given from the "
            "deal's turn %u",
            Campaign.Id.c_str(), after.Mission, after.Result, after.Earned, after.Finishers.size(), after.Dealt.size(),
            after.DealTurn);
}

void MCCoopSession::WriteResults(MCCoopAfterMission& after)
{
    const std::vector<MCMissionLogisticsBridge::MCCoopSeatResults>& results = after.Results;

    // Each seat's file, as single player's results file.
    for (size_t seat = 0; seat < results.size(); seat++)
    {
        if (!after.ResultsFiles[seat].empty())
        {
            continue;
        }

        const std::string name = MCCoopTempName(std::format("{}{}", ResultsName, seat));

        if (const int32_t result =
                MCMissionLogisticsBridge::CoopSeatResultsWriter(name, results[seat], after.FirstSpare[seat]);
            result != 0)
        {
            SDL_Log("Co-op: seat %zu's results of campaign %s's mission %d weren't written (%#x)", seat,
                    Campaign.Id.c_str(), after.Mission, static_cast<uint32_t>(result));
            continue;
        }

        after.ResultsFiles[seat] = name;
        after.Spares[seat] = results[seat].Spares.size();
        SDL_Log("Co-op: seat %zu's results of mission %d: %u points, %zu own 'Mechs, %zu to its bay, %zu MechWarriors "
                "handed "
                "over",
                seat, after.Mission, results[seat].Points, results[seat].Units.size(), results[seat].Bay.size(),
                results[seat].Spares.size());
    }
}

void MCCoopSession::MissionGone()
{
    if (const MCOptionalRef<MCCoopSession> current = Current();
        current.has_value() && current->get().AfterMission.has_value())
    {
        current->get().AfterMission->Results.clear();
    }
}

std::optional<MCCoopCompany> MCCoopSession::SeatAfter(size_t seat, const MCCoopAfterMission& after, MCPilotsGone& gone)
{
    if (seat >= _SeatImages.size() || seat >= after.ResultsFiles.size() || after.ResultsFiles[seat].empty())
    {
        SDL_Log("Co-op: seat %zu of campaign %s has no results of mission %d to take", seat, Campaign.Id.c_str(),
                after.Mission);
        return std::nullopt;
    }

    const std::string& name = after.ResultsFiles[seat];
    const std::string path = GamePath(SavePath, name, ResultsExtension);
    MCPacketFile results;

    // One cut short (a full disk) is refused by its checksum, or opens with nothing in it: the load would take that for
    // a mission that gave nothing, the store's prices gone with it.
    if (const int32_t opened = results.Open(path); opened != NO_ERR || results.GetNumPackets() == 0)
    {
        SDL_Log("Co-op: seat %zu's results %s of mission %d don't read (%#x, %d packets)", seat, path.c_str(),
                after.Mission, static_cast<uint32_t>(opened), results.GetNumPackets());
        return std::nullopt;
    }

    std::expected<MCCoopCompany, std::string> company =
        MCCoopCompany::FromImage(SeatImages()[seat], name, NextNumber(seat));

    if (!company.has_value())
    {
        SDL_Log("Co-op: seat %zu of campaign %s didn't take its results of mission %d: %s", seat, Campaign.Id.c_str(),
                after.Mission, company.error().c_str());
        return std::nullopt;
    }

    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        const MCCoopSeatInUse inUse(*company, *logistics);

        // Its vehicles the mission fielded are gone, as single player's (no vehicle comes back from a mission).
        std::vector<std::shared_ptr<MCLogVehicle>>& vehicles = logistics->ForceVehicleList->Vehicles;

        for (const uint32_t number : after.GoneVehicles[seat])
        {
            if (std::erase_if(vehicles, [number](const std::shared_ptr<MCLogVehicle>& vehicle)
                              { return vehicle->SeatNumber == number; }) == 0)
            {
                SDL_Log("Co-op: seat %zu's force has no vehicle number %u to lose after mission %d", seat, number,
                        after.Mission);
            }
        }

        // The MechWarriors the mission handed over join its spare pilots.
        for (size_t spare = 0; spare < after.Spares[seat]; spare++)
        {
            const int32_t id = logistics->NextWarriorID;
            logistics->WarriorList->AddWarrior(results, after.FirstSpare[seat] + static_cast<int32_t>(spare), true);

            if (const auto joined = std::ranges::find(logistics->WarriorList->Warriors, id, &MCLogWarrior::Id);
                joined != logistics->WarriorList->Warriors.end())
            {
                gone.HandedOver.insert((*joined)->DescIndex);
            }
        }

        // The shop's MechWarriors killed here, marked so in the campaign's shop after the last seat's load.
        for (const std::shared_ptr<MCPurPilotData>& pilot : logistics->PurPilotList->Pilots)
        {
            if (pilot->Status == MCPurPilotData::Killed)
            {
                gone.Killed.insert(pilot->DescIndex);
            }
        }

        logistics->NumberHoldings();
        logistics->GiveSeatNumbers();
    }

    return std::move(*company);
}

void MCCoopSession::ReadSeatsBack()
{
    // As a save reads, what it leaves out none of them's: each guest's game reads the same.
    _SeatUnsaved.clear();

    for (size_t seat = 0; seat < Campaign.Seats.size(); seat++)
    {
        // (This game's own in its place too: the planning's logistics it was in went with the mission.)
        if (std::optional<MCCoopCompany> company = SeatAsSaved(seat); company.has_value())
        {
            Campaign.Seats[seat].Company = std::move(*company);
        }
    }
}

void MCCoopSession::ApplyResults()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value())
    {
        return;
    }

    // Every game: the next room's seats asked for again (its players' ids are new), its drops its own.
    MCCoopSession& session = *current;
    session._AskedIn.clear();
    session.Drops.clear();
    session._Finishers.reset();
    session.Awarded.reset();
    session.Given.reset();

    if (const std::vector<uint8_t> save = std::exchange(session._WinSave, {}); !session.Hosting && !save.empty())
    {
        static_cast<void>(session.TakeHostSave(save));
    }
    else if (!session.Hosting && ScenarioResult >= WonFrom && !session.Campaign.Id.empty())
    {
        session._WinUnheard = session.Campaign.Serial;
    }

    // Applied as they came up: this logistics' store and mission from the seats.
    if (std::exchange(session._TookResults, false))
    {
        session.ReadSeatsBack();
        return;
    }

    // Not saved as they came up (SaveWin): tried once more; a loss's, nothing to save.
    if (session.Hosting && session.AfterMission.has_value() && !session.AfterMission->Applied &&
        session.Apply(*session.AfterMission))
    {
        session.Share();
    }

    session.DropResultsFiles();
}

void MCCoopSession::DropResultsFiles()
{
    if (!AfterMission.has_value())
    {
        return;
    }

    for (const std::string& name : std::exchange(AfterMission->ResultsFiles, {}))
    {
        if (const std::string path = GamePath(SavePath, name, ResultsExtension);
            !name.empty() && !MCFileSystem::RemoveFile(path))
        {
            SDL_Log("Co-op: a seat's results %s can't be deleted", path.c_str());
        }
    }
}

bool MCCoopSession::Apply(MCCoopAfterMission& after)
{
    after.Applied = true;
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (logistics == nullptr)
    {
        SDL_Log("Co-op: campaign %s's mission %d results not applied: no logistics", Campaign.Id.c_str(),
                after.Mission);
        return false;
    }

    if (!after.Won)
    {
        ReadSeatsBack();
        return false;
    }

    // Each seat read as single player's way back from a won mission reads its start: the shop moves on from the
    // mission played (MCLogistics::ReadCampaignShopEnd), as it does after single player's mission start set it.
    const int32_t lastState = std::exchange(LastLogisticsMissionState, after.Mission);
    const size_t seats = Campaign.Seats.size();
    MCPilotsGone gone;
    std::vector<MCCoopCompany> companies;

    // Each beside the campaign's own, which takes them once every seat's are read.
    while (companies.size() < seats)
    {
        std::optional<MCCoopCompany> company = SeatAfter(companies.size(), after, gone);

        if (!company.has_value())
        {
            break;
        }

        companies.push_back(std::move(*company));
    }

    LastLogisticsMissionState = lastState;

    // Port-only (the workspace's SPEC-coop.md, "Seats and the save"): a win is every seat's or none's. One seat's results
    // missing would move the campaign on with that seat's losses and gains gone for good: the campaign stays where it was
    // on every game, as when its save isn't made, and the player is told.
    if (companies.size() < seats || seats == 0)
    {
        SDL_Log("Co-op: campaign %s took none of mission %d's results, seat %zu's unread: it stays at mission %d",
                Campaign.Id.c_str(), after.Mission, companies.size(), Campaign.Mission);
        _NotSavedUntold = true;
        ReadSeatsBack();
        return false;
    }

    for (size_t seat = 0; seat < seats; seat++)
    {
        Campaign.Seats[seat].Company = std::move(companies[seat]);

        // Port-only (the workspace's SPEC-coop.md, "Trades and ComStar"): what ComStar charges a player for the mission.
        MCComStar::AfterMission(Campaign.Seats[seat].Company, std::ranges::contains(after.Finishers, seat));
    }

    // A MechWarrior handed over to one seat is hired, as one a player hires: the others' shops offered him still, and a
    // second of him was hired.
    for (const int32_t pilot : gone.HandedOver)
    {
        logistics->PurPilotList->SetPilotStatus(pilot, MCPurPilotData::Hired);
    }

    for (const int32_t pilot : gone.Killed)
    {
        logistics->PurPilotList->SetPilotStatus(pilot, MCPurPilotData::Killed);
    }

    // Fewer MechWarriors for hire than seats without one: the campaign's next, early (none follows the last mission).
    if (!after.Last)
    {
        for (const std::shared_ptr<MCPurPilotData>& pilot : MCCoopHireEarly(Campaign, *logistics))
        {
            SDL_Log("Co-op: %s is for hire early, after mission %d of campaign %s: fewer were than seats without one",
                    pilot->Callsign.c_str(), after.Mission, Campaign.Id.c_str());
        }
    }

    // A seat left with nothing to field in the next mission given the points to (none follows the last).
    std::vector<MCTopUp> topUps;
    const auto buyers = static_cast<size_t>(std::ranges::count_if(
        Campaign.Seats, [&logistics](const MCCoopSeat& seat) { return MCCoopTopUp(seat.Company, *logistics) > 0; }));

    for (size_t seat = 0; seat < seats && !after.Last; seat++)
    {
        MCCoopCompany& company = Campaign.Seats[seat].Company;

        if (MCCoopTopUp(company, *logistics) <= 0)
        {
            continue;
        }

        if (const int32_t points = MCCoopTopUp(company, *logistics, buyers); points > 0)
        {
            SDL_Log("Co-op: seat %zu of campaign %s can field nothing after mission %d with %d points: %d more", seat,
                    Campaign.Id.c_str(), after.Mission, company.ResourcePoints, points);
            company.ResourcePoints += points;
            topUps.push_back({.Seat = seat, .Points = points});
        }
    }

    // The campaign at its next mission, the deal's turn a seat on; saved (its serial on), kept, each seat held as its
    // image reads (as every guest holds it), and sent.
    const int32_t missionBefore = Campaign.Mission;
    const uint32_t dealTurnBefore = Campaign.DealTurn;
    const bool wonBefore = Campaign.Won;

    // (The last one won: the campaign stays at it, finished.)
    Campaign.Won = Campaign.Won || after.Last;
    Campaign.Mission = logistics->CurrentMission;
    Campaign.RotateDeal();

    if (!Commit())
    {
        // Not saved, so not sent: the host holds again what its guests do, the seats as their images (unchanged) read.
        SDL_Log("Co-op: campaign %s wasn't saved after mission %d: its results are dropped, the campaign kept at "
                "mission %d",
                Campaign.Id.c_str(), after.Mission, missionBefore);
        Campaign.Mission = missionBefore;
        Campaign.DealTurn = dealTurnBefore;
        Campaign.Won = wonBefore;
        ReadSeatsBack();
        return false;
    }

    _TopUps = std::move(topUps);
    _TopUpsOf = Campaign.Id;

    ReadSeatsBack();
    SDL_Log("Co-op: campaign %s took mission %d's results on %zu seats: at mission %d, serial %u, the deal's turn %u",
            Campaign.Id.c_str(), after.Mission, seats, Campaign.Mission, Campaign.Serial, Campaign.DealTurn);
    return true;
}

bool MCCoopSession::SaveWin()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    // A loss, a guest's, no co-op mission: none to make.
    if (!current.has_value() || !current->get().Hosting || current->get()._TookResults ||
        !current->get().AfterMission.has_value() || !current->get().AfterMission->Won || GlobalLog() != nullptr)
    {
        return true;
    }

    MCCoopSession& session = *current;
    const uint64_t started = SDL_GetTicks();
    session.WriteResults(*session.AfterMission);
    {
        const MCReadAtResults reading;
        session._TookResults = session.Apply(*session.AfterMission);
    }

    SDL_Log("Co-op: campaign %s's results %s before they show, in %llu ms", session.Campaign.Id.c_str(),
            session._TookResults ? "saved" : "not saved", static_cast<unsigned long long>(SDL_GetTicks() - started));

    if (!session._TookResults)
    {
        // Said at the results (MCMission::TellNotKept), not in the next room's chat; tried again from there, or on the way
        // back (ApplyResults).
        session._NotSavedUntold = false;
        session.AfterMission->Applied = false;
        return false;
    }

    session.DropResultsFiles();
    return true;
}

bool MCCoopSession::HoldsWin()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    return current.has_value() && current->get().Hosting && current->get().AfterMission.has_value() &&
           current->get().AfterMission->Won;
}

void MCCoopSession::TellWin()
{
    if (const MCOptionalRef<MCCoopSession> current = Current(); current.has_value() && current->get()._TookResults)
    {
        // What it gave first: a guest's results come up with the save.
        MultiPlayer()->SendCoopSpoils(current->get().Given.value_or(std::vector<MCCoopSpoil>()));
        current->get().Share();
    }
}

bool MCCoopSession::CampaignWon()
{
    return Playing() && ScenarioResult >= WonFrom &&
           static_cast<uint32_t>(Mission()->CurrentScenario) == Mission()->LastScenario;
}

bool MCCoopSession::AwaitsWin()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return current.has_value() && Playing() && !current->get().Hosting && ScenarioResult >= WonFrom &&
           current->get()._WinSave.empty() && GlobalLog() == nullptr && !game->HostLeft &&
           game->SessionManager != nullptr && game->SessionManager->CurrentSession() != nullptr;
}

void MCCoopSession::RoomReopened()
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty())
    {
        return;
    }

    MCCoopSession& session = *current;

    // The session is new. (The last mission's units stay recorded until the next start file's.)
    if (!session.OpenAnew())
    {
        SDL_Log("Co-op: campaign %s has no seat for this game in the room hosted again", session.Campaign.Id.c_str());
        return;
    }

    // Port-only (the workspace's SPEC-coop.md, "Joining"): the room plays this game's copy, as saved after the mission.
    session._CopySaved = MCCoopCampaign::CopySaved(session.Campaign.Id);
    SDL_Log("Co-op: campaign %s's room hosted again at its mission %d", session.Campaign.Id.c_str(),
            session.Campaign.Mission);
    session.ChooseMission();
}

bool MCCoopSession::OpenAnew()
{
    for (MCCoopSeat& seat : Campaign.Seats)
    {
        seat.Present = false;
        seat.Player = 0;
    }

    _Nonce = MCRandomId();
    _Guests.clear();
    _Told.clear();
    Drops.clear();
    return Campaign.Seat(MCCoopSeatKey(Campaign.Id), OwnName(), OwnId()).has_value();
}

bool MCCoopSession::TakeOverRoom()
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    const MCOptionalRef<MCCoopSession> current = Current();

    if (game == nullptr || !game->IsHost || GlobalLog() == nullptr || !current.has_value() ||
        current->get()._Table.CampaignId.empty())
    {
        SDL_Log("Co-op: the room's host has gone, and this game was told no campaign of it to host");
        return false;
    }

    MCCoopSession& session = *current;
    const MCCoopSeatTable& table = session._Table;
    // (One before the table's, the last seating's still on its way, is the room's campaign all the same.)
    std::vector<uint8_t> save = std::exchange(session._HostsSave, {});

    // (Its data first, which its save is read with: off where its host had asked about another map, which this game's
    // room never came to play.)
    static_cast<void>(
        MCCoopPackages::Lay(table.Package.transform([](const MCCoopPackage& package) { return package.Id; })));

    if (save.empty() || !MCCoopCampaign::Keeps(save, MCCoopSeatKey(table.CampaignId)))
    {
        SDL_Log(
            "Co-op: campaign %s isn't hosted on as its host has gone: this game was sent no save of it in this room "
            "with a seat of its own",
            table.CampaignId.c_str());
        return false;
    }

    if (std::expected<MCCoopCampaign, std::string> campaign = MCCoopCampaign::FromImage(save);
        !campaign.has_value() || !session.TakeCampaign(std::move(*campaign), save))
    {
        SDL_Log("Co-op: campaign %s isn't hosted on as its host has gone: its save didn't read: %s",
                table.CampaignId.c_str(), campaign.has_value() ? "a seat's image" : campaign.error().c_str());
        return false;
    }

    // What it owed the player to say as the host's guest (the host itself has gone).
    session.OweNoWord();
    MCCoopCampaign::FinishKeeping();
    session.TendKeeping();
    session.TellNotSaved();
    session._SavePieces.clear();
    session._HeldSeatStates.clear();
    session._HeldAnswers.clear();
    session.ForgetStatesAsked();
    // (Before the planning this game's own line stays: PutOwnSeatIn.) The campaign its own to keep from now on: a disk
    // that doesn't take it is said again, as a host's.
    session._UnwrittenSince.reset();
    session._CopyNotKept = false;

    session.Hosting = true;
    session._Save = std::move(save);
    session._SaveBehind.reset();
    session._SaveUnkept = MCCoopCampaign::ReadCopy(session.Campaign.Id) != session._Save;
    session._CopySaved = table.CopySaved;
    // A new campaign's table names no copy: its first planning hasn't begun. (Unless this game has planned in it since: a
    // first mission lost gives no save, so no table after it, and what the planning bought isn't dealt again.)
    session._Fresh = table.CopyPlayer == 0 && !session._Played;
    session._StartFile = MCSaves::StartFileOf(MCCoopRows::CampaignOf(MCCoopCopy{.Planet = session.Campaign.Planet}));
    // (Its own seat is there: looked for above.)
    static_cast<void>(session.OpenAnew());
    session._Table = session.TableNow();

    // A packet of other data than the campaign's (its host had just changed campaigns) isn't among these to load: the
    // room is shown again without it, the campaign's own chosen then (RoomTakenOver).
    std::string& loaded = GlobalLog()->Room.LoadedMission;

    if (const std::optional<MCCoopRoom::MCNamed> shown = MCCoopRoom::Named(loaded);
        (shown.has_value() ? shown->Package : std::nullopt) != session._Table.Package)
    {
        SDL_Log("Co-op: the room's packet %s isn't of campaign %s's data: the room is shown again without it",
                loaded.c_str(), session.Campaign.Id.c_str());
        loaded.clear();
    }

    SDL_Log("Co-op: campaign %s hosted on by this game at serial %u, its host gone%s%s", session.Campaign.Id.c_str(),
            session.Campaign.Serial, session._Fresh ? ", a new campaign still" : "",
            session._SaveUnkept ? "; it isn't this game's copy yet" : "");
    return true;
}

void MCCoopSession::RoomTakenOver()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    if (!current.has_value() || !current->get().Hosting || logistics == nullptr || Mission() == nullptr)
    {
        return;
    }

    MCCoopSession& session = *current;
    const std::vector<std::string>& missions = Mission()->Scenarios;
    const auto mission = static_cast<size_t>(std::max(session.Campaign.Mission, 0));

    // (Its package's: another campaign's packet for a mission of the same name isn't this one's.)
    if (const std::optional<MCCoopRoom::MCNamed> shown = MCCoopRoom::Named(logistics->Room.LoadedMission);
        !shown.has_value() || mission >= missions.size() || MCPort::StrICmp(shown->Mission, missions[mission]) != 0 ||
        shown->Package != session._Table.Package)
    {
        session.ChooseMission();
    }

    logistics->Room.JoinTeam(OwnId(), MCRoomModel::Team1);

    // Its host gone after its NEXT MISSION and before its own room was open again, which opens the session to new players
    // (MCRoomEnd's OpenRoomInSession): it's closed still, from START.
    if (const std::shared_ptr<MCMultiPlayer> game = MultiPlayer(); game != nullptr && game->SessionManager != nullptr)
    {
        game->SessionManager->ReopenSession();
    }
}

void MCCoopSession::RoomPlaysMatch()
{
    // (A planning's seat is given back as the planning is left: LetGo's other callers.)
    if (const MCOptionalRef<MCCoopSession> current = Current();
        current.has_value() && !current->get().Hosting && !current->get().OwnSeatIn.has_value())
    {
        SDL_Log("Co-op: the room's host plays a match now");
        LetGo();
    }
}

bool MCCoopSession::RoomTold()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    return current.has_value() && !current->get()._Table.CampaignId.empty();
}

bool MCCoopSession::SeatTold()
{
    const MCOptionalRef<MCCoopSession> current = Current();
    const uint32_t me = OwnId();
    return current.has_value() && std::ranges::any_of(current->get()._Table.Rows, [me](const MCCoopSeatRow& row)
                                                      { return row.Present && row.Player == me; });
}

void MCCoopSession::TellSeatsAgain(uint32_t player)
{
    const MCOptionalRef<MCCoopSession> current = Current();

    if (!current.has_value() || !current->get().Hosting || current->get().Campaign.Id.empty())
    {
        return;
    }

    if (current->get()._Told.erase(player) != 0)
    {
        SDL_Log("Co-op: player %u's room opened again: told campaign %s's seats again", player,
                current->get().Campaign.Id.c_str());
    }
}
