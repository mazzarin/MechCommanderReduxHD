#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host's game to a co-op guest's planning, in
// one game: its own copy of the guest's seat and of the shop, on which it does the guest's orders as read off the wire,
// and the seat states it answers them with, which the guest takes when the test says, through its own reading and its
// seat's own replacement. So an answer can come with later orders still out, as between two games.
#include "MCTest.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCCoopStates.h"
#include "logistics/MCCoopUnsaved.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "main/MCInventoryList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "network/MCCoopSeatMessages.h"
#include "network/MCMultiPlayer.h"

#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace MCCoopHostSide
{
    /// <summary>The shop put aside while another game's is read in its place (a seat's save holds the shop), then back.</summary>
    class MCShopAside
    {
    public:
        MCShopAside()
            : _Mechs(std::exchange(GlobalLog()->PurMechList, std::make_unique<MCPurMechList>()))
            , _Vehicles(std::exchange(GlobalLog()->PurVehicleList, std::make_unique<MCPurVehicleList>()))
            , _Pilots(std::exchange(GlobalLog()->PurPilotList, std::make_unique<MCPurPilotList>()))
            , _Parts(std::exchange(GlobalLog()->PurchaseComponents, std::make_unique<MCInventoryList>()))
        {
        }

        ~MCShopAside()
        {
            GlobalLog()->PurMechList = std::move(_Mechs);
            GlobalLog()->PurVehicleList = std::move(_Vehicles);
            GlobalLog()->PurPilotList = std::move(_Pilots);
            GlobalLog()->PurchaseComponents = std::move(_Parts);
        }

        MCShopAside(const MCShopAside&) = delete;
        MCShopAside& operator=(const MCShopAside&) = delete;

    private:
        std::unique_ptr<MCPurMechList> _Mechs;
        std::unique_ptr<MCPurVehicleList> _Vehicles;
        std::unique_ptr<MCPurPilotList> _Pilots;
        std::unique_ptr<MCInventoryList> _Parts;
    };

    /// <summary>
    /// The campaign as this game holds it written to its copy now, as the planning's end does (MCCoopSession::SaveIfDue), the
    /// disk's answer heard.
    /// </summary>
    inline void WriteCopy(MCCoopSession& session)
    {
        session.SaveIfDue(true);
        MCCoopCampaign::FinishKeeping();
        session.SaveIfDue(false);
    }

    /// <summary>A won mission's result, as the results are written with it.</summary>
    constexpr uint32_t WonResult = 5;

    /// <summary>
    /// The results of a win at the mission <paramref name="campaign"/> is at, as the host's game gathers them, each seat's file written:
    /// <paramref name="points"/> for each seat and nothing else, the host's player its one finisher.
    /// </summary>
    inline MCCoopAfterMission WinFor(const MCCoopCampaign& campaign, uint32_t points)
    {
        const size_t seats = campaign.Seats.size();
        MCCoopAfterMission after{.Result = WonResult,
                                 .Won = true,
                                 .Mission = campaign.Mission,
                                 .DealTurn = campaign.DealTurn,
                                 .Finishers = {0},
                                 .ResultsFiles = std::vector<std::string>(seats),
                                 .FirstSpare = std::vector<int32_t>(seats),
                                 .Spares = std::vector<size_t>(seats),
                                 .GoneVehicles = std::vector<std::vector<uint32_t>>(seats)};

        for (size_t seat = 0; seat < seats; seat++)
        {
            after.ResultsFiles[seat] = MCCoopTempName(std::format("coopwin{}", seat));
            REQUIRE_EQ(MCMissionLogisticsBridge::CoopSeatResultsWriter(after.ResultsFiles[seat], {.Points = points},
                                                                       after.FirstSpare[seat]),
                       0);
        }

        return after;
    }

    /// <summary>A room's host elsewhere, as this game's player knows it: no player of this session.</summary>
    constexpr uint32_t HostElsewhere = 0x7A11;

    /// <summary>
    /// This game, hosting its room, its guest instead: told <paramref name="table"/> by a host elsewhere, then sent that
    /// host's save <paramref name="save"/> whole, as its pieces come (none when empty).
    /// </summary>
    inline void AsGuestTold(const MCCoopSeatTable& table, const std::vector<uint8_t>& save = {})
    {
        REQUIRE(MCCoopSession::Current().has_value());
        MCCoopSession& session = *MCCoopSession::Current();
        MultiPlayer()->IsHost = 0;
        session.Hosting = false;
        session.Campaign = {};
        session.HoldImages({});
        MCCoopSession::TakeSeatTable(table);

        if (save.empty())
        {
            return;
        }

        for (const std::vector<uint8_t>& message : MCCoopImageMessages(
                 MCMPMessageType::CoopSave, {.CampaignId = table.CampaignId, .Serial = table.Serial}, save))
        {
            std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
            REQUIRE(piece.has_value());
            REQUIRE(MCCoopSession::TakeSavePiece(HostElsewhere, std::move(*piece)));
        }

        REQUIRE(session.MakeSave().value_or(std::vector<uint8_t>()) == save);
    }

    /// <summary>
    /// That host, <paramref name="name"/>, gone, the room this game's, as a rollover leaves it (MCMultiPlayer::PlayerLeftGame).
    /// </summary>
    inline void HostGone(std::string_view name)
    {
        MultiPlayer()->IsHost = 1;
        MultiPlayer()->TakeRoomOptions();
        GlobalLog()->Room.TakeOverRoom(name);
    }

    /// <summary>The host's game to this one, a co-op guest planning with nothing out: its seat and shop as they are now.</summary>
    class MCHostsGame
    {
    public:
        MCHostsGame() : _Seat(*Session().OwnSeatIn), _Serial(Session().Campaign.Serial), _Revision(Session().Revision)
        {
            REQUIRE(!MCPlanningActions::Waiting());
            _Taken = Session().OrdersSent;
            MCCoopCompany own;
            own.SwapWith(*GlobalLog());
            Keep(own);
            own.SwapWith(*GlobalLog());
        }

        /// <summary>The seat or the shop changed on the host by <paramref name="change"/>, on them in GlobalLog(): what another player's order does.</summary>
        void Change(const std::function<void()>& change)
        {
            const MCShopAside aside;
            MCCoopCompany company = Read();
            {
                const MCCoopSeatInUse inUse(company);
                change();
                GlobalLog()->ReIndexInventory();
            }

            Keep(company);
        }

        /// <summary>
        /// The guest's orders out not yet taken, done in turn, each answered (<see cref="Answer"/>). One no host reads (its
        /// count over an order's most) is dropped with no answer, as a host's game drops it.
        /// </summary>
        void TakeOrders()
        {
            for (const MCCoopOrder& sent : MCPlanningActions::OrdersOut())
            {
                if (sent.Number <= _Taken)
                {
                    continue;
                }

                _Taken = sent.Number;
                const std::optional<MCCoopOrder> order = MCReadCoopOrder(MCCoopOrderMessage(sent));

                if (!order.has_value())
                {
                    Unread++;
                    continue;
                }

                MCCoopAnswer answer = MCCoopAnswer::Refused;
                Change([&answer, &order] { answer = MCCoopOrders::Apply(*order); });
                _Serial += answer == MCCoopAnswer::Done ? 1 : 0;
                _Answers.push_back({.Head = {.CampaignId = Session().Campaign.Id,
                                             .Serial = _Serial,
                                             .Revision = ++_Revision,
                                             .Order = order->Number,
                                             .Seat = static_cast<uint8_t>(_Seat),
                                             .Answer = answer,
                                             .Next = _Next},
                                    .State = _State});
            }
        }

        /// <summary>
        /// The oldest answer not yet given, taken by the guest's game: its seat and shop the host's as it gave it; with
        /// <paramref name="readable"/> false its state cut short, which the guest refuses.
        /// </summary>
        /// <returns>What it answered.</returns>
        MCCoopAnswer Answer(bool readable = true)
        {
            MCAnswer answer = Oldest();
            _Told.Hold(_Seat, answer.State);

            if (!readable)
            {
                answer.State.resize(1);
            }

            Give(MCMPMessageType::CoopSeatState, answer.Head, answer.State);
            return answer.Head.Answer;
        }

        /// <summary>
        /// The oldest answer not yet given, taken by the guest's game as what changed since the last (CoopSeatChange); with
        /// <paramref name="lastHeld"/> false, since a state the guest doesn't hold. The guest must have had one whole
        /// (<see cref="Answer"/>).
        /// </summary>
        /// <returns>What it answered.</returns>
        MCCoopAnswer AnswerAsChange(bool lastHeld = true)
        {
            const MCAnswer answer = Oldest();
            const std::optional<MCCoopSeatState> state = MCReadCoopState(answer.State);
            REQUIRE(state.has_value());
            std::optional<MCCoopSeatChange> change = _Told.Tell(_Seat, state->Unsaved, *MCCoopImageParts(state->Image));
            REQUIRE(change.has_value());
            change->Base += lastHeld ? 0 : 1;
            Give(MCMPMessageType::CoopSeatChange, answer.Head, MCCoopChangeImage(*change));
            return answer.Head.Answer;
        }

        /// <summary>The guest's seat and shop as they are now, whole, as the host answers a guest who asks for them (MCCoopOp::StateWanted).</summary>
        void TellWhole()
        {
            _Told.Hold(_Seat, _State);
            Give(MCMPMessageType::CoopSeatState,
                 {.CampaignId = Session().Campaign.Id,
                  .Serial = _Serial,
                  .Revision = ++_Revision,
                  .Seat = static_cast<uint8_t>(_Seat),
                  .Next = _Next},
                 _State);
        }

        /// <summary>The guest's orders out done and every answer given; the last one's.</summary>
        MCCoopAnswer AnswerAll(bool readable = true)
        {
            TakeOrders();
            MCCoopAnswer last = MCCoopAnswer::None;

            while (!_Answers.empty())
            {
                last = Answer(readable);
            }

            return last;
        }

        /// <summary>The orders no host reads.</summary>
        int32_t Unread = 0;

    private:
        struct MCAnswer
        {
            MCCoopImageHead Head;
            std::vector<uint8_t> State;
        };

        /// <summary>The oldest answer not yet given.</summary>
        MCAnswer Oldest()
        {
            REQUIRE(!_Answers.empty());
            MCAnswer answer = std::move(_Answers.front());
            _Answers.pop_front();
            return answer;
        }

        /// <summary><paramref name="image"/> taken by the guest's game off <paramref name="type"/>'s messages.</summary>
        static void Give(MCMPMessageType type, const MCCoopImageHead& head, std::span<const uint8_t> image)
        {
            for (const std::vector<uint8_t>& message : MCCoopImageMessages(type, head, image))
            {
                std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                REQUIRE(piece.has_value());

                if (type == MCMPMessageType::CoopSeatChange)
                {
                    MCCoopSession::TakeSeatChangePiece(std::move(*piece));
                }
                else
                {
                    MCCoopSession::TakeSeatStatePiece(std::move(*piece));
                }
            }
        }

        static MCCoopSession& Session()
        {
            REQUIRE(MCCoopSession::Current().has_value());
            return MCCoopSession::Current()->get();
        }

        /// <summary>The host's seat out of its state, its shop in GlobalLog() (<see cref="MCShopAside"/>).</summary>
        MCCoopCompany Read() const
        {
            std::expected<MCCoopSession::MCSeatRead, std::string> read = MCCoopSession::ReadSeatState(_State, _Next);
            REQUIRE(read.has_value());
            return std::move(read->Company);
        }

        void Keep(MCCoopCompany& company)
        {
            const std::expected<std::vector<uint8_t>, std::string> image = company.Image();
            REQUIRE(image.has_value());
            _State = MCCoopStateImage(MCCoopUnsaved::Of(company), *image);
            _Next = company.NextSeatNumber;
        }

        size_t _Seat;
        uint32_t _Serial;
        uint32_t _Revision;
        uint32_t _Next = 0;
        uint16_t _Taken = 0;
        std::vector<uint8_t> _State;
        std::deque<MCAnswer> _Answers;
        MCCoopStates _Told;
    };
}
