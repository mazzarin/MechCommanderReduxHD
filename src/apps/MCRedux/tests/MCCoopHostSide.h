#pragma once
// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host's game to a co-op guest's planning, in
// one game: its own copy of the guest's seat and of the shop, on which it does the guest's orders as read off the wire,
// and the seat states it answers them with, which the guest takes when the test says, through its own reading and its
// seat's own replacement. So an answer can come with later orders still out, as between two games.
#include "MCTest.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCCoopUnsaved.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "main/MCInventoryList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "network/MCCoopSeatMessages.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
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

    /// <summary>The host changed seat <paramref name="seat"/> itself (MCCoopSession::SeatChanged): its save on the disk, and told to every guest.</summary>
    inline void ChangeSeat(MCCoopSession& session, size_t seat)
    {
        session.SeatChanged(seat);
        session.FinishCommits();
    }

    /// <summary><see cref="ChangeSeat"/> for the host's own.</summary>
    inline void ChangeOwnSeat(MCCoopSession& session)
    {
        session.OwnSeatChanged();
        session.FinishCommits();
    }

    /// <summary>The host takes guest <paramref name="from"/>'s <paramref name="order"/> (MCCoopSession::TakeOrder), and has answered it.</summary>
    inline void GiveOrder(uint32_t from, const MCCoopOrder& order)
    {
        MCCoopSession::TakeOrder(from, order);

        if (const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current(); session.has_value())
        {
            session->get().FinishCommits();
        }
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
            REQUIRE(!_Answers.empty());
            MCAnswer answer = std::move(_Answers.front());
            _Answers.pop_front();

            if (!readable)
            {
                answer.State.resize(1);
            }

            for (const std::vector<uint8_t>& message :
                 MCCoopImageMessages(MCMPMessageType::CoopSeatState, answer.Head, answer.State))
            {
                std::optional<MCCoopImagePiece> piece = MCReadCoopImage(message);
                REQUIRE(piece.has_value());
                MCCoopSession::TakeSeatStatePiece(std::move(*piece));
            }

            return answer.Head.Answer;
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
    };
}
